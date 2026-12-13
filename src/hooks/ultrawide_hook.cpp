// Fits the camera and the UI layout to the window's aspect ratio, read live from the presenter.
// Both only widen: the game is built for 16:9, so a narrower window keeps 16:9 and letterboxes.

#include <algorithm>
#include <atomic>
#include <cmath>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/memory/utils.h>
#include <rex/runtime.h>
#include <rex/system/interfaces/graphics.h>
#include <rex/ui/presenter.h>

REXCVAR_DEFINE_BOOL(ultrawide_hud, true, "Graphics",
                    "On a screen wider than 16:9, lay out the HUD and menus for the real screen "
                    "width, with edge elements at the screen edges, instead of stretching the 16:9 "
                    "layout.");

REXCVAR_DEFINE_BOOL(ultrawide_fov, true, "Graphics",
                    "On a screen wider than 16:9, show more of the scene at the sides instead of "
                    "stretching the picture.");

namespace {

std::atomic<rex::ui::Presenter*> g_presenter{nullptr};

// Window width / height, or 0 before the window exists. The presenter updates it on resize.
double WindowAspect() {
  rex::ui::Presenter* presenter = g_presenter.load(std::memory_order_relaxed);
  if (!presenter) {
    auto* runtime = rex::Runtime::instance();
    auto* graphics = runtime ? runtime->graphics_system() : nullptr;
    presenter = graphics ? graphics->presenter() : nullptr;
    if (!presenter) return 0.0;
    g_presenter.store(presenter, std::memory_order_relaxed);
  }
  uint32_t width = 0, height = 0;
  return presenter->GetSurfaceSize(width, height) ? double(width) / double(height) : 0.0;
}

// The game sets the screen width once and later calls read back what this hook wrote, so keep
// the game's own width to narrow back to after a resize.
float g_game_screen_width = 0.0f;
float g_hook_screen_width = -1.0f;

}  // namespace

// The UI camera refresh (0x821910A8) builds the UI's 2D projection through
// BuildOrthographicProjectionMatrix with left=0, top=0 and right/bottom from a screen object,
// [[r28 + 20] + 236], width at +180 and height at +184; it also caches the width at r29 + 112.
// The UI layout aligns left, center and right elements to that width, so widening it puts edge
// elements at the real screen edges. Only that call site (lr 0x8219118C) is touched.
REX_EXTERN(__imp__BuildOrthographicProjectionMatrix);
REX_HOOK_RAW(BuildOrthographicProjectionMatrix) {
  if (uint32_t(ctx.lr) == 0x8219118C) {
    using rex::memory::load_and_swap;
    using rex::memory::store_and_swap;
    const double aspect = REXCVAR_GET(ultrawide_hud) ? WindowAspect() : 0.0;
    double game_right = ctx.f2.f64;
    const uint32_t owner = load_and_swap<uint32_t>(base + ctx.r28.u32 + 20);
    const uint32_t screen = owner ? load_and_swap<uint32_t>(base + owner + 236) : 0;
    if (screen) {
      const float width = load_and_swap<float>(base + screen + 180);
      const float height = load_and_swap<float>(base + screen + 184);
      const bool ours = width == g_hook_screen_width;
      if (!ours) g_game_screen_width = width;
      // right was read from this width, truncated, before the call.
      if (ours && game_right == std::trunc(width)) game_right = std::trunc(g_game_screen_width);
      // The 0.5 px margin keeps a 16:9 window bit-identical to the game's own layout.
      const float fit = float(height * aspect);
      const float wide = fit > g_game_screen_width + 0.5f ? fit : g_game_screen_width;
      if (wide != width) store_and_swap<float>(base + screen + 180, wide);
      g_hook_screen_width = wide;
    }
    if (ctx.f1.f64 == 0.0) {
      const double fit = ctx.f3.f64 * aspect;
      const double right = fit > game_right + 0.5 ? fit : game_right;
      ctx.f2.f64 = right;
      store_and_swap<int32_t>(base + ctx.r29.u32 + 112, int32_t(right));
    }
  }

  __imp__BuildOrthographicProjectionMatrix(ctx, base);
}

// Every perspective projection goes through
// BuildPerspectiveProjectionMatrix(left, right, bottom, top, near, far, out); widening left/right
// about their center keeps the vertical field of view (Hor+).
REX_EXTERN(__imp__BuildPerspectiveProjectionMatrix);
REX_HOOK_RAW(BuildPerspectiveProjectionMatrix) {
  const double aspect = REXCVAR_GET(ultrawide_fov) ? WindowAspect() : 0.0;
  const double half_height = (ctx.f4.f64 - ctx.f3.f64) * 0.5;
  const double half_width = half_height * aspect;
  // The margin keeps a 16:9 window bit-identical to the game's own projection.
  if (half_height > 0.0 && half_width > (ctx.f2.f64 - ctx.f1.f64) * 0.5 * 1.001) {
    const double center = (ctx.f1.f64 + ctx.f2.f64) * 0.5;
    ctx.f1.f64 = center - half_width;
    ctx.f2.f64 = center + half_width;
  }

  __imp__BuildPerspectiveProjectionMatrix(ctx, base);
}
