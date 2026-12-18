// 30 Hz game logic with blended frames (logic_30hz_interp).
//
// The game logic (update modules, pad reads, movie updates) runs at a true 30 Hz from the guest clock,
// and every frame in between is drawn with the camera and each actor's world matrix blended between
// the last two logic steps. The game state is the same as with 30 Hz logic and no blending.
//
// Facts this relies on (INTERP1-5 reports):
// - The engine frame sub_8223C4B8 reads the pads, runs the module list and updates movies, once per frame.
// - sub_822C3BF0 calls the 12 modules of the frame in order; module 11 (sub_8219B3D8) draws and presents.
// - SetView (sub_822E3ED8, traversal r3, view r4) gives each render traversal its view.
// - A game actor (actor info +0xF4) keeps the world matrix the renderer reads at the pointer in +0x28.
// - The renderer evaluates an actor's pose only while physics has flagged its animation object.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include <fmt/format.h>
#include <rex/chrono/clock.h>
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/func.h>
#include <rex/system/kernel_state.h>

#include "hooks/logic_clock.h"

REXCVAR_DEFINE_BOOL(logic_30hz_interp, false, "Game",
                    "Run the game logic at the console's 30 Hz and draw the frames in between by "
                    "blending the camera and moving objects, so the game behaves as on the console "
                    "at any frame rate (experimental).");
REXCVAR_DEFINE_BOOL(logic_interp_blend, true, "Debug",
                    "With logic_30hz_interp, blend the frames between logic steps. Off draws each "
                    "logic step as it is (a reference for tests).");
REXCVAR_DEFINE_BOOL(logic_interp_log, false, "Debug",
                    "With logic_30hz_interp, log the drawn player position, view and moving actors "
                    "each frame (lines INTERP_NODE and INTERP_ACTORS), the player's pose change also "
                    "with the setting off (INTERP_POSE), and the pose blend cost (INTERP_VIEWS). Read "
                    "by the harness tools.");

namespace {
constexpr uint32_t kRenderModule = 0x8219B3D8;
constexpr uint32_t kPhysicsModule = 0x821AB560;
constexpr uint32_t kActorSets = 0x82671848;   // +0x1C: four actor-info lists; info +0xF4 = game actor
// Per tick: a position jump, or a change of velocity, larger than this is a teleport, respawn or cut.
constexpr float kJumpCut = 3.0f, kAccelCut = 0.75f;
constexpr float kViewTurnCut = 0.906f;  // cos 25 degrees: a camera turning faster than this in a tick cut

uint32_t U32(uint8_t* base, uint32_t a) { return rex::memory::load_and_swap<uint32_t>(base + a); }
float F32(uint8_t* base, uint32_t a) { const uint32_t v = U32(base, a); float f; memcpy(&f, &v, 4); return f; }

struct Frame {
  bool on = false;     // logic_30hz_interp active this frame
  bool tick = true;    // logic runs this frame (clock.tick, or always while off)
  float t = 1;         // drawn fraction between the last two logic steps
  giantsrecomp::LogicClock clock;
  uint64_t ticks = 0;
  double time = 0;     // sum of logic steps (s)
  uint64_t presents = 0;
  bool begun = false;   // BeginFrame ran for this frame's module list
  uint64_t last = 0;    // guest clock at the previous frame; 0 while off
} g;
std::atomic<uint64_t> g_pub_ticks{0};  // read by the harness socket thread
std::atomic<double> g_pub_time{0};

void ResetHistory();
void PruneViews();

// Called once per frame at the module list: decides whether logic runs and how far to blend.
void BeginFrame(uint8_t* base) {
  g.begun = true;
  const bool on = REXCVAR_GET(logic_30hz_interp);
  if (on != g.on) { ResetHistory(); g.clock = {}; g.last = 0; }  // switching on starts with a logic step
  g.on = on;
  if (!on) { g.tick = true; g.t = 1; return; }
  // The guest clock, as the game's own frame time uses; the game computes that later in the frame.
  const uint64_t now = rex::chrono::Clock::QueryGuestTickCount();
  const double d = g.last ? std::clamp(double(now - g.last) / rex::chrono::Clock::guest_tick_frequency(), 0.0, 1.0) : 1.0 / 60;
  g.last = now;
  g.clock.Advance(d, REXCVAR_GET(logic_interp_blend));
  g.tick = g.clock.tick;
  g.t = g.clock.t;
  g.time += g.clock.step;
  if (g.tick && ++g.ticks % 300 == 0) PruneViews();
  g_pub_ticks = g.ticks;
  g_pub_time = g.time;
}

struct M4 { float m[16]; };
M4 LoadM(uint8_t* base, uint32_t a) { M4 r; for (int i = 0; i < 16; i++) r.m[i] = F32(base, a + 4 * i); return r; }
void StoreM(uint8_t* base, uint32_t a, const M4& r) {
  for (int i = 0; i < 16; i++) { uint32_t v; memcpy(&v, &r.m[i], 4); rex::memory::store_and_swap<uint32_t>(base + a + 4 * i, v); }
}
float Len3(const float* v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
void Norm(float* v) { const float l = Len3(v); if (l > 0) for (int i = 0; i < 3; i++) v[i] /= l; }
float Dot3(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
// Rigid inverse for row-vector matrices: rows 0-2 rotation, row 3 translation.
M4 RigidInv(const M4& a) {
  M4 r{};
  for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) r.m[i * 4 + j] = a.m[j * 4 + i];
  for (int j = 0; j < 3; j++) r.m[12 + j] = -(a.m[12] * r.m[j] + a.m[13] * r.m[4 + j] + a.m[14] * r.m[8 + j]);
  r.m[15] = 1;
  return r;
}
// True when the move from b to c is not motion: a jump, or a velocity change against a->b.
bool IsCut(const float* a, const float* b, const float* c, bool has_a) {
  const float d[3] = {c[0] - b[0], c[1] - b[1], c[2] - b[2]};
  if (Len3(d) > kJumpCut) return true;
  if (!has_a) return false;
  const float dv[3] = {d[0] - (b[0] - a[0]), d[1] - (b[1] - a[1]), d[2] - (b[2] - a[2])};
  return Len3(dv) > kAccelCut;
}

// ---- Camera: SetView ----
struct ViewHist { M4 prev{}, curr{}; float eye2[3] = {}; uint64_t tick = 0; int n = 0; uint32_t buf = 0; };
std::unordered_map<uint64_t, std::vector<ViewHist>> g_views;

// Blends two views through their camera worlds: lerp eye, nlerp axes, re-orthonormalise.
bool BlendView(const ViewHist& h, float t, M4& out) {
  const M4 a = RigidInv(h.prev), b = RigidInv(h.curr);
  if (IsCut(h.eye2, &a.m[12], &b.m[12], h.n >= 3) || Dot3(&a.m[8], &b.m[8]) < kViewTurnCut) return false;
  M4 w{};
  for (int i = 0; i < 16; i++) w.m[i] = a.m[i] + (b.m[i] - a.m[i]) * t;
  float *x = &w.m[0], *y = &w.m[4], *z = &w.m[8];
  Norm(z);
  const float k = Dot3(y, z); for (int i = 0; i < 3; i++) y[i] -= k * z[i];
  Norm(y);
  x[0] = y[1] * z[2] - y[2] * z[1]; x[1] = y[2] * z[0] - y[0] * z[2]; x[2] = y[0] * z[1] - y[1] * z[0];
  if (Dot3(&a.m[0], x) < 0) for (int i = 0; i < 3; i++) x[i] = -x[i];  // keep handedness
  w.m[3] = w.m[7] = w.m[11] = 0; w.m[15] = 1;
  out = RigidInv(w);
  return true;
}

// ---- Actors: the world matrix at game actor +0x28 ----
uint32_t GaMatrix(uint8_t* base, uint32_t ga) {
  const uint32_t m = U32(base, ga + 0x28);
  return m >= ga + 0xF0 && m <= ga + 0x110 ? m : 0;  // only a matrix inside the actor
}
struct ActorHist { M4 prev{}, curr{}, saved{}; float pos2[3] = {}; uint32_t info = 0, mat = 0; uint64_t tick = 0; int n = 0; bool applied = false; };
std::unordered_map<uint32_t, ActorHist> g_actors;

// ---- Skeleton poses ----
// When physics has flagged the animation, the renderer evaluates each bone's pose matrix (64 bytes, bone count
// at the skeleton's +0x0C list) into anim +0x14 (sub_8224C4F0), then builds the skinning palette from them
// (sub_823F3F20). Between steps the palette builder gets the blend of the last two steps' poses, taken at each
// step's first palette build; the buffer gets back the bytes the game left in it.
struct PoseHist { std::vector<M4> prev, curr; uint32_t anim = 0; uint64_t tick = 0; int n = 0; };
std::unordered_map<uint32_t, PoseHist> g_poses;
double g_pose_us = 0;  // logic_interp_log: time spent blending poses since the last report
uint64_t g_pose_calls = 0, g_pose_frames0 = 0;
constexpr float kBoneJump = 2.0f;  // a bone moving more than this in the model in a tick (m) snapped

struct Quat { float w, x, y, z; };
// Rotation of a row-vector matrix with unit rows; the inverse of QuatRows.
Quat QuatOf(const float r[9]) {
  const float tr = r[0] + r[4] + r[8];
  Quat q;
  if (tr > 0) { const float s = std::sqrt(tr + 1) * 2; q = {s / 4, (r[5] - r[7]) / s, (r[6] - r[2]) / s, (r[1] - r[3]) / s}; }
  else if (r[0] > r[4] && r[0] > r[8]) { const float s = std::sqrt(1 + r[0] - r[4] - r[8]) * 2; q = {(r[5] - r[7]) / s, s / 4, (r[1] + r[3]) / s, (r[2] + r[6]) / s}; }
  else if (r[4] > r[8]) { const float s = std::sqrt(1 + r[4] - r[0] - r[8]) * 2; q = {(r[6] - r[2]) / s, (r[1] + r[3]) / s, s / 4, (r[5] + r[7]) / s}; }
  else { const float s = std::sqrt(1 + r[8] - r[0] - r[4]) * 2; q = {(r[1] - r[3]) / s, (r[2] + r[6]) / s, (r[5] + r[7]) / s, s / 4}; }
  return q;
}
void QuatRows(const Quat& q, float r[9]) {
  const float w = q.w, x = q.x, y = q.y, z = q.z;
  r[0] = 1 - 2 * (y * y + z * z); r[1] = 2 * (x * y + w * z);     r[2] = 2 * (x * z - w * y);
  r[3] = 2 * (x * y - w * z);     r[4] = 1 - 2 * (x * x + z * z); r[5] = 2 * (y * z + w * x);
  r[6] = 2 * (x * z + w * y);     r[7] = 2 * (y * z - w * x);     r[8] = 1 - 2 * (x * x + y * y);
}
Quat Slerp(Quat a, const Quat& b, float t) {
  float c = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
  if (c < 0) { a = {-a.w, -a.x, -a.y, -a.z}; c = -c; }
  float ka = 1 - t, kb = t;
  if (c < 0.9995f) { const float th = std::acos(c), s = std::sin(th); ka = std::sin((1 - t) * th) / s; kb = std::sin(t * th) / s; }
  Quat q{a.w * ka + b.w * kb, a.x * ka + b.x * kb, a.y * ka + b.y * kb, a.z * ka + b.z * kb};
  const float l = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
  return {q.w / l, q.x / l, q.y / l, q.z / l};
}
float Det3(const float r[9]) { return r[0] * (r[4] * r[8] - r[5] * r[7]) - r[1] * (r[3] * r[8] - r[5] * r[6]) + r[2] * (r[3] * r[7] - r[4] * r[6]); }

// A bone's pose between two steps: slerp the rotation, lerp scale and translation. Bones swing fast (a bite turns
// a jaw past 90 degrees in a tick), so a matrix lerp is not enough. False when the bone was hidden (zero scale),
// rescaled or mirrored, or jumped: drawn as the new step.
bool BlendBone(const M4& a, const M4& b, float t, M4& out) {
  if (std::fabs(b.m[12] - a.m[12]) + std::fabs(b.m[13] - a.m[13]) + std::fabs(b.m[14] - a.m[14]) > kBoneJump) return false;
  float ra[9], rb[9], len[3];
  for (int r = 0; r < 3; r++) {
    const float la = Len3(&a.m[r * 4]), lb = Len3(&b.m[r * 4]);
    if (la < 1e-6f || lb < 1e-6f || std::fabs(la - lb) > 0.5f * la) return false;
    for (int c = 0; c < 3; c++) { ra[r * 3 + c] = a.m[r * 4 + c] / la; rb[r * 3 + c] = b.m[r * 4 + c] / lb; }
    len[r] = la + (lb - la) * t;
  }
  if (Det3(ra) < 0.5f || Det3(rb) < 0.5f) return false;  // mirrored or sheared: no rotation to slerp
  float r[9];
  QuatRows(Slerp(QuatOf(ra), QuatOf(rb), t), r);
  out = a;
  for (int i = 0; i < 3; i++) for (int c = 0; c < 3; c++) out.m[i * 4 + c] = r[i * 3 + c] * len[i];
  for (int c = 12; c < 15; c++) out.m[c] = a.m[c] + (b.m[c] - a.m[c]) * t;
  return true;
}

uint32_t PoseBones(uint8_t* base, uint32_t anim) {
  const uint32_t skel = U32(base, anim + 12), list = skel ? U32(base, skel + 12) : 0;
  const uint32_t n = list ? U32(base, list + 8) : 0;
  return n <= 512 && U32(base, anim + 20) ? n : 0;
}

bool BlendActor(const ActorHist& h, float t, M4& out) {
  const M4 &a = h.prev, &b = h.curr;
  if (IsCut(h.pos2, &a.m[12], &b.m[12], h.n >= 3)) return false;
  float len[3];
  for (int r = 0; r < 3; r++) {
    const float la = Len3(&a.m[r * 4]), lb = Len3(&b.m[r * 4]);
    if (la < 1e-6f || lb < 1e-6f || std::fabs(la - lb) > 0.5f * la) return false;
    if (Dot3(&a.m[r * 4], &b.m[r * 4]) < 0) return false;  // a turn of more than about 90 degrees in a tick
    len[r] = la + (lb - la) * t;
  }
  for (int i = 0; i < 16; i++) out.m[i] = a.m[i] + (b.m[i] - a.m[i]) * t;
  float *x = &out.m[0], *y = &out.m[4], *z = &out.m[8];
  Norm(x);
  const float k = Dot3(y, x); for (int i = 0; i < 3; i++) y[i] -= k * x[i];
  Norm(y);
  float n[3] = {x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]};
  if (Dot3(n, z) < 0) for (float& v : n) v = -v;  // keep handedness
  for (int i = 0; i < 3; i++) { x[i] *= len[0]; y[i] *= len[1]; z[i] = n[i] * len[2]; }
  out.m[3] = a.m[3]; out.m[7] = a.m[7]; out.m[11] = a.m[11]; out.m[15] = a.m[15];
  return true;
}


template <typename F> void ForEachActor(uint8_t* base, F f) {
  const uint32_t table = U32(base, kActorSets);
  if (!table) return;
  for (int set = 0; set < 4; set++) {
    const uint32_t lst = U32(base, table + 0x1C + 4 * set);
    if (!lst) continue;
    const uint32_t count = U32(base, lst + 8), data = U32(base, lst + 20);
    if (!data || count > 100000) continue;
    for (uint32_t k = 0; k < count; k++) {
      const uint32_t info = U32(base, data + 4 * k), ga = info ? U32(base, info + 0xF4) : 0;
      if (ga && U32(base, ga + 0x50) == info && GaMatrix(base, ga)) f(info, ga);
    }
  }
}

// After a logic step: each actor's matrix. A new actor, or a game actor reused by another info, starts over.
void SnapshotActors(uint8_t* base) {
  ForEachActor(base, [&](uint32_t info, uint32_t ga) {
    ActorHist& h = g_actors[ga];
    if (h.tick != g.ticks - 1 || h.info != info) h.n = 0;
    memcpy(h.pos2, &h.prev.m[12], sizeof(h.pos2));
    h.prev = h.curr; h.curr = LoadM(base, GaMatrix(base, ga)); h.tick = g.ticks; h.info = info; h.n++;
  });
  for (auto it = g_actors.begin(); it != g_actors.end();) it = it->second.tick != g.ticks ? g_actors.erase(it) : ++it;
  // A pose not drawn for a step is stale; its object may be freed or reused.
  for (auto it = g_poses.begin(); it != g_poses.end();) it = it->second.tick + 1 < g.ticks ? g_poses.erase(it) : ++it;
}

// Only for the render module call: the drawn matrices.
void ApplyActors(uint8_t* base) {
  for (auto& [ga, h] : g_actors) {
    h.applied = false;
    if (g.t >= 1 || h.tick != g.ticks || h.n < 2 || U32(base, ga + 0x50) != h.info || !GaMatrix(base, ga)) continue;
    if (!memcmp(&h.prev, &h.curr, sizeof(M4))) continue;
    M4 out;
    if (!BlendActor(h, g.t, out)) continue;
    h.mat = GaMatrix(base, ga);
    h.saved = LoadM(base, h.mat);
    StoreM(base, h.mat, out);
    h.applied = true;
  }
}

void RestoreActors(uint8_t* base) {
  for (auto& [ga, h] : g_actors) if (h.applied) { StoreM(base, h.mat, h.saved); h.applied = false; }
}

void ResetHistory() { g_actors.clear(); g_poses.clear(); for (auto& [k, v] : g_views) for (auto& h : v) h.n = 0; }

// Traversals come and go with levels; a view site unused for 10 s is dropped. Its buffer goes back to a pool,
// not the heap, in case the game still holds the pointer.
std::vector<uint32_t> g_free_bufs;
void PruneViews() {
  for (auto it = g_views.begin(); it != g_views.end();) {
    bool used = false;
    for (auto& h : it->second) used |= h.tick + 300 > g.ticks;
    if (used) { ++it; continue; }
    for (auto& h : it->second) if (h.buf) g_free_bufs.push_back(h.buf);
    it = g_views.erase(it);
  }
  if (REXCVAR_GET(logic_interp_log)) {
    const uint64_t frames = std::max<uint64_t>(1, g.presents - g_pose_frames0);
    REXLOG_INFO("INTERP_VIEWS sites={} poses={} pose_us_per_frame={:.1f} poses_per_frame={:.1f}", g_views.size(),
                g_poses.size(), g_pose_us / frames, double(g_pose_calls) / frames);
    g_pose_us = 0; g_pose_calls = 0; g_pose_frames0 = g.presents;
  }
}

// Flags each physics actor's animation object, as the end of sub_821ABDA8 does, so the renderer evaluates
// its pose on a frame without logic (sub_82241BD0 consumes the flag); without it the mesh draws in bind pose.
void MarkPoses(uint8_t* base, uint32_t physics) {
  if (!base[physics + 0x10]) return;  // the module's enabled flag, as sub_821AB560 checks
  const uint32_t lst = U32(base, physics + 8);
  if (!lst) return;
  const uint32_t n = U32(base, lst + 8), data = U32(base, lst + 20);
  for (uint32_t i = 0; i < n; i++) {
    const uint32_t ga = U32(base, data + 4 * i), c = ga ? U32(base, ga + 124) : 0, anim = c ? U32(base, c + 32) : 0;
    if (anim && U32(base, anim + 12)) rex::memory::store_and_swap<uint32_t>(base + anim + 32, 0x80000000u);
  }
}

// logic_interp_log: the first player's drawn position and the main view, and every actor that moved.
void LogFrame(uint8_t* base) {
  uint32_t a = U32(base, kActorSets);
  if (!a || !(a = U32(base, a + 0x1C)) || !U32(base, a + 8) || !(a = U32(base, a + 20)) || !(a = U32(base, a))) return;
  const uint32_t player = U32(base, a + 0xF4);
  if (!player || !GaMatrix(base, player)) return;
  const M4 pm = LoadM(base, GaMatrix(base, player));
  // The main view's traversal (game-facts camera chain); its view at +0xA0 is the one this frame drew with.
  const uint32_t lst = U32(base, U32(base, 0x826F429C) + 0x34);
  const uint32_t vps = U32(base, U32(base, lst + 0x14) + 4 * U32(base, U32(base, 0x82671378) + 0x48));
  const uint32_t tr = U32(base, U32(base, U32(base, U32(base, U32(base, vps + 8) + 0x14)) + 0x1C) + 0x30);
  const M4 v = LoadM(base, tr + 0xA0), pr = LoadM(base, tr + 0x120);
  std::string s = fmt::format("INTERP_NODE f={} tick={} t={:.3f} node={:08X} pos={:.5f},{:.5f},{:.5f} view=", g.presents,
                              g.ticks, g.t, player, pm.m[12], pm.m[13], pm.m[14]);
  for (float x : v.m) s += fmt::format("{:.6g},", x);
  s += " proj=";
  for (float x : pr.m) s += fmt::format("{:.6g},", x);
  REXLOG_INFO("{}", s);
  s = fmt::format("INTERP_ACTORS f={} ", g.presents);
  for (auto& [ga, h] : g_actors) {
    const float d[3] = {h.curr.m[12] - h.prev.m[12], h.curr.m[13] - h.prev.m[13], h.curr.m[14] - h.prev.m[14]};
    if (ga == player || h.n < 2 || Len3(d) < 0.005f || !GaMatrix(base, ga)) continue;
    std::string name;
    for (uint32_t p = U32(base, h.info + 8), i = 0; p && i < 40; i++) { const char c = char(base[p + i]); if (!c) break; name += c == ' ' ? '_' : c; }
    const M4 m = LoadM(base, GaMatrix(base, ga));
    s += fmt::format("{}@{:08X}={:.4f},{:.4f},{:.4f} ", name, ga, m.m[12], m.m[13], m.m[14]);
  }
  REXLOG_INFO("{}", s);
}
}  // namespace

// The game's update step (game_step_floor hook, sub_8223C6C0): with logic_30hz_interp, the step of this
// frame replaces the raw frame time. Returns false when the setting is off.
bool LogicInterpStep(double& step) {
  if (!g.on) return false;
  step = g.clock.step;
  return true;
}

uint64_t LogicInterpTicks() { return g_pub_ticks; }
double LogicInterpTime() { return g_pub_time; }
void LogicInterpOnPresent() { g.presents++; }

REX_EXTERN(__imp__sub_822C3BF0);
REX_HOOK_RAW(sub_822C3BF0) {
  if (!g.begun) BeginFrame(base);  // a module list run outside the engine frame
  g.begun = false;
  if (!g.on) { __imp__sub_822C3BF0(ctx, base); return; }
  const uint32_t self = ctx.r3.u32, arg = ctx.r4.u32;
  for (int i = 0; i < int(U32(base, U32(base, self + 8) + 8)); i++) {
    const uint32_t mod = U32(base, U32(base, U32(base, self + 8) + 20) + 4 * i);
    const uint32_t fn = U32(base, U32(base, mod) + 72);
    if (fn == kPhysicsModule && !g.tick) MarkPoses(base, mod);
    if (!g.tick && fn != kRenderModule) continue;
    if (fn == kRenderModule) {
      if (g.tick) SnapshotActors(base);
      ApplyActors(base);
    }
    ctx.r3.u64 = mod;
    ctx.r4.u64 = arg;
    ctx.lr = 0x822C3C38;
    rex::runtime::ResolveIndirectFunction(fn)(ctx, base);
    if (fn == kRenderModule) {
      if (REXCVAR_GET(logic_interp_log)) LogFrame(base);  // before the restore: logs the drawn matrices
      RestoreActors(base);
    }
  }
}

// logic_interp_log, also with the setting off: per frame, how far the player's drawn bones moved in the model
// since the last frame (mean, mm). Even values mean smooth poses; 30 Hz poses show one move every few frames.
void LogPose(uint8_t* base, uint32_t anim, uint32_t n, bool blended, uint32_t snapped = 0) {
  uint32_t a = U32(base, kActorSets);
  if (!a || !(a = U32(base, a + 0x1C)) || !U32(base, a + 8) || !(a = U32(base, a + 20)) || !(a = U32(base, a))) return;
  const uint32_t ga = U32(base, a + 0xF4), c = ga ? U32(base, ga + 124) : 0;
  if (!c || U32(base, c + 32) != anim) return;
  static uint64_t frame = ~0ull;
  static std::vector<float> last;
  if (frame == g.presents) return;
  frame = g.presents;
  const uint32_t mats = U32(base, anim + 20);
  std::vector<float> pos(3 * n);
  for (uint32_t i = 0; i < 3 * n; i++) pos[i] = F32(base, mats + 64 * (i / 3) + 48 + 4 * (i % 3));
  double sum = 0;
  if (last.size() == pos.size())
    for (uint32_t i = 0; i < n; i++) { const float d[3] = {pos[3 * i] - last[3 * i], pos[3 * i + 1] - last[3 * i + 1], pos[3 * i + 2] - last[3 * i + 2]}; sum += Len3(d); }
  last = pos;
  REXLOG_INFO("INTERP_POSE f={} tick={} t={:.3f} bones={} blended={} snapped={} d={:.4f}", g.presents, g.ticks, g.t, n, blended,
              snapped, 1000 * sum / n);
}

// The palette builder, called by sub_82241BD0 right after it evaluates the pose into anim +0x14.
REX_EXTERN(__imp__sub_823F3F20);
REX_HOOK_RAW(sub_823F3F20) {
  const uint32_t anim = ctx.r3.u32;
  const bool log = REXCVAR_GET(logic_interp_log);
  const uint32_t n = g.on || log ? PoseBones(base, anim) : 0;
  if (!n || !g.on) {
    if (n && log) LogPose(base, anim, n, false);
    __imp__sub_823F3F20(ctx, base);
    return;
  }
  const auto t0 = log ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
  const auto cost = [&] { if (log) { g_pose_us += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count(); g_pose_calls++; } };
  const uint32_t mats = U32(base, anim + 20);
  PoseHist& h = g_poses[mats];
  if (g.tick && h.tick != g.ticks) {  // the first draw after a logic step: its pose
    if (h.tick != g.ticks - 1 || h.curr.size() != n || h.anim != anim) h.n = 0;  // a new owner of the buffer
    std::swap(h.prev, h.curr);
    h.curr.resize(n);
    for (uint32_t i = 0; i < n; i++) h.curr[i] = LoadM(base, mats + 64 * i);
    h.anim = anim;
    h.tick = g.ticks;
    h.n++;
  }
  bool blend = g.t < 1 && h.tick == g.ticks && h.n >= 2 && h.prev.size() == n && h.anim == anim;
  static std::vector<M4> out, live;
  out.resize(n);
  // A bone that snaps (hidden by a zero scale, or switched) is drawn as it is; when many do, the pose snapped.
  uint32_t snapped = 0;
  for (uint32_t i = 0; blend && i < n; i++) {
    if (BlendBone(h.prev[i], h.curr[i], g.t, out[i])) continue;
    out[i] = h.curr[i];
    blend = ++snapped * 4 <= n;
  }
  if (!blend) {
    cost();
    if (log) LogPose(base, anim, n, false, snapped);
    __imp__sub_823F3F20(ctx, base);
    return;
  }
  live.resize(n);
  for (uint32_t i = 0; i < n; i++) { live[i] = LoadM(base, mats + 64 * i); StoreM(base, mats + 64 * i, out[i]); }
  cost();
  if (log) LogPose(base, anim, n, true, snapped);
  __imp__sub_823F3F20(ctx, base);
  const auto t1 = log ? std::chrono::steady_clock::now() : t0;
  for (uint32_t i = 0; i < n; i++) StoreM(base, mats + 64 * i, live[i]);  // as the game left them
  if (log) g_pose_us += std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t1).count();
}

REX_EXTERN(__imp__sub_822E3ED8);
REX_HOOK_RAW(sub_822E3ED8) {
  if (!g.on) { __imp__sub_822E3ED8(ctx, base); return; }
  // One history per traversal and call site (a traversal sets one view per pass); a call site that runs
  // more than once per frame is told apart by its order.
  static uint64_t frame_seen = ~0ull;
  static std::unordered_map<uint64_t, uint32_t> order;
  if (frame_seen != g.presents) { frame_seen = g.presents; order.clear(); }
  const uint64_t site = uint64_t(ctx.r3.u32) << 32 | uint32_t(ctx.lr);
  auto& sites = g_views[site];
  const uint32_t k = order[site]++;
  if (sites.size() <= k) sites.resize(k + 1);
  ViewHist& h = sites[k];
  if (h.tick != g.ticks) {  // first view of this site since the last logic step
    if (h.tick != g.ticks - 1) h.n = 0;
    const M4 w = RigidInv(h.prev);
    memcpy(h.eye2, &w.m[12], sizeof(h.eye2));
    h.prev = h.curr; h.curr = LoadM(base, ctx.r4.u32); h.tick = g.ticks; h.n++;
  }
  M4 out;
  if (g.t < 1 && h.n >= 2 && BlendView(h, g.t, out)) {
    // The game keeps the view pointer past this call, so the blend lives in a guest buffer of its own.
    if (!h.buf && !g_free_bufs.empty()) { h.buf = g_free_bufs.back(); g_free_bufs.pop_back(); }
    if (!h.buf) h.buf = rex::system::kernel_state()->memory()->SystemHeapAlloc(64, 16);
    StoreM(base, h.buf, out);
    ctx.r4.u64 = h.buf;
  }
  __imp__sub_822E3ED8(ctx, base);
}

REX_EXTERN(__imp__sub_82332E48);
REX_HOOK_RAW(sub_82332E48) {
  if (g.on && !g.tick) return;  // without this the startup logos stall
  __imp__sub_82332E48(ctx, base);
}

// The engine frame (sub_8223C4B8) reads the pads (sub_822EEA38), runs the module list and updates movies
// (sub_82332E48). The decision whether logic runs is made at its start so all three follow it: the game
// turns a press or a movie's end into a one-frame event, which scripts on a frame without logic never see.
REX_EXTERN(__imp__sub_8223C4B8);
REX_HOOK_RAW(sub_8223C4B8) {
  BeginFrame(base);
  __imp__sub_8223C4B8(ctx, base);
}

REX_EXTERN(__imp__sub_822EEA38);
REX_HOOK_RAW(sub_822EEA38) {
  if (g.on && !g.tick) return;
  __imp__sub_822EEA38(ctx, base);
}
