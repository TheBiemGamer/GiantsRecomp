// INTERP1 probe (scratch branch only): logs guest call chains and per-frame call order.
#include <atomic>
#include <cstdint>
#include <string>
#include <cstring>
#include <fmt/format.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>

namespace {
uint32_t U32(uint8_t* base, uint32_t a) { return rex::memory::load_and_swap<uint32_t>(base + a); }
std::atomic<uint64_t> g_frame{0};
int g_logged[8] = {};

void Chain(const char* tag, int slot, PPCContext& ctx, uint8_t* base) {
  uint64_t f = g_frame.load();
  if (f < 3000 || g_logged[slot] >= 3 || (f % 500) != 0) return;
  g_logged[slot]++;
  std::string s = fmt::format("INTERP_CHAIN {} f={} lr={:08X}", tag, f, uint32_t(ctx.lr));
  uint32_t sp = ctx.r1.u32;
  for (int i = 0; i < 24 && sp >= 0x70000000u && sp < 0x80000000u; i++) {
    uint32_t next = U32(base, sp);
    // The stack top is 64 KiB aligned and unmapped above it.
    if (next <= sp || next - sp > 0x8000 || (next & 0xFFFF) == 0 || next >= 0x80000000u) break;
    s += fmt::format(" {:08X}", U32(base, next - 8));
    sp = next;
  }
  REXLOG_INFO("{}", s);
}
}  // namespace

REX_EXTERN(__imp__sub_821E93F8);
REX_HOOK_RAW(sub_821E93F8) { Chain("actortick", 1, ctx, base); __imp__sub_821E93F8(ctx, base); }
REX_EXTERN(__imp__sub_8223C6C0);
REX_HOOK_RAW(sub_8223C6C0) { Chain("step", 2, ctx, base); __imp__sub_8223C6C0(ctx, base); }
REX_EXTERN(__imp__sub_823E1ED8);
REX_HOOK_RAW(sub_823E1ED8) { Chain("swapA", 3, ctx, base); __imp__sub_823E1ED8(ctx, base); }
REX_EXTERN(__imp__sub_823DFD60);
REX_HOOK_RAW(sub_823DFD60) { Chain("swapB", 4, ctx, base); __imp__sub_823DFD60(ctx, base); }
REX_EXTERN(__imp__sub_822FBFC8);
REX_HOOK_RAW(sub_822FBFC8) { Chain("swapC", 5, ctx, base); __imp__sub_822FBFC8(ctx, base); }

void InterpProbeFrame() { g_frame++; }

#include <chrono>
#include <rex/ppc/func.h>
#include <cmath>
#include <cstdlib>
#include <unordered_map>
namespace {
constexpr uint32_t kRenderModule = 0x8219B3D8;
int Mode() { static int m = getenv("GIANTS_INTERP") ? atoi(getenv("GIANTS_INTERP")) : 0; return m; }
uint64_t g_calls = 0, g_tick = 0;
bool g_update = true;
uint64_t g_setview_calls = 0, g_blended = 0, g_cuts = 0;
// Logic runs on even frames only; the render module runs every frame.
bool InterpUpdateThisFrame() {
  g_update = Mode() == 0 || (g_calls++ % 2) == 0;
  if (g_update) g_tick++;
  return g_update;
}
constexpr int kMaxMods = 32;
double g_mod_us[kMaxMods] = {};
uint32_t g_mod_fn[kMaxMods] = {};
uint64_t g_mod_frames = 0;
}  // namespace

// Module list update (engine +44 -> +32, vt+0x48): each module's per-frame call.
REX_HOOK_RAW(sub_822C3BF0) {
  const uint32_t self = ctx.r3.u32, arg = ctx.r4.u32;
  const uint32_t list = U32(base, self + 8);
  const int n = int(U32(base, list + 8));
  const bool update = InterpUpdateThisFrame();
  for (int i = 0; i < n; i++) {
    const uint32_t mod = U32(base, U32(base, list + 20) + 4 * i);
    const uint32_t fn = U32(base, U32(base, mod) + 72);
    if (!update && fn != kRenderModule) continue;
    auto t0 = std::chrono::steady_clock::now();
    ctx.r3.u64 = mod;
    ctx.r4.u64 = arg;
    ctx.lr = 0x822C3C38;
    rex::runtime::ResolveIndirectFunction(fn)(ctx, base);
    if (i < kMaxMods) {
      g_mod_us[i] += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
      g_mod_fn[i] = fn;
    }
  }
  g_mod_frames++;
  if (g_frame.load() >= 3000 && g_mod_frames >= 600) {
    std::string s = fmt::format("INTERP_MODS n={} frames={}", n, g_mod_frames);
    for (int i = 0; i < n && i < kMaxMods; i++) {
      const uint32_t mod = U32(base, U32(base, list + 20) + 4 * i);
      s += fmt::format(" [{} obj={:08X} vt={:08X} fn={:08X} us={:.1f}]", i, mod, U32(base, mod), g_mod_fn[i],
                       g_mod_us[i] / g_mod_frames);
      g_mod_us[i] = 0;
    }
    REXLOG_INFO("{}", s);
    REXLOG_INFO("INTERP_STATS mode={} ticks={} setview={} blended={} cuts={}", Mode(), g_tick, g_setview_calls, g_blended, g_cuts);
    g_mod_frames = 0;
  }
}

// SetView(traversal r3, view r4): copies the view to +0xA0 and its inverse (camera world) to +0xE0.
namespace {
struct M4 { float m[16]; };
struct ViewHist { M4 prev{}, curr{}; uint64_t tick = 0; bool has_prev = false, has_curr = false; };
std::unordered_map<uint32_t, ViewHist> g_views;
M4 LoadM(uint8_t* base, uint32_t a) { M4 r; for (int i = 0; i < 16; i++) { uint32_t v = U32(base, a + 4 * i); memcpy(&r.m[i], &v, 4); } return r; }
void StoreM(uint8_t* base, uint32_t a, const M4& r) { for (int i = 0; i < 16; i++) { uint32_t v; memcpy(&v, &r.m[i], 4); rex::memory::store_and_swap<uint32_t>(base + a + 4 * i, v); } }
// Rigid inverse for row-vector matrices: rows 0-2 rotation, row 3 translation.
M4 RigidInv(const M4& a) {
  M4 r{};
  for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) r.m[i * 4 + j] = a.m[j * 4 + i];
  for (int j = 0; j < 3; j++) r.m[12 + j] = -(a.m[12] * r.m[0 * 4 + j] + a.m[13] * r.m[1 * 4 + j] + a.m[14] * r.m[2 * 4 + j]);
  r.m[15] = 1; return r;
}
void Norm(float* v) { float l = std::sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]); if (l > 0) for (int i = 0; i < 3; i++) v[i] /= l; }
// Blends two views through their camera worlds: lerp eye, nlerp axes, re-orthonormalise.
bool Blend(const M4& va, const M4& vb, float t, M4& out) {
  M4 a = RigidInv(va), b = RigidInv(vb), w{};
  for (int i = 0; i < 16; i++) w.m[i] = a.m[i] + (b.m[i] - a.m[i]) * t;
  float dx = a.m[12]-b.m[12], dy = a.m[13]-b.m[13], dz = a.m[14]-b.m[14];
  float dot = a.m[8]*b.m[8] + a.m[9]*b.m[9] + a.m[10]*b.m[10];
  if (dx*dx+dy*dy+dz*dz > 4.0f * 4.0f || dot < 0.8f) return false;  // a cut: no blend
  float* z = &w.m[8]; float* y = &w.m[4]; float* x = &w.m[0];
  Norm(z); float d = y[0]*z[0]+y[1]*z[1]+y[2]*z[2]; for (int i = 0; i < 3; i++) y[i] -= d * z[i]; Norm(y);
  x[0] = y[1]*z[2]-y[2]*z[1]; x[1] = y[2]*z[0]-y[0]*z[2]; x[2] = y[0]*z[1]-y[1]*z[0];
  float hx = a.m[0]*x[0]+a.m[1]*x[1]+a.m[2]*x[2]; if (hx < 0) for (int i = 0; i < 3; i++) x[i] = -x[i];  // keep handedness
  w.m[3] = w.m[7] = w.m[11] = 0; w.m[15] = 1;
  out = RigidInv(w); return true;
}
}  // namespace

REX_EXTERN(__imp__sub_822E3ED8);
REX_HOOK_RAW(sub_822E3ED8) {
  g_setview_calls++;
  if (Mode() < 2) { __imp__sub_822E3ED8(ctx, base); return; }
  const uint32_t t = ctx.r3.u32;
  const M4 v = LoadM(base, ctx.r4.u32);
  ViewHist& h = g_views[t];
  if (h.tick != g_tick) {  // first SetView of this traversal since the last logic tick
    if (h.has_curr) { h.prev = h.curr; h.has_prev = true; }
    h.curr = v; h.has_curr = true; h.tick = g_tick;
  }
  M4 out;
  // The frame right after a tick shows the midpoint of the last two ticks; the next frame shows the tick.
  if (g_update && h.has_prev && Blend(h.prev, h.curr, 0.5f, out)) {
    // Scratch below the stack pointer, past the callee frames; lvx128 needs 16-byte alignment.
    const uint32_t scratch = (ctx.r1.u32 - 0x2000) & ~0xFu;
    StoreM(base, scratch, out);
    ctx.r4.u64 = scratch;
    g_blended++;
  } else if (g_update && h.has_prev) {
    g_cuts++;
  }
  __imp__sub_822E3ED8(ctx, base);
}
