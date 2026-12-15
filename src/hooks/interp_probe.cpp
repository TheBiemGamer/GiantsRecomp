// INTERP1 probe (scratch branch only): logs guest call chains and per-frame call order.
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <string>
#include <cstring>
#include <fmt/format.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

namespace {
uint32_t U32(uint8_t* base, uint32_t a) { return rex::memory::load_and_swap<uint32_t>(base + a); }
std::atomic<uint64_t> g_frame{0};
int g_logged[8] = {};

void Chain(const char* tag, int slot, PPCContext& ctx, uint8_t* base) {
  uint64_t f = g_frame.load();
  if (!getenv("GIANTS_INTERP") || f < 3000 || g_logged[slot] >= 3 || (f % 500) != 0) return;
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
#include <map>
#include <unordered_map>
#include <vector>
#include <algorithm>
#include <rex/cvar.h>

REXCVAR_DEFINE_BOOL(logic_30hz_interp, false, "Game",
                    "Run the game logic at a fixed fraction of the frame rate and draw the frames "
                    "between logic steps by blending the camera and moving objects (experimental).");
REXCVAR_DEFINE_INT32(logic_interp_ratio, 2, "Debug",
                     "Frames drawn per logic step when logic_30hz_interp is on: 2 gives 30 Hz logic "
                     "at 60 FPS, 4 gives 30 Hz logic at 120 FPS.");
REXCVAR_DEFINE_BOOL(logic_interp_pose_pass, false, "Debug",
                    "With logic_30hz_interp, rerun the physics module with a zero time step on frames "
                    "without logic instead of only flagging poses for the renderer. Changes game state; "
                    "for comparison only.");

namespace {
constexpr uint32_t kRenderModule = 0x8219B3D8;
// The physics module also flags each actor's pose for the renderer (MarkPoses); a render-only frame without
// that flag draws skinned meshes in their bind pose.
constexpr uint32_t kPhysicsModule = 0x821AB560;
int Mode() {
  static int env = getenv("GIANTS_INTERP") ? atoi(getenv("GIANTS_INTERP")) : 0;
  return REXCVAR_GET(logic_30hz_interp) ? 3 : env;
}
int Ratio() { return std::max(1, int(REXCVAR_GET(logic_interp_ratio))); }
uint64_t g_calls = 0, g_tick = 0;
bool g_update = true;
int g_phase = 0;  // frames since the last logic tick, 0 on the tick frame
uint64_t g_setview_calls = 0, g_blended = 0, g_cuts = 0;
// Logic runs on one frame in Ratio(); the render module runs every frame.

bool InterpUpdateThisFrame() {
  g_phase = Mode() == 0 ? 0 : int(g_calls++ % Ratio());
  g_update = g_phase == 0;
  if (g_update) g_tick++;
  return g_update;
}
// The frame k after a tick shows (k+1)/R of the way from the previous tick to the last one.
float BlendT() { return Mode() == 0 ? 1.0f : float(g_phase + 1) / float(Ratio()); }
void NodeSnapshot(uint8_t* base);
void NodeApply(uint8_t* base);
void NodeRestore(uint8_t* base);
}  // namespace

// The logic step must cover all frames of a tick (game_step_floor hook). 0 on render-only frames, where
// only the physics module runs (to rebuild skeleton poses) and nothing may move.
int InterpStepRatio() { return Mode() >= 1 ? (g_update ? Ratio() : 0) : 1; }

namespace {
constexpr int kMaxMods = 32;
double g_mod_us[kMaxMods] = {};
uint32_t g_mod_fn[kMaxMods] = {};
uint64_t g_mod_frames = 0;
}  // namespace

namespace {
// GIANTS_INTERP_AUDIT=1: what the zero-step physics pass changes. Copies the physics bodies of module 3's
// list, their actor info and game actor, and the game's globals before the pass, compares after it.
struct AuditRange { uint32_t addr, len; std::string label; std::vector<uint8_t> before; };
struct AuditHit { uint64_t count = 0; uint32_t before = 0, after = 0; };
std::map<std::string, AuditHit> g_audit;
uint64_t g_audit_frames = 0;

std::string GuestName(uint8_t* base, uint32_t info) {
  const uint32_t p = info ? U32(base, info + 8) : 0;
  if (!p) return "?";
  std::string n;
  for (uint32_t i = 0; i < 48; i++) { const char c = char(base[p + i]); if (!c) break; n += c; }
  return n;
}

std::vector<AuditRange> AuditTake(uint8_t* base, uint32_t mod) {
  std::vector<AuditRange> r;
  const uint32_t lst = U32(base, mod + 8), cnt = U32(base, lst + 8), data = U32(base, lst + 20);
  for (uint32_t i = 0; i < cnt && i < 4096; i++) {
    const uint32_t e = U32(base, data + 4 * i), o = U32(base, e + 80);
    const uint32_t info = o ? (U32(base, o + 112) ? U32(base, o + 112) : U32(base, o + 108)) : 0;
    const std::string name = GuestName(base, info);
    r.push_back({e, 0x800, "body:" + name, {}});
    if (info) { r.push_back({info, 0x200, "info:" + name, {}}); if (U32(base, info + 0xF4)) r.push_back({U32(base, info + 0xF4), 0x800, "ga:" + name, {}}); }
  }
  r.push_back({0x82600000, 0x100000, "data", {}});
  for (auto& x : r) x.before.assign(base + x.addr, base + x.addr + x.len);
  return r;
}

void AuditCompare(uint8_t* base, const std::vector<AuditRange>& r) {
  for (const auto& x : r)
    for (uint32_t o = 0; o < x.len; o += 4) {
      if (!memcmp(&x.before[o], base + x.addr + o, 4)) continue;
      const std::string key = x.label == "data" ? fmt::format("data:{:08X}", x.addr + o) : fmt::format("{}+{:X}", x.label, o);
      auto& h = g_audit[key];
      h.count++;
      h.before = rex::memory::load_and_swap<uint32_t>(&x.before[o]);
      h.after = U32(base, x.addr + o);
    }
  if (++g_audit_frames % 600) return;
  std::vector<std::pair<std::string, AuditHit>> v(g_audit.begin(), g_audit.end());
  std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second.count > b.second.count; });
  REXLOG_INFO("INTERP_AUDIT frames={} keys={}", g_audit_frames, v.size());
  for (size_t i = 0; i < v.size() && i < 120; i++)
    REXLOG_INFO("INTERP_AUDIT {} n={} {:08X}->{:08X}", v[i].first, v[i].second.count, v[i].second.before, v[i].second.after);
}
}  // namespace

namespace {
uint32_t g_phys_mod = 0;

// The end of sub_821ABDA8 (physics, per actor): flags the actor's animation object so the renderer
// evaluates its pose this frame (sub_82241BD0 consumes the flag). Frames without logic set only this flag.
void MarkPoses(uint8_t* base) {
  if (!g_phys_mod) return;
  const uint32_t lst = U32(base, g_phys_mod + 8), n = U32(base, lst + 8), data = U32(base, lst + 20);
  for (uint32_t i = 0; i < n; i++) {
    const uint32_t ga = U32(base, data + 4 * i), c = ga ? U32(base, ga + 124) : 0, anim = c ? U32(base, c + 32) : 0;
    if (anim && U32(base, anim + 12)) rex::memory::store_and_swap<uint32_t>(base + anim + 32, 0x80000000u);
  }
}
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
    if (!update && fn != kRenderModule && !(fn == kPhysicsModule && Mode() >= 3 && REXCVAR_GET(logic_interp_pose_pass))) continue;
    // With GIANTS_INTERP_WATCH the snapshot also runs without the blend, to log the same data in every mode.
    static const bool watch = getenv("GIANTS_INTERP_WATCH") != nullptr;
    if (fn == kPhysicsModule) g_phys_mod = mod;
    if (fn == kRenderModule && !update && Mode() >= 3 && !REXCVAR_GET(logic_interp_pose_pass)) MarkPoses(base);
    if (fn == kRenderModule) { if (update && (Mode() >= 3 || watch)) NodeSnapshot(base); NodeApply(base); }
    auto t0 = std::chrono::steady_clock::now();
    ctx.r3.u64 = mod;
    ctx.r4.u64 = arg;
    ctx.lr = 0x822C3C38;
    static const bool audit = getenv("GIANTS_INTERP_AUDIT") != nullptr;
    std::vector<AuditRange> ranges;
    if (audit && fn == kPhysicsModule && !update) ranges = AuditTake(base, mod);
    // Audit probe: GIANTS_INTERP_KEEP=<hex offsets in each physics body,...>[;<hex guest addresses,...>] puts
    // those words back after the zero-step pass.
    std::vector<std::pair<uint32_t, uint32_t>> keep;
    static const auto keep_spec = [] {
      std::pair<std::vector<uint32_t>, std::vector<uint32_t>> r;
      const char* e = getenv("GIANTS_INTERP_KEEP");
      if (!e) return r;
      std::string s(e), part;
      const size_t semi = s.find(';');
      auto parse = [](const std::string& t, std::vector<uint32_t>& out) {
        size_t i = 0;
        while (i < t.size()) { size_t j = t.find(',', i); if (j == std::string::npos) j = t.size(); if (j > i) out.push_back(uint32_t(std::stoul(t.substr(i, j - i), nullptr, 16))); i = j + 1; }
      };
      parse(s.substr(0, semi), r.first);
      if (semi != std::string::npos) parse(s.substr(semi + 1), r.second);
      return r;
    }();
    if (fn == kPhysicsModule && !update && (!keep_spec.first.empty() || !keep_spec.second.empty())) {
      const uint32_t blst = U32(base, mod + 8), bn = U32(base, blst + 8);
      for (uint32_t b = 0; b < bn; b++)
        for (uint32_t o : keep_spec.first) { const uint32_t a = U32(base, U32(base, blst + 20) + 4 * b) + o; keep.push_back({a, U32(base, a)}); }
      for (uint32_t a : keep_spec.second) keep.push_back({a, U32(base, a)});
    }
    rex::runtime::ResolveIndirectFunction(fn)(ctx, base);
    for (auto [a, v] : keep) rex::memory::store_and_swap<uint32_t>(base + a, v);
    if (!ranges.empty()) AuditCompare(base, ranges);
    if (fn == kRenderModule) NodeRestore(base);
    if (i < kMaxMods) {
      g_mod_us[i] += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
      g_mod_fn[i] = fn;
    }
  }
  g_mod_frames++;
  if (Mode() != 0 && g_frame.load() >= 3000 && g_mod_frames >= 600) {
    std::string s = fmt::format("INTERP_MODS n={} frames={}", n, g_mod_frames);
    for (int i = 0; i < n && i < kMaxMods; i++) {
      const uint32_t mod = U32(base, U32(base, list + 20) + 4 * i);
      s += fmt::format(" [{} obj={:08X} vt={:08X} fn={:08X} us={:.1f}]", i, mod, U32(base, mod), g_mod_fn[i],
                       g_mod_us[i] / g_mod_frames);
      g_mod_us[i] = 0;
    }
    REXLOG_INFO("{}", s);
    REXLOG_INFO("INTERP_STATS mode={} ticks={} setview={} blended={} cuts={}", Mode(), g_tick, g_setview_calls, g_blended, g_cuts);
    void NodeStats(); NodeStats();
    g_mod_frames = 0;
  }
}

// SetView(traversal r3, view r4): copies the view to +0xA0 and its inverse (camera world) to +0xE0.
namespace {
struct M4 { float m[16]; };
struct ViewHist { M4 prev{}, curr{}; uint64_t tick = 0; bool has_prev = false, has_curr = false; uint32_t buf = 0; };
std::unordered_map<uint64_t, ViewHist> g_views;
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
  // A traversal can set several views per frame (one per pass), so each call slot keeps its own history.
  static uint64_t frame_seen = 0;
  static std::unordered_map<uint32_t, uint32_t> slot;
  if (frame_seen != g_calls) { frame_seen = g_calls; slot.clear(); }
  ViewHist& h = g_views[uint64_t(t) << 8 | slot[t]++];
  if (h.tick != g_tick) {  // first SetView of this traversal since the last logic tick
    if (h.has_curr) { h.prev = h.curr; h.has_prev = true; }
    h.curr = v; h.has_curr = true; h.tick = g_tick;
  }
  M4 out;
  // The frame right after a tick shows the midpoint of the last two ticks; the next frame shows the tick.
  const float bt = BlendT();
  if (bt < 1.0f && h.has_prev && Blend(h.prev, h.curr, bt, out)) {
    // The game keeps the view pointer past this frame, so the blend lives in its own guest buffer, not on the stack.
    if (!h.buf) h.buf = rex::system::kernel_state()->memory()->SystemHeapAlloc(64, 16);
    StoreM(base, h.buf, out);
    ctx.r4.u64 = h.buf;
    g_blended++;
  } else if (bt < 1.0f && h.has_prev) {
    g_cuts++;
  }
  __imp__sub_822E3ED8(ctx, base);
}

// Game actors keep their world matrix 16-byte aligned near +0xFC, and +0x28 points to it (row-vector,
// translation in row 3).
// Logic (sub_821ABDA8 in the physics module) writes it; the render module reads it, skinned meshes
// included. A scene node (vtable 0x820F1AD0, +0xA0) holds a copy for the spatial database, which the
// renderer does not read. After every logic tick each active actor's matrix is snapshot; only for the
// render module call does that matrix hold the blend of its last two snapshots.
namespace {
constexpr uint32_t kActorSets = 0x82671848;  // +0x1C: four actor-info lists; info +0xF4 = game actor
// The matrix pointer at +0x28 when it points inside the actor, else 0.
uint32_t GaMatrix(uint8_t* base, uint32_t ga) {
  const uint32_t m = U32(base, ga + 0x28);
  return m >= ga + 0xF0 && m <= ga + 0x110 ? m : 0;
}
constexpr float kNodeCut = 3.0f;  // metres per tick: a jump over this is a teleport or a respawn
struct NodeHist {
  M4 prev{}, curr{}, saved{};
  float drawn[3] = {};
  uint32_t info = 0, mat = 0;
  uint64_t tick = 0;
  bool has_prev = false, applied = false;
  char why = '-';  // probe log: b blended, c cut, s same, t at the last tick (no blend needed)
};
std::unordered_map<uint32_t, NodeHist> g_nodes;
uint64_t g_node_blends = 0, g_node_cuts = 0, g_node_drops = 0;
uint32_t g_watch = 0;
M4 g_watch_m{};
uint32_t WatchNode() { return g_watch; }
// GIANTS_INTERP_WATCH=1 logs the first player's game actor (info +0xF4).
void FindWatch(uint8_t* base) {
  static const bool on = getenv("GIANTS_INTERP_WATCH") != nullptr;
  g_watch = 0;
  if (!on) return;
  uint32_t a = U32(base, 0x82671848);
  if (!a || !(a = U32(base, a + 0x1C)) || !U32(base, a + 8) || !(a = U32(base, a + 20)) || !(a = U32(base, a))) return;
  if (!(a = U32(base, a + 0xF4))) return;
  g_watch = a;
}
float PokeUp() { static float p = getenv("GIANTS_INTERP_POKE") ? atof(getenv("GIANTS_INTERP_POKE")) : 0; return p; }

float Len3(const float* v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

// Lerps translation and rotation rows, then re-orthonormalises the rows at their blended lengths.
bool NodeBlend(const M4& a, const M4& b, float t, M4& out) {
  const float d[3] = {a.m[12] - b.m[12], a.m[13] - b.m[13], a.m[14] - b.m[14]};
  if (Len3(d) > kNodeCut) return false;
  float la[3], lb[3], len[3];
  for (int r = 0; r < 3; r++) {
    la[r] = Len3(&a.m[r * 4]); lb[r] = Len3(&b.m[r * 4]);
    if (la[r] < 1e-6f || lb[r] < 1e-6f || std::fabs(la[r] - lb[r]) > 0.5f * la[r]) return false;
    len[r] = la[r] + (lb[r] - la[r]) * t;
  }
  // A turn of more than about 90 degrees in one tick is a cut, not motion.
  for (int r = 0; r < 3; r++) {
    float dot = 0; for (int c = 0; c < 3; c++) dot += a.m[r * 4 + c] * b.m[r * 4 + c];
    if (dot < 0) return false;
  }
  for (int i = 0; i < 16; i++) out.m[i] = a.m[i] + (b.m[i] - a.m[i]) * t;
  float* x = &out.m[0]; float* y = &out.m[4]; float* z = &out.m[8];
  Norm(x);
  float k = y[0] * x[0] + y[1] * x[1] + y[2] * x[2]; for (int i = 0; i < 3; i++) y[i] -= k * x[i]; Norm(y);
  float n[3] = {x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]};
  if (n[0] * z[0] + n[1] * z[1] + n[2] * z[2] < 0) for (float& v : n) v = -v;  // keep handedness
  for (int i = 0; i < 3; i++) { x[i] *= len[0]; y[i] *= len[1]; z[i] = n[i] * len[2]; }
  out.m[3] = a.m[3]; out.m[7] = a.m[7]; out.m[11] = a.m[11]; out.m[15] = a.m[15];
  return true;
}

void NodeSnapshot(uint8_t* base) {
  const uint32_t table = U32(base, kActorSets);
  if (!table) return;
  for (int set = 0; set < 4; set++) {
    const uint32_t lst = U32(base, table + 0x1C + 4 * set);
    if (!lst) continue;
    const uint32_t count = U32(base, lst + 8), data = U32(base, lst + 20);
    if (!data || count > 100000) continue;
    for (uint32_t k = 0; k < count; k++) {
      const uint32_t info = U32(base, data + 4 * k);
      const uint32_t ga = info ? U32(base, info + 0xF4) : 0;
      if (!ga || U32(base, ga + 0x50) != info || !GaMatrix(base, ga)) continue;
      NodeHist& h = g_nodes[ga];
      const M4 m = LoadM(base, GaMatrix(base, ga));
      // An actor seen first, or a game actor now owned by another info (freed and reused), has no previous value.
      h.has_prev = h.tick == g_tick - 1 && h.info == info;
      h.prev = h.curr; h.curr = m; h.tick = g_tick; h.info = info;
    }
  }
  for (auto it = g_nodes.begin(); it != g_nodes.end();) {
    if (it->second.tick != g_tick) { it = g_nodes.erase(it); g_node_drops++; } else ++it;
  }
}

void NodeApply(uint8_t* base) {
  const float t = BlendT();
  FindWatch(base);
  for (auto& [node, h] : g_nodes) {
    h.applied = false;
    memcpy(h.drawn, &h.curr.m[12], sizeof(h.drawn));
    h.why = '-';
    if (Mode() < 3 || h.tick != g_tick || !h.has_prev || U32(base, node + 0x50) != h.info || !GaMatrix(base, node)) continue;
    h.why = 't';
    if (t >= 1.0f && !(PokeUp() != 0 && node == WatchNode())) continue;
    h.why = 's';
    if (!memcmp(&h.prev, &h.curr, sizeof(M4)) && node != WatchNode()) continue;
    M4 out = h.curr;
    h.why = 'c';
    if (t < 1.0f && !NodeBlend(h.prev, h.curr, t, out)) { g_node_cuts++; continue; }
    h.why = 'b';
    if (node == WatchNode() && g_phase == Ratio() - 1) out.m[13] += PokeUp();  // probe: proves the renderer reads this matrix
    memcpy(h.drawn, &out.m[12], sizeof(h.drawn));
    h.mat = GaMatrix(base, node);
    h.saved = LoadM(base, h.mat);
    StoreM(base, h.mat, out);
    h.applied = true;
    g_node_blends++;
  }
  if (WatchNode() && GaMatrix(base, WatchNode())) g_watch_m = LoadM(base, GaMatrix(base, WatchNode()));
}

void NodeRestore(uint8_t* base) {
  for (auto& [node, h] : g_nodes) if (h.applied) { StoreM(base, h.mat, h.saved); h.applied = false; }
  if (!WatchNode()) return;
  // The main view's traversal (game-facts camera chain): its view at +0xA0 is the one this frame drew with.
  uint32_t lst = U32(base, U32(base, 0x826F429C) + 0x34);
  uint32_t vps = U32(base, U32(base, lst + 0x14) + 4 * U32(base, U32(base, 0x82671378) + 0x48));
  uint32_t tr = U32(base, U32(base, U32(base, U32(base, U32(base, vps + 8) + 0x14)) + 0x1C) + 0x30);
  const M4 v = LoadM(base, tr + 0xA0), pr = LoadM(base, tr + 0x120);
  std::string s = fmt::format("INTERP_NODE f={} tick={} phase={} node={:08X} pos={:.5f},{:.5f},{:.5f} view=", g_frame.load(),
                              g_tick, g_phase, WatchNode(), g_watch_m.m[12], g_watch_m.m[13], g_watch_m.m[14]);
  for (float x : v.m) s += fmt::format("{:.6g},", x);
  s += " proj=";
  for (float x : pr.m) s += fmt::format("{:.6g},", x);
  REXLOG_INFO("{}", s);
  // Every other actor that moved in the last tick, at the position this frame drew it.
  s = fmt::format("INTERP_ACTORS f={} ", g_frame.load());
  for (auto& [ga, h] : g_nodes) {
    const float d[3] = {h.curr.m[12] - h.prev.m[12], h.curr.m[13] - h.prev.m[13], h.curr.m[14] - h.prev.m[14]};
    if (ga == WatchNode() || !h.has_prev || Len3(d) < 0.005f) continue;
    std::string name;
    for (uint32_t a = U32(base, h.info + 8), i = 0; a && i < 40; i++) { char c = char(base[a + i]); if (!c) break; name += c == ' ' ? '_' : c; }
    s += fmt::format("{}@{:08X}={:.4f},{:.4f},{:.4f},{} ", name, ga, h.drawn[0], h.drawn[1], h.drawn[2], h.why);
  }
  REXLOG_INFO("{}", s);
}
}  // namespace

void NodeStats() {
  REXLOG_INFO("INTERP_NODES tracked={} blends={} cuts={} drops={}", g_nodes.size(), g_node_blends, g_node_cuts, g_node_drops);
}
