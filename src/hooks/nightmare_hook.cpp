// Copyright (c) 2026 GiantsRecomp contributors (tsapZ/GiantsRecomp, MIT); adapted for this tree.
//
// Nightmare from the start. The front end's new-game script (Title.bld) reads system flag 3 (Story
// Mode finished) and passes it as "allow nightmare" to "Difficulty UI - Show Difficulty Menu",
// followed by "force default option" = 1. The game itself calls the same menu with 0, so the menu
// is left alone and only this call's parameter changes. sub_821C8930 binds a macro parameter; at
// 0x821C8990 r3 is the value about to be evaluated and r31 the parameter. When r31 is that call's
// "allow nightmare", r3 becomes the next parameter's literal 1. The save is not written.
// Layout (IGZ v6): parameter name +0x1C, value +0x30, next parameter +0x90; ValueRHSVariant
// stack +8; stack literal +0x20; macro parameter's macro +0x38; macro name +8.

#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

#include "script_objects.h"

REXCVAR_DEFINE_BOOL(nightmare_from_start, false, "Game",
                    "Offer Nightmare difficulty for a new game without finishing Story Mode first. "
                    "Your save is not changed.");

namespace {

using namespace giantsrecomp::script;

// A ValueRHSVariant's value stack: its item count and its last item (0 when it has none).
bool VariantStack(uint8_t* base, uint32_t variant, uint32_t& count, uint32_t& last, uint32_t& stack) {
  uint32_t items = 0;
  last = 0;
  if (!ReadU32(base, variant + 8, stack) || !ReadU32(base, stack + 8, count) || count > 16) return false;
  return count == 0 || (ReadU32(base, stack + 0x14, items) && ReadU32(base, items + 4 * (count - 1), last));
}

// The value to bind "allow nightmare" to (the next parameter's literal 1), or 0.
uint32_t NightmareValue(uint8_t* base, uint32_t param, uint32_t value) {
  // The game has just used this parameter's name, so it is read without a check: this runs for every
  // macro parameter while the setting is on.
  static constexpr char kName[] = "allow nightmare";
  const uint32_t name = rex::memory::load_and_swap<uint32_t>(base + param + 0x1C) & ~1u;
  if (!name || std::strncmp(reinterpret_cast<const char*>(base + name), kName, sizeof(kName)) != 0) return 0;
  uint32_t count = 0, item = 0, stack = 0, macro = 0;
  if (!VariantStack(base, value, count, item, stack) || count != 1 || !NameIs(base, item + 0x1C, "value") ||
      !ReadU32(base, item + 0x38, macro) || !NameIs(base, macro + 8, "Save - Get/Set System Flag")) {
    return 0;
  }
  const uint32_t next = param + 0x90;
  uint32_t one = 0, literal = 0;
  if (!NameIs(base, next + 0x1C, "force default option") || !ReadU32(base, next + 0x30, one) ||
      !VariantStack(base, one, count, item, stack) || count != 0 || !ReadU32(base, stack + 0x20, literal) ||
      literal != 1) {
    return 0;
  }
  return one;
}

}  // namespace

void LoadScreenParamHook(uint32_t value, uint32_t param);

void NightmareParamHook(PPCRegister& r3, PPCRegister& r31) {
  LoadScreenParamHook(r3.u32, r31.u32);
  if (!REXCVAR_GET(nightmare_from_start)) return;
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  const uint32_t one = NightmareValue(base, r31.u32, r3.u32);
  if (!one) return;
  REXLOG_INFO("Nightmare difficulty offered for a new game (nightmare_from_start)");
  r3.u64 = one;
}
