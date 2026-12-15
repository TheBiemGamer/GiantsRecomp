// Draws the 3D scene at another size than the Xbox 360's 1000x600.
// Ported from tsapZ's GiantsRecomp (src/hooks/scene_size_hook.cpp, MIT, GiantsRecomp
// contributors), with the size taken from the window instead of a fixed 1280x720.
//
// sub_821939E0 makes the scene's render target at the screen's size but at most 1000x600 (the
// 360's EDRAM holds a 1000x600 scene with 2x MSAA in one piece):
//   lwz r11,16(r3) / li r29,1000 / cmplwi cr6,r11,1000 / bgt / mr r29,r11 -> loc_82193A38: r29
//   lwz r5,20(r3) / cmplwi cr6,r5,600 / ble / li r5,600                    -> loc_82193A60: r5
// and passes r29 / r5 to sub_82196150, which makes the target. sub_8218ED90 / sub_8218EDD8 return
// the same capped width / height to the code after the scene (resolve texture, post effects).
//
// EDRAM: the game plans its passes for the 360's 2048 tiles. A pass above that is cut into
// predicated-tiling strips (sub_822F9B20), which the SDK can't resolve (black scenes, tsapZ #30),
// and depth goes to the top of 2048 tiles (sub_822FA6E8), over the colours. With the SDK's
// 4096-tile EDRAM the two EDRAM hooks let a pass up to 4096 tiles go untiled and put depth at the
// top of 4096. 4096 tiles is the most the 12-bit base fields address: colour and depth at 2x MSAA
// fit up to about 1520x856 (16:9); resolution_scale multiplies that on the host, not in EDRAM.

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

#include <rex/cvar.h>
#include <rex/graphics/edram_layout.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/ppc/context.h>
#include <rex/runtime.h>
#include <rex/system/kernel_state.h>
#include <rex/system/interfaces/graphics.h>
#include <rex/ui/presenter.h>

REXCVAR_DEFINE_STRING(scene_resolution, "native", "Graphics",
                      "3D resolution. \"native\": draw the 3D scene at your window's size divided by "
                      "resolution_scale, up to about 1520x856. \"console\": the Xbox 360's "
                      "1000x600, stretched. Or a size such as \"1280x720\".")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

REXCVAR_DECLARE(bool, ultrawide_fov);

namespace {

constexpr uint32_t kGameWidth = 1000;
constexpr uint32_t kGameHeight = 600;
constexpr uint32_t kGameEdramTiles = 2048;
// The game's screen size, which the scene must not match exactly (in Swap Force a scene at exactly
// the screen's size crashed in about half of its save loads; tsapZ kept the rule for Giants).
constexpr uint32_t kScreenWidth = 1280;
constexpr uint32_t kScreenHeight = 720;

struct Size {
  uint32_t width = 0, height = 0;
};

uint32_t SceneTiles(uint32_t width, uint32_t height) {
  // Colour and depth, 2x MSAA: a tile is 80x8 pixels.
  return 2 * ((width + 79) / 80) * ((height + 7) / 8);
}

// The scene that fills the window at resolution_scale with square pixels, never fewer pixels than
// the console's, shrunk to fit the EDRAM.
Size NativeSize(uint32_t window_w, uint32_t window_h, uint32_t edram_tiles) {
  // The camera keeps 16:9 unless ultrawide_fov widens it to a wider window.
  double aspect = 16.0 / 9.0;
  if (REXCVAR_GET(ultrawide_fov)) aspect = std::max(aspect, double(window_w) / window_h);
  const double scale = std::max(1, std::atoi(rex::cvar::GetFlagByName("resolution_scale").c_str()));
  double h = std::min(double(window_h), window_w / aspect) / scale;
  h = std::max(h, std::sqrt(kGameWidth * kGameHeight / aspect));
  Size size;
  for (uint32_t ih = uint32_t(h) & ~1u; ih >= kGameHeight / 2; ih -= 2) {
    size = {uint32_t(ih * aspect) & ~1u, ih};
    if (SceneTiles(size.width, size.height) <= edram_tiles) break;
  }
  return size;
}

// The scene_resolution size for this window; {} keeps the console's 1000x600.
Size RequestedSize(uint32_t window_w, uint32_t window_h, uint32_t edram_tiles) {
  const std::string text = REXCVAR_GET(scene_resolution);
  Size size;
  unsigned w = 0, h = 0;
  if (text == "native") {
    if (!window_w || !window_h) {
      REXLOG_WARN("Scene size: no window size yet; keeping 1000x600");
      return {};
    }
    size = NativeSize(window_w, window_h, edram_tiles);
  } else if (std::sscanf(text.c_str(), "%ux%u", &w, &h) == 2 && w >= 320 && h >= 240) {
    size = {w, h};
  } else if (text != "console" && !text.empty()) {
    REXLOG_WARN("Scene size: '{}' is not native, console or WIDTHxHEIGHT; keeping 1000x600", text);
  }
  if (size.width == kScreenWidth && size.height == kScreenHeight) {
    size = {kScreenWidth - 16, kScreenHeight - 16};
  }
  return size;
}

Size ConfiguredSize() {
  const uint32_t edram = std::max(kGameEdramTiles, rex::graphics::ActiveEdramLayout().tile_count);
  auto* runtime = rex::Runtime::instance();
  auto* graphics = runtime ? runtime->graphics_system() : nullptr;
  auto* presenter = graphics ? graphics->presenter() : nullptr;
  uint32_t window_w = 0, window_h = 0;
  if (presenter) presenter->GetSurfaceSize(window_w, window_h);
  Size size = RequestedSize(window_w, window_h, edram);
  if (size.width && SceneTiles(size.width, size.height) > edram) {
    REXLOG_WARN("Scene size: {}x{} doesn't fit into {} EDRAM tiles; keeping 1000x600", size.width,
                size.height, edram);
    size = {};
  }
  if (size.width) {
    REXLOG_INFO("Scene size: {}x{} ({} of {} EDRAM tiles)", size.width, size.height,
                SceneTiles(size.width, size.height), edram);
  }
  return size;
}

const Size& Configured() {
  static const Size size = ConfiguredSize();
  return size;
}

}  // namespace

namespace giantsrecomp {
uint32_t SceneEdramTilesNeeded(uint32_t window_w, uint32_t window_h) {
  const Size size = RequestedSize(window_w, window_h, rex::graphics::xenos::kEdramTileCountMax);
  return size.width ? SceneTiles(size.width, size.height) : 0;
}
}  // namespace giantsrecomp

// loc_82193A38: r29 = the scene's width, the screen's but at most 1000.
void SceneWidthHook(PPCRegister& r29) {
  const Size& size = Configured();
  if (size.width && r29.u32 == kGameWidth) r29.u64 = size.width;
}

// loc_82193A60: r5 = the scene's height, the screen's but at most 600.
void SceneHeightHook(PPCRegister& r5) {
  const Size& size = Configured();
  if (size.width && r5.u32 == kGameHeight) r5.u64 = size.height;
}

// The ends of sub_8218ED90 / sub_8218EDD8: r3 = the scene's width / height they return.
void SceneWidthResultHook(PPCRegister& r3) { SceneWidthHook(r3); }
void SceneHeightResultHook(PPCRegister& r3) { SceneHeightHook(r3); }

// Before 0x822F9C30 (cmpwi cr6,r5,0x800): r5 is the pass's tile count. A pass that fits the
// larger EDRAM becomes 2048, so the comparison takes the untiled path (which doesn't read r5).
void EdramTilingHook(PPCRegister& r5) {
  const uint32_t tiles = rex::graphics::ActiveEdramLayout().tile_count;
  if (tiles <= kGameEdramTiles || r5.u32 <= kGameEdramTiles || r5.u32 > tiles) return;
  r5.u64 = kGameEdramTiles;
}

// Before 0x822FA8A8: r9 = 2048 - r11 is the depth surface's EDRAM base, r11 its tile count; the
// next store saves r9. A pass whose colour (as large as its depth: one 32bpp target, 2x MSAA) and
// depth don't fit 2048 tiles gets its depth at the top of the larger EDRAM. Passes that fit keep
// the game's plan: moving them too doubled the depth transfers between passes (+3.9 ms at scale 2).
void EdramDepthBaseHook(PPCRegister& r9, PPCRegister& r11) {
  const uint32_t tiles = rex::graphics::ActiveEdramLayout().tile_count;
  if (tiles <= kGameEdramTiles || 2 * r11.u32 <= kGameEdramTiles || r11.u32 > tiles) return;
  r9.u64 = tiles - r11.u32;
}

// Before 0x822FB2B8 in sub_822FB260, the render context's SetViewport(x, y, w, h): r3 = the bound
// target. The scene renderer asks for the whole 1280x720 screen and the code only clamps that to
// the target, so a scene larger than the screen filled only its bottom-left 1280x720.
void SceneViewportHook(PPCRegister& r3, PPCRegister& r4, PPCRegister& r5, PPCRegister& r6,
                       PPCRegister& r7) {
  const Size& size = Configured();
  if (!size.width || r4.u32 || r5.u32 || r6.u32 != kScreenWidth || r7.u32 != kScreenHeight) return;
  const uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  if (rex::memory::load_and_swap<uint32_t>(base + r3.u32 + 16) == size.width &&
      rex::memory::load_and_swap<uint32_t>(base + r3.u32 + 20) == size.height) {
    r6.u64 = size.width;
    r7.u64 = size.height;
  }
}
