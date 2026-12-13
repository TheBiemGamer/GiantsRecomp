// Skylander picker in the pause menu ("Choose a Skylander" at the portal prompt, "Swap Skylander"
// in play): a page in the game's own look that lists the figure files and puts the chosen one on
// the software portal.

#pragma once

#include <cstdint>

#include "game_ui/script_menu.h"

namespace giantsrecomp::game_ui {

// Called by the OpUseMacro hook after the op ran: `macro` is the macro it entered, `accept` is true
// for an item's accept actions.
void PortalPickerOnMacro(PPCContext& ctx, uint8_t* base, uint32_t root, uint32_t macro, bool accept);

}  // namespace giantsrecomp::game_ui
