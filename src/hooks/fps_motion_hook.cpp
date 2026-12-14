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
//   016_Spyro.bld Action 2 (the X attack), op 1849: calls movementUpdate.ai "Movement - Displace
//     Velocity", whose ops 691/704 add "Action 2 displace speed" (5 or 10 ft/s) to the velocity per
//     run: length x n. Other callers of that macro push once, so only this call is scaled. Other
//     characters' attacks are not checked yet.
// The same op classes also place things at fixed offsets elsewhere, so only these instances change.

#include <cmath>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

#include "script_objects.h"

REXCVAR_DEFINE_BOOL(frame_rate_motion_fix, true, "Game",
                    "Keeps the camera follow and attack lunges at the console's speed at any frame rate.");

namespace {
using namespace giantsrecomp::script;

constexpr uint32_t kScriptInfo = 0x82671B1C;  // the running script (tfbScriptInfo)
constexpr uint32_t kPc = 0x82671E24;          // index of the next op, so the running op is PC - 1
constexpr uint32_t kFrameStep = 0x826F8B94;   // this frame's clamped step, before time scale
constexpr uint32_t kLengthField = 0x24;       // OpDisplace length operand
constexpr uint32_t kTargetField = 0x1C;       // OpSetValue target
constexpr uint32_t kActorPos = 0x3C;
constexpr uint32_t kMacroCall = 0x826AE584;  // the macro-call op whose body is running

constexpr int kRateOp = 65, kStepOp = 71, kLerpOp = 75, kDistOp = 289, kAccelOp = 337, kMoveOp = 353;
constexpr int kPushOps[] = {691, 704};               // movementUpdate.ai, inside "Movement - Displace Velocity"
constexpr int kSpeedOps[] = {1843, 1845};  // Spyro: set the push speed, then call it at 1849
constexpr double kLerp = 0.1;

uint32_t g_camera = 0, g_movement = 0;  // the two scripts, once found
uint32_t g_push_call = 0;               // Spyro's op 1849, as last seen
bool g_push_armed = false;              // Spyro just set its push speed: the next push is its call
uint32_t g_rejected[64] = {};
int g_rejected_count = 0;

uint32_t g_scaling_length = 0;  // the OpDisplace length operand the next evaluation scales
double g_factor = 1.0;
double g_move_ticks = 0.0;  // nonzero inside op 353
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
}  // namespace

// OpDisplace execute (r3 = op).
REX_EXTERN(__imp__sub_821CD6B8);
REX_HOOK_RAW(sub_821CD6B8) {
  if (On()) {
    const int pc = RunningOp(base);
    const bool camera_op = pc == kStepOp || pc == kLerpOp;
    bool force_op = false;
    if (pc == kPushOps[0] || pc == kPushOps[1]) {
      const uint32_t call = U32(base, kMacroCall);
      if (g_push_armed) g_push_call = call, g_push_armed = false;
      force_op = call == g_push_call;
    }
    if (camera_op || force_op) {
      const uint32_t script = U32(base, kScriptInfo);
      if ((!g_camera && camera_op) || (!g_movement && force_op)) Identify(base, script);
      if ((camera_op && script == g_camera) || (force_op && script == g_movement)) {
        const double n = Ticks(base);
        g_factor = pc == kLerpOp ? (1.0 - std::pow(1.0 - kLerp, n)) / kLerp : n;
        g_scaling_length = U32(base, ctx.r3.u32 + kLengthField);
      }
    }
  }
  __imp__sub_821CD6B8(ctx, base);
  g_scaling_length = 0;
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
    rex::memory::store_and_swap<float>(base + out, float(length * g_factor));
  }
}

// OpSetValue execute (r3 = op).
REX_EXTERN(__imp__sub_821E1168);
REX_HOOK_RAW(sub_821E1168) {
  // Learnt again on every push: the call op moves when the character's script loads again. The op
  // list's entry 1849 is not the op that runs, so the call is taken from the first push after 1843/1845.
  if (On()) {
    const int pc = RunningOp(base);
    if (pc == kSpeedOps[0] || pc == kSpeedOps[1]) {
      const uint32_t var = LastItem(base, ctx.r3.u32 + kTargetField);
      if (var && NameIs(base, var + 0x1C, "Action 2 displace speed")) g_push_armed = true;
    }
  }
  const int pc = g_camera && On() && U32(base, kScriptInfo) == g_camera ? RunningOp(base) : -1;
  if (pc == kMoveOp) {
    const uint32_t value = StackItem(base, Op(base, g_camera, kDistOp) + kTargetField, 0) + 0x20;
    g_move_distance = value > 0x20 && Readable(base, value, 4) ? rex::memory::load_and_swap<float>(base + value) : 0.0;
    g_move_ticks = Ticks(base);
  }
  __imp__sub_821E1168(ctx, base);
  g_move_ticks = 0.0;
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
