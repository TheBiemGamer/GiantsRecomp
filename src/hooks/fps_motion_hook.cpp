// Keeps script-driven motion at the console's 30 FPS speed at any frame rate.
//
// The game runs every actor's script once per frame. A few global.bld scripts add or lerp a fixed
// amount per run instead of per second, so at 120 FPS they act four times as often. Each is fixed at
// its own op (index in the script's op list, as grtool prints it), with n = frame step x 30:
//   CameraControl.ai "Camera - Update Player Cam Target"
//     65  trail limit = speed / 4.285 x Frame Rate Scale: Frame Rate Scale reads its 30 FPS value
//     71  velocity target step, from that limit (OpDisplace): length x n
//     75  camera target lerp 0.1 per run (OpDisplace): 1 - 0.9^n of the distance
//   CameraControl.ai "Camera - Game Camera - Update Look At Position"
//     337 camera speed change per run (Scratch G1): x n
//     353 the eye anchor moves toward its target by its speed per run, or within 5 ft by a fraction
//         k of the distance (actor set-position): moved fraction 1 - (1 - k)^n, about k x n when far
//   movementUpdate.ai "Movement - Displace Velocity" (ops 686-711): adds a fixed speed to the mover's
//     velocity. Many attacks call it on every run while they last (Spyro's X lunge, Bash's roll). A
//     call site that runs again on the next frame gets the full push on every 30 Hz tick of game time
//     instead of a scaled push per frame: the console adds it at the start of each 1/30 s frame, and a
//     push spread over the frame travels less (Spyro's lunge: 8 % less at 240 FPS). A single push is
//     left as it is, and so is mode 1, which sets the velocity instead of adding to it. Calls from
//     movementUpdate.ai itself ("Update Force on Mover": gravity x frame time) are left alone too:
//     pushed once per tick they left a falling player hanging in the air above 30 FPS.
//     Some call sites rebuild the velocity on every run instead (FireElf's dash pushes the dash speed, then sets
//     it; Pandoran's tackle pushes a heading, then sets the speed). A run without the push stops the mover, so the
//     hook learns such a site from that collapse and gives it the full push on every frame. The console takes the
//     ground friction off a rebuilt velocity once per 1/30 s, not once per frame, so the physics step hook takes
//     the missing loss off the mover's moves until it stops or speeds up again.
//   Leaves_Blowing_Controller.ai (level include, "Main loop") op 148: each leaf drifts 0.07 ft per run (OpDisplace):
//     length x n.
//   rotatingBlade02.ai (arena blades, "on") ops 202 and 204: turn the blade arm and the blade by a fixed
//     angle per run (rotate-by setters): angle x n.
//   Projectiles.ai "Check for Expiry - Time" op 1018: lifetime >= expiration time. A projectile moves on the frames
//     before the check passes, so at 30 FPS it stops on the last whole 1/30 s tick before its time (Spyro's
//     fireball: 13 ticks of its 0.45 s) and above 30 FPS close to the time itself (+3.6 % range at 165 FPS).
//     The compare reads the lifetime rounded up to whole ticks.
//   009_Eruptor.ai op 1163: the lava ball leaves the hand when the throw animation's percent remaining is <= 84. The
//     console sees it fall 10 per 1/30 s tick, so the ball leaves at 80. Above 30 FPS it left up to a tick early from
//     a hand 1.2 m lower, passed Eruptor's own landing check at once and splashed at his feet. The compare reads the
//     value at the animation's last whole tick since it started. Doing this for every animation check broke
//     Dino-Rang's boomerang (some animations fall unevenly or stop at once), so only this one changes.
//   The physics step (sub_821ABDA8, native): a single push that decays travels v x (1/30 - frame step) / 2 farther
//     above 30 FPS; that distance is taken from the mover's next moves (see the hook).
//   movementUpdate.ai op 499 pulls an airborne mover down. Near the ground the pull is a fixed 10 ft/s per run (a
//     longer fall pulls by gravity x frame time instead). The console pulls once per 1/30 s tick, the first time one
//     tick after the mover leaves the ground. Pulled on every frame, a step off a small ledge falls steeper, and the
//     script keeps that steeper velocity after landing, so the skid ends sooner (Wizard's walk: -4.6 % at 165 FPS).
//     The pull comes on the frame nearest each whole tick of airborne time, and on none between. While the script's
//     "trying to move with stick" is set, every frame keeps its pull: changed there, faster walkers that step off
//     before the release walked 0.5 % farther at 120 FPS.
//   Ground movement (sub_821A5A80, native): a mover starting from rest skips the deceleration for its first
//     1/30 s, as on the console (see the hook).
//   After that pull the script keeps the pulled vy, and ground movement turns it into speed until the script's
//     horizontal speed reaches 0. The console checks that once per tick, so its skid stops up to a tick sooner
//     (Spyro's short walk ends at a 7 mm drop: +2.5 % at 165 FPS). It stops on the console's tick from the release.
//   Some scripts push every run and cap the speed with "Movement - Set Velocity" (Terrafin's burrow, Bug Man's drift).
//     The console slows the mover once per tick after the cap, so it moves at the cap minus one tick of deceleration;
//     above 30 FPS it moved at the cap (Bug Man's drift: +30 % at 165 FPS). Ground movement holds that speed.
// The same op classes also place things at fixed offsets elsewhere, so only these instances change.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

#include "script_objects.h"

REXCVAR_DEFINE_BOOL(frame_rate_motion_fix, true, "Game",
                    "Keeps the camera follow, attack lunges, dashes and pushes, projectile range, blowing leaves and arena blades at the console's speed at any frame rate.");

namespace {
using namespace giantsrecomp::script;

constexpr uint32_t kScriptInfo = 0x82671B1C;  // the running script (tfbScriptInfo)
constexpr uint32_t kScriptActor = 0x82671B0C;  // the actor movementUpdate.ai runs for, while it runs
constexpr uint32_t kPc = 0x82671E24;          // index of the next op, so the running op is PC - 1
constexpr uint32_t kFrameStep = 0x826F8B94;   // this frame's clamped step, before time scale
constexpr uint32_t kLengthField = 0x24;       // OpDisplace length operand
constexpr uint32_t kModeField = 0x20;         // OpDisplace: 0 add, 1 set, 2 add in the actor's own frame
constexpr uint32_t kTargetField = 0x1C;       // OpSetValue target
constexpr uint32_t kActorPos = 0x3C;
constexpr uint32_t kMacro = 0x826AE584;       // the macro definition whose body is running
constexpr uint32_t kBlockCount = 0x826AE594, kBlocks = 0x826AE59C;  // block stack: (op list, start PC, op)

constexpr int kRateOp = 65, kStepOp = 71, kLerpOp = 75, kDistOp = 289, kAccelOp = 337, kMoveOp = 353;
constexpr uint32_t kSelf = 0x826AE57C;      // +0x1C: the actor whose script runs
constexpr int kPushFirst = 686, kPushLast = 711;  // movementUpdate.ai "Movement - Displace Velocity" body
constexpr int kAirPullCall = 499, kPushAdd = 691;  // movementUpdate.ai's 10 ft/s downward pull on an airborne mover
constexpr int kStickSet = 186, kStickClear = 612;  // movementUpdate.ai: "trying to move with stick" <- 1, <- 0
constexpr int kLeafOp = 148;
constexpr int kArmSpinOp = 202, kBladeSpinOp = 204;
constexpr int kExpiryOp = 1018;
constexpr uint32_t kCompareField = 0x20, kCompareAtLeast = 2;  // OpCheckValue's compare code
constexpr double kLerp = 0.1;

uint32_t g_camera = 0, g_movement = 0, g_projectiles = 0;  // the scripts, once found
uint32_t g_expiry_right = 0;  // the expiry check's right operand, from OpCheckValue's entry until its compare
constexpr uint32_t kAnimRemainingGetter = 0x821D9078;  // the member getter of an animation's percent remaining
constexpr uint32_t kMemberGetter = 0xC;
constexpr int kLavaReleaseOp = 1163;
uint32_t g_eruptor = 0;  // 009_Eruptor.ai, once found
uint32_t g_anim_right = 0;  // the release check's right operand, from OpCheckValue's entry until its compare
uint64_t g_anim_key = 0;
// The release check's view of its animation, by check op and actor: last value and time, the value's fall per tick,
// and the ticks since the animation started (unknown below 0).
struct AnimClock { uint32_t frame; double time; float value; double step, ticks; };
std::unordered_map<uint64_t, AnimClock> g_anim;
uint32_t g_frame = 0;
// An airborne mover's pulls, by movement controller: last frame, airborne time in ticks, pulls given.
struct Air { uint32_t frame; double ticks; int pulls; };
std::unordered_map<uint32_t, Air> g_air;
std::unordered_map<uint32_t, bool> g_stick;  // by actor: the script's "trying to move with stick"
// The running push is the airborne pull; only its fixed 10 ft/s form (near the ground) changes, not gravity x step.
bool g_air_pull = false;
constexpr float kAirPull = 10.f;
struct Push { uint32_t call, actor, frame, first; double due, factor, last; bool own; float length; };  // first: of this run of frames
// Call sites whose push rebuilds the velocity on every run, such as Fire Elf's dash (the script clears the speed
// between runs): skipping a run stops the mover, so they push on every frame. The other streak sites add up. A site
// is kept with its op's bytes, so another level's op at the same address does not match.
struct Site { uint32_t call; uint8_t op[32]; };
Site g_set_sites[64] = {};
int g_set_count = 0, g_set_next = 0;
// A skipped run that stopped the mover: the site rebuilds the velocity for the rest of that run of frames (first: its
// first frame). A stop in a second run learns the site.
Push* g_length_push = nullptr;  // the push whose length the next evaluation reads
Push g_pushes[64] = {};
double g_time = 0.0;  // game time, in s
// A mover's speed after its last physics step.
// drag: speed the console would lack after a rebuilt velocity (see the physics step hook); decel: ground deceleration,
// 80 ft/s^2 until seen.
struct Mover { uint32_t frame; float speed, x, z; bool streak; float drag, decel = 24.384f; };
std::unordered_map<uint32_t, Mover> g_movers;  // by actor
// A single push's extra distance above 30 FPS, taken from the mover's next frames (see the physics step hook).
// Paid as the mover slows down, in proportion to the speed it loses, or bit by bit at a steady speed; dropped on a
// sudden stop or after 1 s.
struct Debt { uint32_t actor, frame; double distance, peak, booked; };
Debt g_debts[64] = {};
constexpr uint32_t kController = 0xF4, kVelocity = 0x58, kMoverActor = 0x50;
constexpr uint32_t kMoveFlags = 0x68, kAirborne = 0x200;  // controller flags, as ground movement reads them
constexpr float kFoot = 0.3048f;  // script lengths are feet
// A push: a speed rise in one frame of more than 3 m/s and faster than 400 m/s^2 (Sunburn's dash accelerates at 306).
constexpr float kJump = 3.f, kJumpRate = 400.f;
// The op's second word holds its run state (bit 0 is set while it runs), so it is left out.
bool SameOp(uint8_t* base, const Site& site) {
  return Readable(base, site.call, 32) && !std::memcmp(base + site.call, site.op, 4) &&
         !std::memcmp(base + site.call + 8, site.op + 8, 24);
}
bool SetSite(uint8_t* base, uint32_t call) {
  for (int i = 0; i < g_set_count; ++i)
    if (g_set_sites[i].call == call) return SameOp(base, g_set_sites[i]);
  return false;
}
void Learn(uint8_t* base, uint32_t call) {
  if (!Readable(base, call, 32)) return;
  Site* site = nullptr;
  for (int i = 0; i < g_set_count; ++i)
    if (g_set_sites[i].call == call) site = &g_set_sites[i];
  if (!site) site = &g_set_sites[g_set_count < 64 ? g_set_count++ : (g_set_next++ % 64)];
  site->call = call;
  std::memcpy(site->op, base + call, 32);
}
// A skipped run that stopped the mover: the site rebuilds the velocity for the rest of that run of frames (first: its
// first frame). A stop in a second run learns the site, once the push goes on after it: an attack that ends on a
// skipped run (Terrafin's dig) stops the mover too, but pushes no more.
struct Collapse { Site site; uint32_t first, frame; int runs; bool pending; };
Collapse g_collapses[16] = {};
int g_collapse_next = 0;
Collapse* FindCollapse(uint8_t* base, uint32_t call) {
  for (Collapse& c : g_collapses)
    if (call && c.site.call == call && SameOp(base, c.site)) return &c;
  return nullptr;
}
void Unlearn(uint32_t call) {
  for (int i = 0; i < g_set_count; ++i)
    if (g_set_sites[i].call == call) g_set_sites[i--] = g_set_sites[--g_set_count];
  for (Collapse& c : g_collapses)
    if (c.site.call == call) c = {};
}
bool Rebuilds(uint8_t* base, uint32_t call, uint32_t first) {
  const Collapse* c = FindCollapse(base, call);
  return SetSite(base, call) || (c && c->first == first);
}
uint32_t g_rejected[64] = {};
int g_rejected_count = 0;

uint32_t g_scaling_length = 0;  // the OpDisplace length operand the next evaluation scales
double g_factor = 1.0;
double g_move_ticks = 0.0;  // nonzero inside op 353
double g_spin_ticks = 0.0;  // nonzero inside the arena blades' spin ops
double g_move_distance = 0.0;  // the eye anchor's distance to its target (Scratch G2, op 289)

bool On() { return REXCVAR_GET(frame_rate_motion_fix); }
uint32_t U32(uint8_t* base, uint32_t a) { return rex::memory::load_and_swap<uint32_t>(base + a); }
double Ticks(uint8_t* base) { return rex::memory::load_and_swap<float>(base + kFrameStep) * 30.0; }
int RunningOp(uint8_t* base) { return int(U32(base, kPc)) - 1; }

uint32_t Op(uint8_t* base, uint32_t script, int index) {
  uint32_t list = 0, count = 0, items = 0, op = 0;
  if (!ReadU32(base, script + 0x14, list) || !ReadU32(base, list + 8, count) || uint32_t(index) >= count ||
      !ReadU32(base, list + 0x14, items) || !ReadU32(base, items + 4 * uint32_t(index), op)) {
    return 0;
  }
  return op;
}

bool ScriptIs(uint8_t* base, uint32_t script, const char* file) {
  uint32_t name = 0;
  const uint8_t* text = ReadU32(base, script + 8, name) ? Readable(base, name & ~1u, 128) : nullptr;
  return text && std::memchr(text, 0, 128) && std::strstr(reinterpret_cast<const char*>(text), file);
}

bool MacroIs(uint8_t* base, uint32_t script, int index, const char* name) {
  const uint32_t macro = Op(base, script, index);
  return macro && NameIs(base, macro + 8, name);
}

// The macro-call op that entered the running macro: the block under the macro's own block.
uint32_t CallSite(uint8_t* base) {
  const uint32_t macro = U32(base, kMacro), blocks = U32(base, kBlocks);
  for (uint32_t i = std::min(U32(base, kBlockCount), 64u); i-- > 1;) {
    if (Readable(base, blocks + 12 * i, 12) && U32(base, blocks + 12 * i + 8) == macro) return U32(base, blocks + 12 * (i - 1) + 8);
  }
  return 0;
}

// True when op is in the script's own op list (macro bodies included).
bool InScript(uint8_t* base, uint32_t script, uint32_t op) {
  uint32_t list = 0, count = 0, items = 0;
  if (!op || !ReadU32(base, script + 0x14, list) || !ReadU32(base, list + 8, count) || !ReadU32(base, list + 0x14, items) ||
      !Readable(base, items, 4 * std::min(count, 65536u)))
    return false;
  for (uint32_t i = 0; i < std::min(count, 65536u); ++i)
    if (U32(base, items + 4 * i) == op) return true;
  return false;
}

// Runs for an OpDisplace at one of the fixed indices, in a script not looked at yet.
void Identify(uint8_t* base, uint32_t script) {
  for (int i = 0; i < g_rejected_count; ++i)
    if (g_rejected[i] == script) return;
  if (g_rejected_count < 64) g_rejected[g_rejected_count++] = script;
  if (!g_camera && ScriptIs(base, script, "CameraControl.ai") &&
      MacroIs(base, script, 47, "Camera - Update Player Cam Target") &&
      MacroIs(base, script, 197, "Camera - Game Camera - Update Look At Position")) {
    g_camera = script;
  } else if (!g_movement && ScriptIs(base, script, "movementUpdate.ai") &&
             MacroIs(base, script, 670, "Movement - Displace Velocity")) {
    g_movement = script;
  }
}
// The airborne pull's factor: 1 on the frame nearest each whole 1/30 s tick of airborne time, else 0 (see the top).
double AirPull(uint8_t* base, double n) {
  const uint32_t actor = U32(base, kScriptActor);
  uint32_t ctl = 0;
  if (!ReadU32(base, actor + kController, ctl) || !(U32(base, ctl + kMoveFlags) & kAirborne)) return 1.0;
  Air& a = g_air[ctl];
  if (g_stick[actor]) { a = {g_frame, 0.0, 0}; return 1.0; }
  if (a.frame + 1 != g_frame) a.ticks = 0.0, a.pulls = 0;
  a.frame = g_frame;
  a.ticks += n;
  if (a.ticks + 0.5 * n + 1e-6 < a.pulls + 1) return 0.0;
  ++a.pulls;
  return 1.0;
}

}  // namespace

// OpDisplace execute (r3 = op).
REX_EXTERN(__imp__sub_821CD6B8);
REX_HOOK_RAW(sub_821CD6B8) {
  if (On()) {
    const int pc = RunningOp(base);
    const bool camera_op = pc == kStepOp || pc == kLerpOp;
    const bool push_op = pc >= kPushFirst && pc <= kPushLast && U32(base, ctx.r3.u32 + kModeField) != 1;
    // A level script, loaded per level, so it is checked by name on each run; at n near 1 and below, 30 FPS stays as is.
    if (pc == kLeafOp && Ticks(base) < 0.95 && ScriptIs(base, U32(base, kScriptInfo), "Leaves_Blowing_Controller.ai")) {
      g_factor = Ticks(base);
      g_scaling_length = U32(base, ctx.r3.u32 + kLengthField);
    }
    if (camera_op || push_op) {
      const uint32_t script = U32(base, kScriptInfo);
      if ((!g_camera && camera_op) || (!g_movement && push_op)) Identify(base, script);
      if (camera_op && script == g_camera) {
        const double n = Ticks(base);
        g_factor = pc == kLerpOp ? (1.0 - std::pow(1.0 - kLerp, n)) / kLerp : n;
        g_scaling_length = U32(base, ctx.r3.u32 + kLengthField);
      } else if (push_op && script == g_movement) {
        const uint32_t call = CallSite(base), actor = U32(base, U32(base, kSelf) + 0x1C);
        Push* slot = &g_pushes[0];
        for (Push& p : g_pushes) {
          if (p.call == call && p.actor == actor) { slot = &p; break; }
          if (p.frame < slot->frame) slot = &p;
        }
        if (slot->call != call || slot->actor != actor) *slot = {call, actor, g_frame - 2, 0, 0.0, 1.0, 0.0, InScript(base, g_movement, call)};
        const double n = Ticks(base);
        if (slot->frame + 1 != g_frame && slot->frame != g_frame) slot->first = g_frame;
        if (slot->own || Rebuilds(base, call, slot->first)) {
          slot->factor = 1.0;  // movementUpdate.ai's own pushes (gravity, forces) already scale by the frame time
        } else if (slot->frame + 1 != g_frame && slot->frame != g_frame) {
          slot->due = 0.0, slot->factor = 1.0;  // a push's first run, or a single push: as on console
        } else if (slot->frame + 1 == g_frame && n > 0.9) {
          slot->factor = n;
        } else if (slot->frame + 1 == g_frame) {
          // Ticks start where the previous frames' steps add up, as the attack's timer counts them: adding this
          // frame's own step gave a lunge that ended mid-frame an extra tick (11 pushes instead of 10).
          slot->due += slot->last;
          slot->factor = std::floor(slot->due + 0.002);
          slot->due -= slot->factor;
        }
        if (slot->frame != g_frame) slot->last = n;
        slot->frame = g_frame;
        g_factor = slot->factor;
        g_air_pull = slot->own && n < 0.95 && pc == kPushAdd && call == Op(base, g_movement, kAirPullCall);
        g_length_push = slot;
        g_scaling_length = U32(base, ctx.r3.u32 + kLengthField);
      }
    }
  }
  __imp__sub_821CD6B8(ctx, base);
  g_scaling_length = 0;
  g_length_push = nullptr;
  g_air_pull = false;
}

// The value evaluator: OpDisplace evaluates its length first, through this.
REX_EXTERN(__imp__sub_821E4358);
REX_HOOK_RAW(sub_821E4358) {
  if (!g_scaling_length || ctx.r3.u32 != g_scaling_length) {
    __imp__sub_821E4358(ctx, base);
    return;
  }
  const uint32_t out = ctx.r4.u32;
  g_scaling_length = 0;
  __imp__sub_821E4358(ctx, base);
  if (ctx.r3.u32) {
    const float length = rex::memory::load_and_swap<float>(base + out);
    if (g_length_push) g_length_push->length = length;
    if (g_air_pull && std::abs(length - kAirPull) < 1e-3f) g_factor = AirPull(base, Ticks(base));
    rex::memory::store_and_swap<float>(base + out, float(length * g_factor));
  }
}

// OpSetValue execute (r3 = op).
void LoadScreenOnSet(uint8_t* base, uint32_t op);
REX_EXTERN(__imp__sub_821E1168);
REX_HOOK_RAW(sub_821E1168) {
  const int pc = g_camera && On() && U32(base, kScriptInfo) == g_camera ? RunningOp(base) : -1;
  if (pc == kMoveOp) {
    const uint32_t value = StackItem(base, Op(base, g_camera, kDistOp) + kTargetField, 0) + 0x20;
    g_move_distance = value > 0x20 && Readable(base, value, 4) ? rex::memory::load_and_swap<float>(base + value) : 0.0;
    g_move_ticks = Ticks(base);
  }
  const int run_op = On() ? RunningOp(base) : -1;
  // A level script, so it is checked by name; at n near 1 and below, 30 FPS stays as is.
  if ((run_op == kArmSpinOp || run_op == kBladeSpinOp) && Ticks(base) < 0.95 &&
      ScriptIs(base, U32(base, kScriptInfo), "rotatingBlade02.ai"))
    g_spin_ticks = Ticks(base);
  const uint32_t set_op = ctx.r3.u32;
  if (g_movement && On() && U32(base, kScriptInfo) == g_movement && (run_op == kStickSet || run_op == kStickClear) &&
      set_op == Op(base, g_movement, run_op)) {
    // The set runs in the player's own script (Face and Move), the clear in Update Force on Mover for that actor.
    g_stick[run_op == kStickSet ? U32(base, U32(base, kSelf) + 0x1C) : U32(base, kScriptActor)] = run_op == kStickSet;
  }
  __imp__sub_821E1168(ctx, base);
  LoadScreenOnSet(base, set_op);
  g_move_ticks = 0.0;
  g_spin_ticks = 0.0;
  if (pc == kAccelOp) {
    const uint32_t value = StackItem(base, ctx.r3.u32 + kTargetField, 0) + 0x20;  // a ValueInfo's value
    if (value > 0x20 && Readable(base, value, 4))
      rex::memory::store_and_swap<float>(base + value,
                                         float(rex::memory::load_and_swap<float>(base + value) * Ticks(base)));
  }
}

// Actor set-position (r3 = actor, r4 = new position). Op 353's distance change lands here.
REX_EXTERN(__imp__sub_821CA770);
REX_HOOK_RAW(sub_821CA770) {
  if (g_move_ticks != 0.0) {
    const uint32_t actor = ctx.r3.u32, to = ctx.r4.u32;
    float from[3], step[3];
    double length = 0.0;
    for (int i = 0; i < 3; ++i) {
      from[i] = rex::memory::load_and_swap<float>(base + actor + kActorPos + 4 * i);
      step[i] = rex::memory::load_and_swap<float>(base + to + 4 * i) - from[i];
      length += double(step[i]) * step[i];
    }
    // Op 342's near branch (distance under 5 ft) steps a fraction of the distance; the far branch a fixed speed.
    const double k = g_move_distance > 0.0 && g_move_distance < 5.0 ? std::sqrt(length) / g_move_distance : 0.0;
    const double factor = k > 0.0 && k < 1.0 ? (1.0 - std::pow(1.0 - k, g_move_ticks)) / k : g_move_ticks;
    for (int i = 0; i < 3; ++i)
      rex::memory::store_and_swap<float>(base + to + 4 * i, float(from[i] + step[i] * factor));
  }
  __imp__sub_821CA770(ctx, base);
}

// Rotate-by setters (r4 = angle in degrees): each set turns the actor at once.
void ScaledSpin(PPCContext& ctx, uint8_t* base, void (*set)(PPCContext&, uint8_t*)) {
  const uint32_t angle = ctx.r4.u32;
  const float before = g_spin_ticks != 0.0 ? rex::memory::load_and_swap<float>(base + angle) : 0.f;
  if (g_spin_ticks != 0.0) rex::memory::store_and_swap<float>(base + angle, float(before * g_spin_ticks));
  set(ctx, base);
  if (g_spin_ticks != 0.0) rex::memory::store_and_swap<float>(base + angle, before);
}
REX_EXTERN(__imp__sub_821C7138);
REX_HOOK_RAW(sub_821C7138) { ScaledSpin(ctx, base, __imp__sub_821C7138); }
REX_EXTERN(__imp__sub_821C7230);
REX_HOOK_RAW(sub_821C7230) { ScaledSpin(ctx, base, __imp__sub_821C7230); }
REX_EXTERN(__imp__sub_821C7348);
REX_HOOK_RAW(sub_821C7348) { ScaledSpin(ctx, base, __imp__sub_821C7348); }

// OpCheckValue's entry (r3 = op), from OpCheckValueHook.
void FpsExpiryCheck(uint8_t* base, uint32_t op) {
  g_expiry_right = 0;
  g_anim_right = 0;
  if (On() && Ticks(base) < 0.95 && RunningOp(base) == kLavaReleaseOp) {
    const uint32_t script = U32(base, kScriptInfo);
    uint32_t getter = 0;
    if (ReadU32(base, LastItem(base, op + 0x1C) + kMemberGetter, getter) && getter == kAnimRemainingGetter &&
        (script == g_eruptor || ScriptIs(base, script, "009_Eruptor.ai"))) {
      g_eruptor = script;
      g_anim_right = U32(base, op + 0x24);
      g_anim_key = uint64_t(op) << 32 | U32(base, U32(base, kSelf) + 0x1C);
      return;
    }
  }
  if (!On() || RunningOp(base) != kExpiryOp || Ticks(base) >= 0.95 || U32(base, op + kCompareField) != kCompareAtLeast)
    return;
  const uint32_t script = U32(base, kScriptInfo);
  if (script != g_projectiles) {
    if (!NameIs(base, LastItem(base, op + 0x1C) + 0x1C, "lifetime") || !ScriptIs(base, script, "Projectiles.ai")) return;
    g_projectiles = script;
  }
  g_expiry_right = U32(base, op + 0x24);
}

// OpCheckValue's compare (r3 = the right operand, r5 = the left value, a copy on the caller's stack).
REX_EXTERN(__imp__sub_821E4410);
// The animation value at its last whole tick: falls by `step` per 1/30 s from 100 at the start.
float AnimAtTick(float v) {
  AnimClock& c = g_anim[g_anim_key];
  const double dt = g_time - c.time;
  if (c.frame == 0 || g_frame - c.frame > 30 || v > c.value + 1e-3f || !(v >= 0.f && v <= 100.f)) {
    c = {g_frame, g_time, v, 0.0, -1.0};  // a new or restarted animation: its first frame stays as it is
    return v;
  }
  if (v <= 0.f && c.ticks >= 0.0) {
    c.ticks += dt * 30.0;  // ended: the console's value reaches 0 on the first tick past the end
  } else if (v < c.value && dt > 0.0) {
    c.step = (c.value - v) / (dt * 30.0);
    c.ticks = (100.0 - v) / c.step;
  }
  c.frame = g_frame, c.time = g_time, c.value = v;
  if (c.step <= 0.0 || c.ticks < 0.0) return v;
  return std::max(v, float(std::max(0.0, 100.0 - std::floor(c.ticks + 1e-3) * c.step)));
}

REX_HOOK_RAW(sub_821E4410) {
  const uint32_t left = ctx.r5.u32;
  if (g_anim_right && ctx.r3.u32 == g_anim_right) {
    g_anim_right = 0;
    const float v = rex::memory::load_and_swap<float>(base + left);
    rex::memory::store_and_swap<float>(base + left, AnimAtTick(v));
    __imp__sub_821E4410(ctx, base);
    rex::memory::store_and_swap<float>(base + left, v);
    return;
  }
  const bool expiry = g_expiry_right && ctx.r3.u32 == g_expiry_right;
  const float lifetime = expiry ? rex::memory::load_and_swap<float>(base + left) : 0.f;
  if (expiry) g_expiry_right = 0;
  if (!(lifetime > 1e-6f && lifetime < 100.f)) {
    __imp__sub_821E4410(ctx, base);
    return;
  }
  rex::memory::store_and_swap<float>(base + left, float(std::ceil(lifetime * 30.0 - 0.002) / 30.0));
  __imp__sub_821E4410(ctx, base);
  rex::memory::store_and_swap<float>(base + left, lifetime);
}

float HorizontalSpeed(uint8_t* base, uint32_t ctl) {
  return float(std::hypot(rex::memory::load_and_swap<float>(base + ctl + kVelocity),
                          rex::memory::load_and_swap<float>(base + ctl + kVelocity + 8)));
}

// A mover's physics step (r3 = movement controller): moves its actor by the velocity, with collision. Velocity
// steps before position, so a push that decays to zero travels v x dt / 2 less than continuous motion: 1/60 s worth
// at 30 FPS, less above it (Stealth Elf's and Tree Rex's A attacks: +6 % at 165 FPS). A single push's difference is
// taken from the mover's horizontal moves along its own path, from the next frame on, unless the push repeats on that
// frame (a lunge's pushes are scaled per tick instead).
REX_EXTERN(__imp__sub_821ABDA8);
REX_HOOK_RAW(sub_821ABDA8) {
  if (!On()) return __imp__sub_821ABDA8(ctx, base);
  const uint32_t ctl = ctx.r3.u32, actor = U32(base, ctl + kMoverActor);
  Mover& m = g_movers[actor];
  float speed = HorizontalSpeed(base, ctl);
  const double n = Ticks(base);
  Push* now = nullptr;  // this frame's script push on the mover
  for (Push& p : g_pushes)
    if (p.actor == actor && !p.own && p.frame == g_frame) now = &p;
  const bool streak = now && now->first < now->frame;
  if (Collapse* c = streak ? FindCollapse(base, now->call) : nullptr; c && c->pending && c->first == now->first && c->frame < g_frame) {
    c->pending = false;
    if (++c->runs >= 2) Learn(base, now->call);
  }
  if (On() && n < 0.95 && streak) {
    const float push = now->length * kFoot;
    if (!Rebuilds(base, now->call, now->first) && now->factor == 0.0 && m.frame + 1 == g_frame && !m.streak &&
        m.speed > kJump && speed < 0.25f * m.speed) {
      // The skipped run stopped the mover: the site rebuilds the velocity on every run. This frame keeps the last one.
      Collapse* c = FindCollapse(base, now->call);
      if (!c && Readable(base, now->call, 32)) c = &g_collapses[g_collapse_next++ % 16], *c = {}, std::memcpy(c->site.op, base + now->call, 32);
      if (c) c->site.call = now->call, c->first = now->first, c->frame = g_frame, c->pending = true;
      rex::memory::store_and_swap<float>(base + ctl + kVelocity, m.x);
      rex::memory::store_and_swap<float>(base + ctl + kVelocity + 8, m.z);
      speed = m.speed;
    }
    if (Rebuilds(base, now->call, now->first) && m.frame + 1 == g_frame && m.speed > 0.5f * push &&
        speed - m.speed > 0.5f * push) {
      // The push added to the speed instead of setting it (a wall stop was taken for a skipped run): the site adds up.
      // This frame's extra push comes off again.
      Unlearn(now->call);
      now->due += n;  // the step the learned run left out of the tick count
      const float k = std::max(speed - push, 0.f) / speed;
      for (int i = 0; i < 3; i += 2)
        rex::memory::store_and_swap<float>(base + ctl + kVelocity + 4 * i,
                                           rex::memory::load_and_swap<float>(base + ctl + kVelocity + 4 * i) * k);
      speed = HorizontalSpeed(base, ctl);
    } else if (Rebuilds(base, now->call, now->first)) {
      // The console takes the ground friction off a rebuilt velocity once per 1/30 s, not once per frame. This frame's
      // loss is push - speed when the push is the speed itself; a site that pushes only a heading and sets the speed
      // after it loses the mover's ground deceleration.
      const float v = HorizontalSpeed(base, ctl);
      float loss = push - v;
      if (!(loss > 0.f && loss < 0.5f * push)) loss = push < 0.5f * v ? m.decel * float(n) / 30.f : 0.f;
      m.drag = loss > 0.f ? float(loss * (1.0 - n) / n) : 0.f;
    }
  }
  const bool set_streak = streak && Rebuilds(base, now->call, now->first);
  if (!now && m.frame + 1 == g_frame && speed > 0.3f && m.speed > speed) {
    const float decel = (m.speed - speed) / float(n / 30.0);
    if (decel > 5.f && decel < 200.f) m.decel = decel;
  }
  // The script keeps the speed it set and slows it at the same rate at any frame rate, so the console's lower speed
  // holds until the mover stops or speeds up again.
  if (!set_streak && (m.frame + 1 != g_frame || speed < 0.05f || speed > m.speed + 1e-3f || n >= 0.95)) m.drag = 0.f;
  const auto book = [&](uint32_t frame, double rise) {
    Debt* push = &g_debts[0];
    for (Debt& d : g_debts) {
      if (d.actor == actor) { push = &d; break; }
      if (d.frame < push->frame) push = &d;
    }
    const double distance = 0.5 * rise * (1.0 - n) / 30.0;
    *push = {actor, frame, distance, rise, g_time};
  };
  // A rebuilt velocity left to slow down on its own: as a single push, it travels v x (1/30 - frame step) / 2 farther.
  // Paid from the next frame: the script's own drop to this speed is no slow-down.
  if (n < 0.95 && m.frame + 1 == g_frame && m.streak && !set_streak && speed > kJump) book(g_frame, speed);
  const float rise = speed - m.speed;
  if (n < 0.95 && m.frame + 1 == g_frame && rise > kJump && rise > kJumpRate * n / 30.0 &&
      std::none_of(std::begin(g_pushes), std::end(g_pushes), [&](const Push& p) {
        return p.actor == actor && !p.own && p.first < p.frame && p.frame + 2 >= g_frame;  // a lunge: scaled per tick
      }))
    book(g_frame, rise);
  Debt* debt = nullptr;
  for (Debt& d : g_debts)
    if (d.distance > 0.0 && d.actor == actor && d.frame != g_frame) debt = &d;
  for (const Push& p : g_pushes)  // script pushes reach the physics step a frame later
    if (debt && p.actor == actor && !p.own && !Rebuilds(base, p.call, p.first) && p.first < p.frame && p.frame + 2 >= g_frame)
      debt->distance = 0.0, debt = nullptr;
  double pay = 0.0;  // this frame's share of the debt, in m
  bool steady = false;  // paid from this frame's move instead, a tenth at most, so the mover never stops
  if (debt) {
    const double drop = m.speed - speed;
    if (m.frame + 1 != g_frame || g_time - debt->booked > 1.0 || drop > 0.5 * m.speed) {
      debt->distance = 0.0, debt = nullptr;  // stopped, hit something or too old
    } else if (drop <= 1e-3 * debt->peak) {
      steady = true;
    } else {
      // Done by a tenth of the peak speed: slower, the mover covers less than the share.
      pay = debt->distance * std::min(1.0, drop / std::max(m.speed - 0.1 * debt->peak, 1e-6));
    }
  }
  const double drag = m.drag > 0.f ? m.drag * n / 30.0 : 0.0;  // this frame's share, in m
  float from[3] = {};
  if (debt || drag > 0.0)
    for (int i = 0; i < 3; ++i) from[i] = rex::memory::load_and_swap<float>(base + actor + kActorPos + 4 * i);
  __imp__sub_821ABDA8(ctx, base);
  m.frame = g_frame;
  m.speed = HorizontalSpeed(base, ctl);
  m.x = rex::memory::load_and_swap<float>(base + ctl + kVelocity);
  m.z = rex::memory::load_and_swap<float>(base + ctl + kVelocity + 8);
  m.streak = set_streak;
  if (pay <= 0.0 && !steady && drag <= 0.0) return;
  const double x = rex::memory::load_and_swap<float>(base + actor + kActorPos) - from[0];
  const double z = rex::memory::load_and_swap<float>(base + actor + kActorPos + 8) - from[2];
  const double moved = std::hypot(x, z);
  if (moved <= 0.0) return;
  if (steady) pay = std::min(debt->distance, 0.1 * moved);
  const double owed = std::min(pay + drag, moved);
  const double back = owed / moved;
  if (debt) debt->distance = std::max(debt->distance - std::max(owed - drag, 0.0), 0.0);
  rex::memory::store_and_swap<float>(base + actor + kActorPos, float(from[0] + x * (1.0 - back)));
  rex::memory::store_and_swap<float>(base + actor + kActorPos + 8, float(from[2] + z * (1.0 - back)));
}

// Ground movement (r3 = movement params, r4 = state, f1 = frame step): speed - step x decel, snapped to rest
// below a threshold, then + step x accel. On the console the snap cancels the deceleration for a whole 1/30 s
// tick, so a mover starting from rest gains the full accel x 1/30 in its first tick. Above 30 FPS the snap
// cancels it for one short frame only, so Sunburn's dash (accel and decel near 300 and 230 m/s^2) fell a third short.
REX_EXTERN(__imp__sub_821A5A80);
// By controller: time left without deceleration (s), the speed a start from rest has reached, and the last frame.
struct FreeDecel { double free, reach; uint32_t frame; };
std::unordered_map<uint32_t, FreeDecel> g_free_decel;
// By controller: the script velocity's last frame and horizontal speed, its drop per tick since the stick release,
// and the speed where it last stopped rising, at the stick release (0: none).
struct Skid { uint32_t frame; float h; double drop, top; };
std::unordered_map<uint32_t, Skid> g_skid;
// The console moves on each tick from the release while top - k x drop > 0; frames move to the nearest tick.
void SkidOnTicks(uint8_t* base, uint32_t ctl, uint32_t state, const float vin[3], double n) {
  const float h = std::hypot(vin[0], vin[2]);
  Skid& s = g_skid[ctl];
  const bool next = s.frame + 1 == g_frame, pulled = vin[1] < -0.8f * kAirPull * kFoot;
  if (!next || h <= 0.f) {
    s.top = 0.0;
  } else if (h >= s.h - 1e-4f) {  // held or rising (stick or push): the skid starts from here
    s.top = h;
  } else if (!pulled) {
    if (s.h > h) s.drop = (s.h - h) / n;
  } else if (s.top > 0.0) {
    const double drop = s.drop > 0.1 && s.drop < 3.0 ? s.drop : 80.0 * kFoot / 30.0;
    const double left = s.top - (std::ceil(s.top / drop) - 1.0) * drop;  // the last tick's speed
    if (h < left - 0.5 * drop * n) {
      for (int i = 0; i < 3; i += 2) {
        rex::memory::store_and_swap<float>(base + ctl + kVelocity + 4 * i, 0.f);
        rex::memory::store_and_swap<float>(base + state + 0x14 + 4 * i, 0.f);
      }
      rex::memory::store_and_swap<float>(base + state + 0xC, 0.f);
    }
  }
  s.frame = g_frame, s.h = h;
}
// By controller: the last frame, the speed after it, the last raise's time and speed, and the speed held since (0: none).
struct Raise { uint32_t frame; float out, top; double at, held; };
std::unordered_map<uint32_t, Raise> g_raise;
// Only a raise back to the same speed is held: Spyro's lunge gains speed on each tick and stays as it is.
void HoldRaised(uint8_t* base, uint32_t ctl, uint32_t actor, uint32_t state, float v0, double decel, double n, double rest) {
  Raise& r = g_raise[ctl];
  const float v1 = HorizontalSpeed(base, ctl), tol = 1e-3f * std::max(1.f, v0);
  const bool next = r.frame + 1 == g_frame, raised = next && v0 > r.out + tol;
  const bool slowed = v1 > tol && std::abs(v1 - (v0 - decel)) <= tol;  // v1 > tol: air jitter (0.001 m/s) would make k = held / 0
  // Learned rebuilding sites get their loss from the physics step hook instead.
  const bool learned = std::any_of(std::begin(g_pushes), std::end(g_pushes), [&](const Push& p) {
    return p.actor == actor && p.frame == g_frame && !p.own && Rebuilds(base, p.call, p.first);
  });
  double target = 0.0;
  if (slowed && !learned && raised && std::abs(v0 - r.top) <= tol && g_time - r.at <= (1.0 + n) / 30.0 + 1e-4)
    target = v0 - decel / n;
  else if (slowed && !learned && next && std::abs(v0 - r.out) <= tol && r.held > 0.0 && g_time - r.at < 1.0 / 30.0 - 1e-6) target = r.held;
  if (raised || !next) r.at = raised ? g_time : -1.0, r.top = raised ? v0 : 0.f;
  r.held = target > rest ? target : 0.0;
  if (r.held > 0.0) {
    const float k = float(r.held / v1);
    for (int i = 0; i < 3; i += 2) {
      const float c = rex::memory::load_and_swap<float>(base + ctl + kVelocity + 4 * i) * k;
      rex::memory::store_and_swap<float>(base + ctl + kVelocity + 4 * i, c);
      rex::memory::store_and_swap<float>(base + state + 0x14 + 4 * i, c);
    }
    rex::memory::store_and_swap<float>(base + state + 0xC, float(r.held));
  }
  r.frame = g_frame, r.out = HorizontalSpeed(base, ctl);
}
REX_HOOK_RAW(sub_821A5A80) {
  const uint32_t params = ctx.r3.u32, state = ctx.r4.u32;
  const uint32_t ctl = U32(base, U32(base, params + 8) + kController);
  const double dt = ctx.f1.f64, n = Ticks(base);
  const float v0 = HorizontalSpeed(base, ctl);
  float vin[3];
  for (int i = 0; i < 3; ++i) vin[i] = rex::memory::load_and_swap<float>(base + ctl + kVelocity + 4 * i);
  __imp__sub_821A5A80(ctx, base);
  if (!On() || n >= 0.95 || dt <= 0.0) return g_free_decel.erase(ctl), g_skid.erase(ctl), g_raise.erase(ctl), void();
  SkidOnTicks(base, ctl, state, vin, n);
  const bool alt = (U32(base, ctl + 0x68) >> 9) & 1;  // the set of accel/decel the game picks (as in the function)
  const double unit = rex::memory::load_and_swap<float>(base + 0x820D0104);
  const double decel = dt * unit * rex::memory::load_and_swap<float>(base + params + (alt ? 0x24 : 0x14));
  const double accel = dt * unit * rex::memory::load_and_swap<float>(base + params + (alt ? 0x20 : 0x10));
  const double rest = rex::memory::load_and_swap<float>(base + 0x820CFF74);
  HoldRaised(base, ctl, U32(base, params + 8), state, v0, decel, n, rest);
  const float v1 = HorizontalSpeed(base, ctl);
  if (v0 - decel <= rest) {
    g_free_decel[ctl] = {1.0 / 30.0 - dt, v1, g_frame};
    return;
  }
  const auto it = g_free_decel.find(ctl);
  if (it == g_free_decel.end()) return;
  FreeDecel& f = it->second;
  // A push from rest inside the window is faster than the accel alone could have made it.
  if (f.free <= 0.0 || v0 > f.reach + rest + 1e-3 * std::max(1.0f, v0)) return g_free_decel.erase(it), void();
  const double give = decel * std::min(dt, f.free) / dt;
  f.free -= dt;
  f.reach = v1;
  f.frame = g_frame;
  if (accel <= 0.0 || std::abs(v1 - (v0 - decel + accel)) > 1e-3 * std::max(1.0f, v1)) return;  // capped or turned
  f.reach = v1 + give;
  const float k = float((v1 + give) / v1);
  for (int i = 0; i < 3; i += 2) {
    const float c = rex::memory::load_and_swap<float>(base + ctl + kVelocity + 4 * i) * k;
    rex::memory::store_and_swap<float>(base + ctl + kVelocity + 4 * i, c);
    rex::memory::store_and_swap<float>(base + state + 0x14 + 4 * i, c);
  }
  rex::memory::store_and_swap<float>(base + state + 0xC, float(v1 + give));
}

// System::Frame Rate Scale getter.
REX_EXTERN(__imp__sub_821AF4C8);
REX_HOOK_RAW(sub_821AF4C8) {
  const uint32_t out = ctx.r4.u32;
  __imp__sub_821AF4C8(ctx, base);
  // The running op is the script's PC - 1; the current-op global holds the outer macro call.
  if (g_camera && On() && RunningOp(base) == kRateOp && U32(base, kScriptInfo) == g_camera) {
    const double n = Ticks(base);
    if (n > 0.0) {
      const float scale = rex::memory::load_and_swap<float>(base + out);
      rex::memory::store_and_swap<float>(base + out, float(scale / n));
    }
  }
}

// Game clock step, once per frame.
REX_EXTERN(__imp__sub_822F18D8);
REX_HOOK_RAW(sub_822F18D8) {
  ++g_frame;
  __imp__sub_822F18D8(ctx, base);
  g_time += Ticks(base) / 30.0;
  if (g_frame % 300 == 0) {  // forget movers that left
    std::erase_if(g_movers, [](const auto& e) { return g_frame - e.second.frame > 300; });
    std::erase_if(g_free_decel, [](const auto& e) { return g_frame - e.second.frame > 300; });
    std::erase_if(g_air, [](const auto& e) { return g_frame - e.second.frame > 300; });
    std::erase_if(g_skid, [](const auto& e) { return g_frame - e.second.frame > 300; });
    std::erase_if(g_anim, [](const auto& e) { return g_frame - e.second.frame > 300; });
    std::erase_if(g_raise, [](const auto& e) { return g_frame - e.second.frame > 300; });
    if (g_stick.size() > 256) g_stick.clear();
  }
}
