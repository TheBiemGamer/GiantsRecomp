// Runs the game scripts at the console's 30 Hz while the engine runs at the real frame rate.
//
// The actor tick (sub_821E93F8) calls the actor script tick (sub_821C7558) once per actor per frame.
// That function runs the actor's whole op list, sets Frame Rate Scale (0x82671D30) from its step and
// advances the actor's script timer (+0xB4). Scripts that add or lerp once per pass without Frame
// Rate Scale (the gameplay camera, the attack speed ramp) then act faster at high frame rates.
// With script_tick_30hz on, a fixed 1/30 s accumulator decides per frame how many passes run (0, 1
// or 2), and each pass gets a 1/30 s step, so timers and Frame Rate Scale stay right. Frames of
// 1/30 s or longer keep one pass with the real step. Physics, movement, animation and rendering are
// not affected.

#include <algorithm>
#include <cmath>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>

REXCVAR_DEFINE_BOOL(script_tick_30hz, false, "Debug",
                    "Run game scripts at a fixed 30 updates per second, as on the console, at any "
                    "frame rate (developer test).");

namespace {
constexpr double kTick = 1.0 / 30.0;
constexpr uint32_t kFrameStep = 0x826F8B94;        // this frame's clamped step, before time scale
constexpr uint32_t kActorLoopReturn = 0x821E9734;  // the per-frame call in sub_821E93F8
constexpr uint32_t kPadButtons = 32;               // XINPUT_GAMEPAD wButtons in the controller

double g_acc = -1.0;  // below 0: off
double g_raw = 0.0;   // the last computed frame step
double g_consumed = 0.0;
int g_passes = -1;  // -1: one pass with the game's own step
bool g_decided = false;

struct PadLatch {
  uint32_t controller;
  uint16_t shown;
  uint16_t seen;  // every button down on any frame since the last pass
};
PadLatch g_pads[4] = {};

bool Long(double step) { return step >= kTick - 1e-5; }

// Runs at the pad poll, before this frame's step is known, so it counts the previous frame's step.
void Decide() {
  g_decided = true;
  if (!REXCVAR_GET(script_tick_30hz)) {
    g_acc = -1.0;
    g_passes = -1;
    return;
  }
  // The first frame after turning it on runs a pass; a long frame's time went to its own pass.
  g_acc = g_acc < 0.0 ? kTick : std::min(2 * kTick, g_acc + (Long(g_raw) ? 0.0 : g_raw));
  g_passes = std::min(2, int(std::floor(g_acc / kTick + 1e-6)));
  g_consumed = g_passes * kTick;
  g_acc -= g_consumed;
}
}  // namespace

// The pad poll (sub_822EEA38) calls this once per controller per frame with the raw XInput state at
// +0x1C. Button changes are shown only on frames with a script pass, and a press seen on any frame
// since the last pass counts, so taps between passes are not lost. Sticks and triggers stay live.
REX_EXTERN(__imp__PadStateToFloats);
REX_HOOK_RAW(PadStateToFloats) {
  if (!g_decided) Decide();
  if (g_passes >= 0) {
    const uint32_t ctl = ctx.r3.u32;
    PadLatch* l = &g_pads[0];
    for (PadLatch& p : g_pads)
      if (p.controller == ctl || p.controller == 0) { l = &p; break; }
    l->controller = ctl;
    const uint16_t now = rex::memory::load_and_swap<uint16_t>(base + ctl + kPadButtons);
    l->seen |= now;
    if (g_passes > 0) {
      l->shown = l->seen;
      l->seen = 0;
    }
    rex::memory::store_and_swap<uint16_t>(base + ctl + kPadButtons, l->shown);
  }
  __imp__PadStateToFloats(ctx, base);
}

// Called once per frame by the actor tick, after the step is computed and before any actor runs.
REX_EXTERN(__imp__ScriptFrameTimers);
REX_HOOK_RAW(ScriptFrameTimers) {
  if (!g_decided) Decide();
  g_decided = false;
  g_raw = rex::memory::load_and_swap<float>(base + kFrameStep);
  if (g_passes >= 0 && Long(g_raw)) {
    g_acc += g_consumed;  // a long frame runs one pass with its real step instead
    g_passes = -1;
  }
  __imp__ScriptFrameTimers(ctx, base);
}

REX_EXTERN(__imp__ActorScriptTick);
REX_HOOK_RAW(ActorScriptTick) {
  if (g_passes < 0 || uint32_t(ctx.lr) != kActorLoopReturn) {
    __imp__ActorScriptTick(ctx, base);
    return;
  }
  // f1 = step x game time scale; keep the time scale (0 while paused) and swap the step for 1/30.
  const double step = g_raw > 0.0 ? ctx.f1.f64 / g_raw * kTick : ctx.f1.f64;
  const uint64_t actor = ctx.r3.u64;
  for (int i = 0; i < g_passes; ++i) {
    ctx.r3.u64 = actor;
    ctx.f1.f64 = step;
    ctx.lr = kActorLoopReturn;
    __imp__ActorScriptTick(ctx, base);
  }
  ctx.r3.u64 = 1;
}
