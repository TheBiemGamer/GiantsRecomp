// Frame rate readout drawn by the game: a clone of the global Generic_Text sprite under the
// "screen container", so it shows in menus and gameplay in the game's own font. Layouts: UI1 report.

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>

#include <fmt/format.h>
#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>
#include <rex/system/xmemory.h>

#include "game_ui/game_ui.h"
#include "game_ui/script_menu.h"

REXCVAR_DEFINE_BOOL(perf_overlay, false, "Game",
                    "Show the frame rate, frame time and 1% low in the top-left corner.");

namespace giantsrecomp::game_ui {
namespace {

using rex::memory::load_and_swap;
using rex::memory::store_and_swap;
using Clock = std::chrono::steady_clock;

constexpr uint32_t kVtSpriteInfo = 0x820E22E8;  // tfbSpriteInfo
constexpr uint32_t kGenericTextFile = 0x22E900C;  // global.bld offsets; runtime = offset + package delta
constexpr uint32_t kUiContainersFile = 0x23740D4;
constexpr uint32_t kCurrentActor = 0x826AE590;
constexpr uint32_t kFnRegister = 0x821C8C98;   // (template, clone): what Spawn does after the copy
constexpr uint32_t kFnActivate = 0x821CAD98;   // (placement, 1)
constexpr uint32_t kFnSetActivator = 0x821AD830;
constexpr uint32_t kFnSetParent = 0x821CA008;  // (placement, &parent): moves it into parent +0x74
constexpr uint32_t kFnSetString = 0x821EF570;  // (sprite, &string)
constexpr uint32_t kFnSetRef = 0x82187250;
constexpr uint32_t kDirty = 0x20000000;        // sprite +0xA8: rebuild the text
constexpr size_t kTextChars = 48;
constexpr int kMarginX = 24, kMarginY = 14;  // inside the 5% title-safe margin
constexpr float kScale = 33.0f;

uint32_t F32Bits(float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  return u;
}

uint8_t* Base() { return rex::system::kernel_state()->memory()->virtual_membase(); }

struct State {
  uint32_t generic_text = 0;
  uint32_t any_string = 0;  // a StringInfo to clone; Generic_Text has none of its own
  uint32_t sprite = 0;  // our clone, holding our own reference
  uint32_t text = 0;    // UTF-16BE buffer in guest memory
  uint32_t scratch = 0;
  Clock::time_point last_scan{}, last_frame{}, window_start{};
  uint32_t window_frames = 0;
  std::array<float, 256> ms{};  // recent frame times, for the 1% low
  size_t ms_count = 0;
  bool shown = false;
} s;

// One pass over the heap for the template sprite and any StringInfo.
uint32_t FindGenericText() {
  uint8_t* base = Base();
  auto* mem = rex::system::kernel_state()->memory();
  for (uint32_t page = 0xA0000000; page < 0xC0000000; page += 0x1000) {
    auto* heap = mem->LookupHeap(page);
    uint32_t protect = 0;
    if (!heap || !heap->QueryProtect(page, &protect) || !(protect & rex::memory::kMemoryProtectRead)) continue;
    for (uint32_t a = page; a < page + 0x1000; a += 4) {
      const uint32_t vt = load_and_swap<uint32_t>(base + a);
      if (vt == kVtStringInfo && !s.any_string && U32(a + 0x18)) s.any_string = a;
      if (vt == kVtSpriteInfo && Name(a) == "Generic_Text") s.generic_text = a;
      if (s.generic_text && s.any_string) return s.generic_text;
    }
  }
  return 0;
}

// UI Containers / screen container: a UI Container Struct whose "container" holds the sprite.
uint32_t ScreenContainer() {
  const uint32_t ui = s.generic_text - kGenericTextFile + kUiContainersFile;
  const uint32_t sprite = U32(Member(Member(ui, "screen container"), "container") + 0x1C);
  return U32(sprite) == kVtSpriteInfo ? sprite : 0;
}

void WriteText(const std::string& text) {
  for (size_t i = 0; i < kTextChars; ++i) {
    store_and_swap<uint16_t>(Base() + s.text + 2 * i, i < text.size() ? uint16_t(text[i]) : 0);
  }
  W32(s.sprite + 0xA8, U32(s.sprite + 0xA8) | kDirty);
}

bool Create(GuestCalls& g) {
  const uint32_t parent = ScreenContainer();
  if (!parent) {
    REXLOG_WARN("perf_readout: no screen container sprite yet");
    return false;
  }
  auto* mem = rex::system::kernel_state()->memory();
  if (!s.text) s.text = mem->SystemHeapAlloc(2 * kTextChars);
  if (!s.scratch) s.scratch = mem->SystemHeapAlloc(16);
  const uint32_t string = g.Clone(s.any_string);
  const uint32_t sprite = string ? g.Clone(s.generic_text) : 0;
  if (!sprite) return false;
  W32(string + 0x18, s.text);
  W32(string + 0x1C, 0);  // flags OR'd into the sprite; no '@' number
  // The rest of sub_821CA8B8 (Spawn), which needs a script variable for the facing.
  for (uint32_t i = 0; i < 6; ++i) W32(sprite + 0x24 + 4 * i, U32(s.generic_text + 0x3C + 4 * i));
  // Location +0xA4: x high, y low, 1/16 UI unit (853x480 at 16:9); scale percent at +0xBC/+0xC0.
  W32(sprite + 0xA4, (uint32_t(kMarginX * 16) << 16) | uint32_t(kMarginY * 16));
  W32(sprite + 0xBC, F32Bits(kScale));
  W32(sprite + 0xC0, F32Bits(kScale));
  g.Call(kFnSetRef, sprite + 0x5C, s.generic_text);
  g.Call(kFnSetActivator, sprite, U32(kCurrentActor));
  g.Call(kFnRegister, s.generic_text, sprite);
  g.Call(kFnActivate, sprite, 1);
  W32(s.scratch, parent);
  g.Call(kFnSetParent, sprite, s.scratch);
  W32(s.scratch, string);
  g.Call(kFnSetString, sprite, s.scratch);
  s.sprite = sprite;
  REXLOG_INFO("perf_readout: sprite {:08X} under {:08X}, text {:08X}", sprite, parent, s.text);
  return true;
}

std::string Readout(double seconds) {
  const double fps = s.window_frames / seconds, avg_ms = 1000.0 * seconds / s.window_frames;
  const size_t n = std::min(s.ms_count, s.ms.size());
  std::array<float, 256> sorted = s.ms;
  const size_t worst = std::max<size_t>(1, n / 100);
  std::partial_sort(sorted.begin(), sorted.begin() + worst, sorted.begin() + n, std::greater<float>());
  double worst_ms = 0;
  for (size_t i = 0; i < worst; ++i) worst_ms += sorted[i];
  return fmt::format("{:.0f} FPS  {:.1f} ms  1% low {:.0f}", fps, avg_ms, 1000.0 * worst / worst_ms);
}

void OnFrame(PPCContext& ctx, uint8_t* base) {
  const bool on = REXCVAR_GET(perf_overlay);
  if (!on && !s.shown) return;
  const auto now = Clock::now();
  if (!on) {
    WriteText("");
    s.shown = false;
    return;
  }
  if (!s.sprite || U32(s.sprite) != kVtSpriteInfo) {
    s.sprite = 0;
    if (now - s.last_scan < std::chrono::seconds(2)) return;
    s.last_scan = now;
    if (!s.generic_text || !s.any_string) FindGenericText();
    if (!s.generic_text || !s.any_string) return;  // global.bld is not loaded yet
    GuestCalls g(ctx, base);
    if (!Create(g)) return;
    s.window_start = s.last_frame = now;
    s.window_frames = 0;
    WriteText("");
  }
  if (!s.shown) {
    s.shown = true;
    s.ms_count = 0;
    s.window_start = s.last_frame = now;
    s.window_frames = 0;
  }
  s.ms[s.ms_count++ % s.ms.size()] = std::chrono::duration<float, std::milli>(now - s.last_frame).count();
  s.last_frame = now;
  ++s.window_frames;
  const double seconds = std::chrono::duration<double>(now - s.window_start).count();
  if (seconds < 0.5) return;
  // "UI - Init UI Containers" may make a new screen container; follow it.
  const uint32_t parent = ScreenContainer();
  if (parent && U32(s.sprite + 0x6C) != parent) {
    GuestCalls g(ctx, base);
    W32(s.scratch, parent);
    g.Call(kFnSetParent, s.sprite, s.scratch);
    REXLOG_INFO("perf_readout: moved to new screen container {:08X}", parent);
  }
  WriteText(Readout(seconds));
  s.window_start = now;
  s.window_frames = 0;
}

}  // namespace
}  // namespace giantsrecomp::game_ui

// The game's swap wrapper around VdSwap: once per presented frame, on the game thread.
void LogicInterpOnPresent();
REX_EXTERN(__imp__sub_823DA640);
REX_HOOK_RAW(sub_823DA640) {
  LogicInterpOnPresent();
  giantsrecomp::game_ui::ButtonGlyphsOnFrame();
  giantsrecomp::game_ui::OnFrame(ctx, base);
  __imp__sub_823DA640(ctx, base);
}
