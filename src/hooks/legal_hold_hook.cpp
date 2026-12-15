// Ends the copyright screen at startup as soon as the title is loaded, instead of after a fixed 6 s.
//
// The screen is the actor legalMaster (item/legal.bld, legalMaster.ai): it fades the text in over
// 0.5 s, keeps it for TIME_LEGAL_VISIBLE (5 s), fades it out over 0.5 s, then sets
// `[System Monitor Controls, bootstrapFinished]` (bootstrap.bld) to 1. Title_Mein's "title anim"
// waits for that flag; it reaches the check only once the title level runs. Nothing in legalMaster
// waits for loading, so the title showed ~5.8 s after the reads ended.
//
// With fast_boot, once Title_Mein has checked the flag, the hook makes legalMaster's "timer" check
// false while the text is in its visible state, so the script runs its own fade-out at once. The
// text stays up at least until the title is loaded. Measured: the flag is written by legalMaster's op
// at legal.bld 0x266c (OpSetValue exec sub_821E1168), at guest frame ~354 of the front-end boot.

#include <cstdint>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

#include "script_objects.h"

REXCVAR_DEFINE_BOOL(fast_boot, true, "Game",
                    "Faster startup: the copyright screen closes as soon as the title screen is "
                    "loaded, instead of staying for 6 seconds.");

namespace {

using namespace giantsrecomp::script;

constexpr uint32_t kScriptPc = 0x82671E24;
// Compare codes as the scripts have them: Title_Mein's flag check is op0, legalMaster's timer check op4.
constexpr uint32_t kTitleFlagCompare = 0;
constexpr uint32_t kTimerCompare = 4;
// legal.bld is loaded as one image. The timer check (0x2214) is shared by the fade-in, visible and
// fade-out states; the "state == 3" check (0x2394) is the visible state's parent, and the op after
// the timer check (0x2258) sets TIME_LEGAL_VISIBLE.
constexpr uint32_t kVisibleStateCheck = 0x2394 - 0x2214;
constexpr uint32_t kSetVisibleTime = 0x2258 - 0x2214;

bool title_waiting = false;
uint32_t last_op = 0;

uint16_t Children(uint8_t* base, uint32_t op) { return rex::memory::load_and_swap<uint16_t>(base + op + 0x1A); }
uint32_t Compare(uint8_t* base, uint32_t op) { return rex::memory::load_and_swap<uint32_t>(base + op + 0x20); }
bool LastNameIs(uint8_t* base, uint32_t op, const char* name) {
  return NameIs(base, LastItem(base, op + 0x1C) + 0x1C, name);
}

bool IsLegalTimerCheck(uint8_t* base, uint32_t op) {
  return Children(base, op) == 1 && Compare(base, op) == kTimerCompare && LastNameIs(base, op, "timer") &&
         Readable(base, op + kSetVisibleTime, 0x20) && LastNameIs(base, op + kSetVisibleTime, "TIME_LEGAL_VISIBLE");
}

}  // namespace

bool LegalHoldCheckHook(PPCRegister& r3) {
  if (!REXCVAR_GET(fast_boot)) return false;
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  const uint32_t op = r3.u32;
  const uint32_t previous = last_op;
  last_op = op;
  if (!title_waiting) {
    if (Compare(base, op) == kTitleFlagCompare && LastNameIs(base, op, "bootstrapFinished")) {
      title_waiting = true;
      REXLOG_INFO("Title loaded: ending the copyright screen (fast_boot)");
    }
    return false;
  }
  // The timer check runs right after the state check that holds it passed.
  if (previous != op + kVisibleStateCheck || !IsLegalTimerCheck(base, op)) return false;
  REXLOG_INFO("Copyright screen: fading out now (fast_boot)");
  const uint32_t pc = rex::memory::load_and_swap<uint32_t>(base + kScriptPc);
  rex::memory::store_and_swap<uint32_t>(base + kScriptPc, pc + Children(base, op));
  return true;
}

bool CutsceneSkippableCheckHook(PPCRegister& r3);

void FpsExpiryCheck(uint8_t* base, uint32_t op);

bool OpCheckValueHook(PPCRegister& r3) {
  FpsExpiryCheck(rex::system::kernel_state()->memory()->virtual_membase(), r3.u32);
  return LegalHoldCheckHook(r3) || CutsceneSkippableCheckHook(r3);
}
