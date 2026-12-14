// From tsapZ's GiantsRecomp (github.com/tsapZ/GiantsRecomp), MIT License,
// Copyright (c) 2026 GiantsRecomp contributors, SSARecomp contributors, SwapForceRecomp contributors.
//
// A guard for a crash when a Heroic Challenge loads (2026-12-03, the night test round's first sweep of Giants'
// challenges: 9 of 9 runs, each within a second of a challenge level being asked for, the player not in yet): a read
// of guest 0x78 in sub_82246390 (call chain sub_821AC838 <- sub_821C68D0).
//
// sub_82246390 asks an object held in the global 0x82673738 (lis r8,-32153; lwz r10,14136(r8)) something: it copies
// ten doubles from the buffer that object's +120 points to (lwz r11,120(r10), the faulting read), calls an entry of a table in it (+128,
// +2736) and returns a float in f1, or, when the call found nothing, the default f31 (lfs f31,612(r31) with
// r31 = 0x820CFEC0, so the float at 0x820D0124). The global is written in two places: sub_822433F8 makes the object
// (stw r29,14136(r11)) and sub_82244120 stores another value (stw r27,14136(r28)), so it is torn down and made anew
// around a level change, and something in the arriving challenge asked in between.
//
// With the global 0 the hook returns at once with that same default in f1: what the function itself answers when its
// question finds nothing.

#include <atomic>
#include <cstdint>
#include <cstring>

#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

namespace {

constexpr uint32_t kQueryObject = 0x82673738;  // the object sub_82246390 asks
constexpr uint32_t kDefaultAnswer = 0x820D0124;  // its default answer, a float in the image (612 past 0x820CFEC0)

}  // namespace

// At the start of sub_82246390 (return_on_true): true when the object to ask isn't there; f1 gets the default.
bool NullWorldQueryHook(PPCRegister& f1) {
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  if (rex::memory::load_and_swap<uint32_t>(base + kQueryObject) != 0) return false;
  const uint32_t bits = rex::memory::load_and_swap<uint32_t>(base + kDefaultAnswer);
  float value = 0.0f;
  std::memcpy(&value, &bits, sizeof(value));
  f1.f64 = value;
  static std::atomic<int> logged{0};
  if (logged.fetch_add(1) < 3) {
    REXLOG_WARN("World query: sub_82246390 asked while the object at 0x82673738 isn't there (a level changing); "
                "answered its default {:.3f} (2026-12-03, Heroic Challenges)", value);
  }
  return true;
}
