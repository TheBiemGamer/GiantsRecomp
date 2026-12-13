// Keeps the game at normal speed above 120 FPS.
//
// The game's update step (sub_8223C6C0, called from the actor tick sub_821E93F8 and the physics)
// takes the time since the last frame and clamps it between half and three times a nominal frame
// time (engine +96, one 60 Hz frame): at least 1/120 s, at most 1/20 s. A frame shorter than 1/120 s
// is counted as 1/120 s, so at 130 FPS game time runs 8 % fast and every frame above that adds more.
// The midasm hook at 0x8223C704 (config/default.toml) runs at the compare against the lower limit
// (fcmpu cr6,f0,f13: f0 = the raw step, f13 = the limit) and lowers the limit to 1 ms.

#include <algorithm>

#include <rex/cvar.h>
#include <rex/ppc/context.h>

REXCVAR_DEFINE_BOOL(game_step_floor_fix, true, "Game",
                    "Let the game's per-frame time step go below 1/120 s, so it keeps its normal "
                    "speed above 120 FPS. Off keeps the console behaviour.");

void GameStepFloorHook(PPCRegister& f13) {
  if (!REXCVAR_GET(game_step_floor_fix)) return;
  f13.f64 = std::min(f13.f64, 0.001);
}
