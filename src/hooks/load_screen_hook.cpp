// Shorter fades on the level loading card (fast_loading_screens). The load itself is not changed.
//
// A level change (PauseController.ai in global.bld) builds the "Chapter / Loading..." card in
// "System - Create Level Loadscreen", which fades its sprites in through "UI - Show Streaming Sprites
// When Ready" with "alpha in time" 0.25 s. Once the level is loaded, "System - Remove Level Loadscreen"
// sets its "loadscreen remove wait ticker", then starts two sprite keyframers whose key times it writes
// through the reference "Val Scratch G1": 0.125 s and 0.75 s (fade out), 0.125 s. Both times are game
// time in seconds, so the fades take the same time at any frame rate.
//
// The hook divides those times by kSpeedUp: the fade-in at the parameter's bind (the literal is
// changed for that one evaluation), the fade-out right after each key time is written.

#include <cstdint>
#include <cstring>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/system/kernel_state.h>

#include "script_objects.h"

REXCVAR_DEFINE_BOOL(fast_loading_screens, true, "Game",
                    "Shorter loading screens: the level loading card fades in and out faster. The "
                    "loading itself is not skipped.");

namespace {

using namespace giantsrecomp::script;

constexpr float kSpeedUp = 3.0f;
constexpr float kCardFadeIn = 0.25f;  // the title screen calls the same macro with 0.125 s; left alone
constexpr uint32_t kCurrentMacro = 0x826AE584;  // the macro definition whose body runs
constexpr uint32_t kVtScriptReference = 0x820DF750;  // as in game_ui/script_menu.h
constexpr int kCardKeyTimes = 3;

uint32_t U32(uint8_t* base, uint32_t a) { return rex::memory::load_and_swap<uint32_t>(base + a); }

// Whether an igObject's name (+8) is `name`.
bool ObjNameIs(uint8_t* base, uint32_t obj, const char* name) {
  uint32_t s = 0;
  if (!ReadU32(base, obj + 8, s)) return false;
  const uint32_t size = uint32_t(std::strlen(name)) + 1;
  const uint8_t* p = Readable(base, s, size);
  return p && std::memcmp(p, name, size) == 0;
}

uint32_t g_remove_macro = 0;   // "System - Remove Level Loadscreen", once seen
uint32_t g_macro_checked = 0;  // last macro pointer compared by name
bool g_after_ticker = false;   // the previous set was the remove wait ticker
int g_key_times_left = 0;      // key times still to shorten
int g_sets_left = 0;           // sets left before giving up on the key times

uint32_t g_patched_literal = 0;  // fade-in literal changed for one bind
uint32_t g_patched_bits = 0;

}  // namespace

// Runs after every OpSetValue execute (r3 = op).
void LoadScreenOnSet(uint8_t* base, uint32_t op) {
  if (!REXCVAR_GET(fast_loading_screens)) return;
  const uint32_t macro = U32(base, kCurrentMacro);
  if (macro != g_macro_checked) {
    g_macro_checked = macro;
    if (!g_remove_macro && ObjNameIs(base, macro, "System - Remove Level Loadscreen")) g_remove_macro = macro;
  }
  const bool after_ticker = g_after_ticker;
  g_after_ticker = macro && macro == g_remove_macro &&
                   NameIs(base, LastItem(base, op + 0x1C) + 0x1C, "loadscreen remove wait ticker");
  if (g_after_ticker) return;
  // The wait path also sets the ticker, then ends; the remove path starts a keyframer next.
  if (after_ticker && NameIs(base, LastItem(base, op + 0x1C) + 0x1C, "running at pause level")) {
    g_key_times_left = kCardKeyTimes;
    g_sets_left = 64;
    return;
  }
  if (g_key_times_left == 0) return;
  if (--g_sets_left == 0) {
    REXLOG_WARN("Loading card: {} fade-out key times not found (fast_loading_screens)", g_key_times_left);
    g_key_times_left = 0;
    return;
  }
  const uint32_t ref = StackItem(base, op + 0x1C, 0);
  uint32_t vt = 0, value = 0;
  if (!ReadU32(base, ref, vt) || vt != kVtScriptReference || !ObjNameIs(base, ref, "Val Scratch G1") ||
      !ReadU32(base, ref + 0x1C, value) || !Readable(base, value + 0x20, 4)) {
    return;
  }
  const float t = rex::memory::load_and_swap<float>(base + value + 0x20);
  rex::memory::store_and_swap<float>(base + value + 0x20, t / kSpeedUp);
  if (--g_key_times_left == 0) REXLOG_INFO("Loading card: fading out faster (fast_loading_screens)");
}

// At a macro parameter's bind (r31 = parameter, r3 = its value about to be evaluated).
void LoadScreenParamHook(uint32_t value, uint32_t param) {
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  if (g_patched_literal) {
    rex::memory::store_and_swap<uint32_t>(base + g_patched_literal, g_patched_bits);
    g_patched_literal = 0;
  }
  if (!REXCVAR_GET(fast_loading_screens)) return;
  static constexpr char kName[] = "alpha in time";
  const uint32_t name = U32(base, param + 0x1C) & ~1u;
  if (!name || std::strncmp(reinterpret_cast<const char*>(base + name), kName, sizeof(kName)) != 0) return;
  // A literal value: an empty stack (ValueRHSVariant +8) with the number at +0x20.
  uint32_t stack = 0, count = 0, bits = 0;
  if (!ReadU32(base, value + 8, stack) || !ReadU32(base, stack + 8, count) || count != 0 ||
      !ReadU32(base, stack + 0x20, bits)) {
    return;
  }
  float literal;
  std::memcpy(&literal, &bits, 4);
  if (literal != kCardFadeIn) return;
  g_patched_literal = stack + 0x20;
  g_patched_bits = bits;
  rex::memory::store_and_swap<float>(base + stack + 0x20, kCardFadeIn / kSpeedUp);
  REXLOG_INFO("Loading card: fading in faster (fast_loading_screens)");
}
