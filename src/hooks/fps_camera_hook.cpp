// Prototype, off by default: scales the gameplay camera's follow steps to the frame rate. It does
// not yet match 30 FPS: the eye anchor also settles through a path not found yet (out/reports/FPS5.md).
//
// The follow lives in one script macro, global.bld CameraControl.ai "Camera - Update Player Cam
// Target", run once per frame (ops by their index in that script):
//   65  G3 = speed / 4.285 x Frame Rate Scale (60 x step: 2.0 at 30 FPS, 0.5 at 120)
//   71  the velocity target steps G3 x 0.1 toward the look-ahead point (OpDisplace)
//   72  ... and trails it by at most G3
//   75  the camera target moves 0.1 of the way to the velocity target (OpDisplace)
// The step at 71 is right at any rate, but the trail limit at 72 shrinks with the frame rate (3.3 m
// at 30 FPS, 0.8 m at 120) and the 0.1 at 75 is per frame. So op 65 reads Frame Rate Scale at its
// 30 FPS value, op 71's length is scaled back by the frame step x 30, and op 75 gets the 0.1 per
// 1/30 s as a per-step fraction. The same op classes place the eye at fixed offsets elsewhere, so
// only these op instances are changed.

#include <cmath>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

#include "script_objects.h"

REXCVAR_DEFINE_BOOL(fps_fix_camera, false, "Debug",
                    "Prototype: scale the gameplay camera's follow steps to the frame rate. Does "
                    "not yet match 30 FPS (developer test).");

namespace {
using namespace giantsrecomp::script;

constexpr uint32_t kScriptInfo = 0x82671B1C;  // the running script (tfbScriptInfo)
constexpr uint32_t kPc = 0x82671E24;          // index of the next op, so the running op is PC - 1
constexpr uint32_t kFrameStep = 0x826F8B94;   // this frame's clamped step, before time scale
constexpr uint32_t kLengthField = 0x24;       // OpDisplace length operand
constexpr int kMacro = 47;
constexpr int kRateOp = 65, kStepOp = 71, kLerpOp = 75;
constexpr double kLerp = 0.1;

uint32_t g_script = 0;  // CameraControl.ai once found
uint32_t g_step_op = 0, g_lerp_op = 0;
uint32_t g_rejected[64] = {};
int g_rejected_count = 0;

uint32_t g_scaling_op = 0;  // the OpDisplace whose length the next evaluation scales
uint32_t g_length = 0;
double g_factor = 1.0;

double Ticks(uint8_t* base) { return rex::memory::load_and_swap<float>(base + kFrameStep) * 30.0; }

uint32_t Op(uint8_t* base, uint32_t script, int index) {
  uint32_t list = 0, count = 0, items = 0, op = 0;
  if (!ReadU32(base, script + 0x14, list) || !ReadU32(base, list + 8, count) || uint32_t(index) >= count ||
      !ReadU32(base, list + 0x14, items) || !ReadU32(base, items + 4 * uint32_t(index), op)) {
    return 0;
  }
  return op;
}

// Runs for an OpDisplace at index 71 or 75 of a script not yet looked at.
void Identify(uint8_t* base, uint32_t script) {
  for (int i = 0; i < g_rejected_count; ++i)
    if (g_rejected[i] == script) return;
  if (g_rejected_count < 64) g_rejected[g_rejected_count++] = script;
  uint32_t name = 0;
  const uint8_t* text = ReadU32(base, script + 8, name) ? Readable(base, name & ~1u, 96) : nullptr;
  if (!text || !std::strstr(reinterpret_cast<const char*>(text), "CameraControl.ai")) return;
  const uint32_t macro = Op(base, script, kMacro);
  if (!macro || !NameIs(base, macro + 8, "Camera - Update Player Cam Target")) return;
  const uint32_t step = Op(base, script, kStepOp), lerp = Op(base, script, kLerpOp);
  uint32_t a = 0, b = 0;
  if (!ReadU32(base, step, a) || !ReadU32(base, lerp, b) || a != b) return;  // both OpDisplace
  g_step_op = step;
  g_lerp_op = lerp;
  g_script = script;
}
}  // namespace

REX_EXTERN(__imp__sub_821CD6B8);
REX_HOOK_RAW(sub_821CD6B8) {
  const uint32_t op = ctx.r3.u32;
  if (REXCVAR_GET(fps_fix_camera)) {
    if (!g_script) {
      const uint32_t pc = rex::memory::load_and_swap<uint32_t>(base + kPc) - 1;
      if (pc == uint32_t(kStepOp) || pc == uint32_t(kLerpOp))
        Identify(base, rex::memory::load_and_swap<uint32_t>(base + kScriptInfo));
    }
    if (g_script && (op == g_step_op || op == g_lerp_op)) {
      const double ticks = Ticks(base);
      g_factor = op == g_lerp_op ? (1.0 - std::pow(1.0 - kLerp, ticks)) / kLerp : ticks;
      g_scaling_op = op;
      g_length = rex::memory::load_and_swap<uint32_t>(base + op + kLengthField);
    }
  }
  __imp__sub_821CD6B8(ctx, base);
  g_scaling_op = 0;
}

// The value evaluator: OpDisplace evaluates its length first, through this.
REX_EXTERN(__imp__sub_821E4358);
REX_HOOK_RAW(sub_821E4358) {
  if (!g_scaling_op || ctx.r3.u32 != g_length) {
    __imp__sub_821E4358(ctx, base);
    return;
  }
  const uint32_t out = ctx.r4.u32;
  g_scaling_op = 0;
  __imp__sub_821E4358(ctx, base);
  if (ctx.r3.u32) {
    const float length = rex::memory::load_and_swap<float>(base + out);
    rex::memory::store_and_swap<float>(base + out, float(length * g_factor));
  }
}

// System::Frame Rate Scale getter.
REX_EXTERN(__imp__sub_821AF4C8);
REX_HOOK_RAW(sub_821AF4C8) {
  const uint32_t out = ctx.r4.u32;
  __imp__sub_821AF4C8(ctx, base);
  // The running op is a script's PC - 1; the current-op global holds the outer macro call.
  if (g_script && REXCVAR_GET(fps_fix_camera) &&
      rex::memory::load_and_swap<uint32_t>(base + kPc) - 1 == uint32_t(kRateOp) &&
      rex::memory::load_and_swap<uint32_t>(base + kScriptInfo) == g_script) {
    const double ticks = Ticks(base);
    if (ticks > 0.0) {
      const float scale = rex::memory::load_and_swap<float>(base + out);
      rex::memory::store_and_swap<float>(base + out, float(scale / ticks));
    }
  }
}

