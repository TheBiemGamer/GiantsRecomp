// Lets the skip button (the game's controller "action 4") end cutscenes the game marks as not
// skippable, or skippable on a replay only.
//
// The game's own skip check (global.bld, CutsceneSystem.ai, "CS Internal - Update Cutscene") runs
// when a joined player presses action 4 after the first second of a cutscene: it checks
// `[current cutscene, cutscene definition, skippable] == 0` (true jumps on to the replay-only test,
// which needs the adventure completed; false goes straight to the entry-beam and unskippable-scene
// tests and then "CS Internal - Skip Cutscene", which runs every scene's on-skip actions). The hook
// makes that one check false, so only the skippable flag is bypassed and the rest of the path is the
// game's. OpCheckValue's exec (sub_821E2438, r3 = op) on a false check adds the op's child count
// (+0x1A) to the script PC (0x82671E24) and returns; the hook does the same and returns.

#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

#include "script_objects.h"

REXCVAR_DEFINE_BOOL(cutscene_skip_always, false, "Game",
                    "Allow skipping every cutscene: the skip button also ends cutscenes the game "
                    "only lets you skip on a replay, or not at all.");

namespace {

using namespace giantsrecomp::script;

constexpr uint32_t kScriptPc = 0x82671E24;
constexpr uint32_t kCompareEqual = 1;
// The skippable check covers the replay-only test that follows it (10 ops in global.bld).
constexpr uint16_t kSkippableCheckChildren = 10;

bool IsSkippableCheck(uint8_t* base, uint32_t op) {
  // The game has just handed over this op, so its own fields are read without a check; the cheap
  // compare and child-count filter keeps the name reads to a few ops.
  if (rex::memory::load_and_swap<uint16_t>(base + op + 0x1A) != kSkippableCheckChildren ||
      rex::memory::load_and_swap<uint32_t>(base + op + 0x20) != kCompareEqual) {
    return false;
  }
  return NameIs(base, StackItem(base, op + 0x1C, -1) + 0x1C, "skippable") &&
         NameIs(base, StackItem(base, op + 0x1C, -2) + 0x1C, "cutscene definition") &&
         NameIs(base, StackItem(base, op + 0x1C, 0) + 0x1C, "current cutscene");
}

}  // namespace

bool CutsceneSkippableCheckHook(PPCRegister& r3) {
  if (!REXCVAR_GET(cutscene_skip_always)) return false;
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  const uint32_t op = r3.u32;
  if (!IsSkippableCheck(base, op)) return false;
  const uint32_t pc = rex::memory::load_and_swap<uint32_t>(base + kScriptPc);
  rex::memory::store_and_swap<uint32_t>(base + kScriptPc, pc + kSkippableCheckChildren);
  REXLOG_INFO("Cutscene skip allowed (cutscene_skip_always)");
  return true;
}

