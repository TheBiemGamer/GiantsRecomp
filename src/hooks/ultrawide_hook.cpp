// Fits the camera and the UI layout to the window's aspect ratio, read live from the presenter.
// Both only widen: the game is built for 16:9, so a narrower window keeps 16:9 and letterboxes.

#include <atomic>
#include <cmath>
#include <cstring>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/memory/utils.h>
#include <rex/runtime.h>
#include <rex/system/interfaces/graphics.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/presenter.h>

REXCVAR_DEFINE_BOOL(ultrawide_hud, true, "Graphics",
                    "On a screen wider than 16:9, lay out the HUD and menus for the real screen "
                    "width, with edge elements at the screen edges, instead of stretching the 16:9 "
                    "layout.");

REXCVAR_DEFINE_BOOL(ultrawide_fov, true, "Graphics",
                    "On a screen wider than 16:9, show more of the scene at the sides instead of "
                    "stretching the picture.");

bool MoviePlaying();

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

// The UI's aspect, or 0 for the game's 16:9. A movie can draw in the UI's space: it keeps 16:9 so
// it fills the frame the presenter shows at 16:9 with bars (intro_skip_hook.cpp).
double UiAspect() {
  return REXCVAR_GET(ultrawide_hud) && !MoviePlaying() ? WindowAspect() : 0.0;
}

// The game sets the screen width once and later calls read back what this hook wrote, so keep
// the game's own width to narrow back to after a resize.
float g_game_screen_width = 0.0f;
float g_hook_screen_width = -1.0f;

// The UI camera refresh runs only now and then, not every frame, so the perspective hook replays
// its last call when the window aspect changes. Guest addresses and the call's other arguments.
struct UiCamera {
  uint32_t screen = 0, camera = 0, matrix = 0;
  double game_right = 0.0, bottom = 0.0, z_near = 0.0, z_far = 0.0;
};
UiCamera g_ui;
std::atomic<double> g_ui_aspect{-1.0};

// Widens the screen object, the camera's cached width and right (f2) of an ortho call to aspect.
void FitUiCamera(PPCContext& ctx, uint8_t* base, double aspect, uint32_t screen, uint32_t camera) {
  using rex::memory::load_and_swap;
  using rex::memory::store_and_swap;
  double game_right = ctx.f2.f64;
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
  g_ui.game_right = game_right;
  if (ctx.f1.f64 == 0.0) {
    const double fit = ctx.f3.f64 * aspect;
    const double right = fit > game_right + 0.5 ? fit : game_right;
    ctx.f2.f64 = right;
    store_and_swap<int32_t>(base + camera + 112, int32_t(right));
  }
  g_ui_aspect.store(aspect, std::memory_order_relaxed);
}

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
    const uint32_t owner = load_and_swap<uint32_t>(base + ctx.r28.u32 + 20);
    const uint32_t screen = owner ? load_and_swap<uint32_t>(base + owner + 236) : 0;
    g_ui.screen = screen;
    g_ui.camera = ctx.r29.u32;
    g_ui.matrix = ctx.r3.u32;
    g_ui.bottom = ctx.f3.f64;
    g_ui.z_near = ctx.f5.f64;
    g_ui.z_far = ctx.f6.f64;
    FitUiCamera(ctx, base, UiAspect(), screen, ctx.r29.u32);
  }

  __imp__BuildOrthographicProjectionMatrix(ctx, base);
}

// Every perspective projection goes through
// BuildPerspectiveProjectionMatrix(left, right, bottom, top, near, far, out); widening left/right
// about their center keeps the vertical field of view (Hor+).
REX_EXTERN(__imp__BuildPerspectiveProjectionMatrix);
REX_HOOK_RAW(BuildPerspectiveProjectionMatrix) {
  const double ui_aspect = UiAspect();
  if (g_ui.matrix && ui_aspect != g_ui_aspect.load(std::memory_order_relaxed)) {
    PPCContext ui = ctx;
    ui.f1.f64 = 0.0;
    ui.f2.f64 = g_ui.game_right;
    ui.f3.f64 = g_ui.bottom;
    ui.f4.f64 = 0.0;
    ui.f5.f64 = g_ui.z_near;
    ui.f6.f64 = g_ui.z_far;
    ui.r3.u32 = g_ui.matrix;
    FitUiCamera(ui, base, ui_aspect, g_ui.screen, g_ui.camera);
    __imp__BuildOrthographicProjectionMatrix(ui, base);
  }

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

// After 0x821916AC in sub_821915A8, which emits one UI element's world matrix (r22) each frame; the
// element is at r1+92. The portal backdrop models are sized for 16:9, so on wider screens their sides
// and the scene behind them show. Widen only those models; sprites and text keep their size.
void PortalBackdropHook(PPCRegister& r1, PPCRegister& r22) {
  const double k = UiAspect() / (16.0 / 9.0);
  if (k <= 1.0) return;
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  const uint32_t element = rex::memory::load_and_swap<uint32_t>(base + r1.u32 + 92);
  const uint32_t name = element ? rex::memory::load_and_swap<uint32_t>(base + element + 8) : 0;
  if (!name) return;
  const char* n = reinterpret_cast<const char*>(base + name);
  if (std::strcmp(n, "portal_clouds_doughnut") && std::strncmp(n, "portal_element_background_", 26))
    return;
  for (uint32_t i = 0; i < 12; i += 4) {
    const float v = rex::memory::load_and_swap<float>(base + r22.u32 + i);
    rex::memory::store_and_swap<float>(base + r22.u32 + i, float(v * k));
  }
}
