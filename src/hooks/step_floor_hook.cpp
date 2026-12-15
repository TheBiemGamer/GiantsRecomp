// Keeps the game at normal speed above 120 FPS.
//
// The game's update step (sub_8223C6C0, called from the actor tick sub_821E93F8 and the physics)
// takes the time since the last frame and clamps it between half and three times a nominal frame
// time (engine +96, one 60 Hz frame): at least 1/120 s, at most 1/20 s. A frame shorter than 1/120 s
// is counted as 1/120 s, so at 130 FPS game time runs 8 % fast and every frame above that adds more.
// The midasm hook at 0x8223C704 (config/default.toml) runs at the compare against the lower limit
// (fcmpu cr6,f0,f13: f0 = the raw step, already stored to *r31; f13 = the limit) and lowers the
// limit to 1 ms.

#include <algorithm>

#include <rex/cvar.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

REXCVAR_DEFINE_BOOL(game_step_floor_fix, true, "Game",
                    "Let the game's per-frame time step go below 1/120 s, so it keeps its normal "
                    "speed above 120 FPS. Off keeps the console behaviour.");

REXCVAR_DEFINE_DOUBLE(game_step_scale, 1.0, "Debug",
                      "Multiplies the game's per-frame time step before its limits apply. 0.5 at "
                      "120 FPS gives the steps of 240 FPS in half-speed slow motion (developer tool "
                      "for testing frame rates the machine cannot reach).");

bool LogicInterpStep(double& step);

void GameStepFloorHook(PPCRegister& f0, PPCRegister& f13, PPCRegister& r31) {
  double step = f0.f64;
  const bool interp = LogicInterpStep(step);  // logic_30hz_interp: this frame's logic step, 0 between steps
  const double scale = REXCVAR_GET(game_step_scale);
  if (interp || scale != 1.0) {
    f0.f64 = double(float(step * scale));
    uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
    rex::memory::store_and_swap<float>(base + r31.u32, float(f0.f64));
  }
  if (interp && step == 0) { f13.f64 = 0; return; }  // let the zero step through the lower limit
  if (!REXCVAR_GET(game_step_floor_fix)) return;
  f13.f64 = std::min(f13.f64, 0.001);
}
