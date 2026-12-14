#include "app/giantsrecomp_app.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <cstdlib>
#include <utility>

#include <rex/cvar.h>
#include <rex/filesystem.h>
#include <rex/input/input_system.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/window.h>
#include <SDL3/SDL_video.h>

#include "app/ambient_occlusion.h"
#include "app/color_grade.h"
#include "app/game_icon.h"
#include "app/localization.h"
#include "app/soft_shadows.h"
#include "app/xex_verify.h"
#include "game_ui/game_ui.h"
#include "generated/default/giantsrecomp_pch.h"
#include "harness/harness.h"
#include "portal_rex/portal_overlay_dialog.h"
#include "portal_rex/portal_rex.h"

// Manual override for the ImGui overlay's size, since there's no reliable way to auto-detect "the
// default looks too small/big" across platforms: the SDK's own physical-to-logical DPI conversion
// (ImGuiDrawer::Draw/UpdateMousePosition) already compensates for actual OS display scaling, so
// this is on top of that -- for e.g. a large 4K monitor running at 100% OS scaling, which the SDK
// can't distinguish from a small one (both report the same "DPI").
REXCVAR_DEFINE_DOUBLE(ui_scale, 1.0, "UI",
                     "Scales the ImGui overlay's font size and widget sizing. Increase for large "
                     "screens where the default looks small.")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

REXCVAR_DEFINE_BOOL(physical_input, true, "Input",
                    "Reads controllers, the keyboard and the mouse. Off: the game sees one idle "
                    "controller, only the test harness can press buttons, and portal_mode "
                    "defaults to software")
    .lifecycle(rex::cvar::Lifecycle::kInitOnly);

std::unique_ptr<rex::ui::WindowedApp> GiantsrecompApp::Create(rex::ui::WindowedAppContext& ctx) {
  return std::unique_ptr<GiantsrecompApp>(new GiantsrecompApp(ctx, "giantsrecomp",
      PPCImageConfig));
}

void GiantsrecompApp::OnPreSetup(rex::RuntimeConfig& config) {
  // The Xenos GPU plugin renders the Xbox 360 command stream; without it nothing is drawn.
  if (config.gpu_plugin.empty()) config.gpu_plugin = "xenos";
  // Tool mode opens no SDL gamepad or keyboard driver, only the idle placeholder pad; the harness
  // adds its own driver later.
  if (!REXCVAR_GET(physical_input))
    config.input_factory = [](bool) -> std::unique_ptr<rex::system::IInputSystem> {
      return rex::input::CreateDefaultInputSystem(true);
    };
  // Some of the game's text (e.g. the autosave warning dialog) is already resolved by the time
  // OnPostSetup runs -- apply this as early as possible, before the XEX even loads.
  giantsrecomp::ApplyLanguageSetting();
}

std::optional<rex::PathConfig> GiantsrecompApp::OnFinalizePaths(
    const rex::PathConfig& defaults, std::function<void(rex::PathConfig)> resume) {
  // The game binds textures whose fetch constant type is 0 on most draws; the SDK skips them
  // unless this is on. Set here because the flag lives in the GPU plugin, loaded after OnPreSetup.
  // A program default, so a settings file or --flag still wins.
  rex::cvar::SetFlagAsProgramDefault("gpu_allow_invalid_fetch_constants", "true");
  // Runs after the window opens and before the GPU starts: a 3D scene above 2048 EDRAM tiles needs
  // the 4096-tile EDRAM, which costs about 4 ms per frame at resolution_scale 2 when not needed.
  if (!rex::cvar::HasNonDefaultValue("edram_tile_count")) {
    auto* w = window();
    const uint32_t tiles = giantsrecomp::SceneEdramTilesNeeded(
        w ? w->GetActualPhysicalWidth() : 0, w ? w->GetActualPhysicalHeight() : 0);
    if (tiles > 2048) rex::cvar::SetFlagAsProgramDefault("edram_tile_count", "4096");
    REXLOG_INFO("Scene size: needs {} EDRAM tiles; using {}", tiles,
                rex::cvar::GetFlagByName("edram_tile_count"));
  }
  return rex::ReXApp::OnFinalizePaths(defaults, std::move(resume));
}

namespace {

// The window and taskbar icon: the logo from the player's own disc, read when the game starts. No
// disc logo, no icon.
void SetWindowIconFromDisc(const std::filesystem::path& nxeart) {
  giantsrecomp::IconImage icon = giantsrecomp::LoadDiscLogo(nxeart, 256);
  int count = 0;
  SDL_Window** windows = SDL_GetWindows(&count);
  if (!icon.rgba.empty() && windows && count > 0) {
    if (SDL_Surface* surface = SDL_CreateSurfaceFrom(icon.side, icon.side, SDL_PIXELFORMAT_RGBA32,
                                                     icon.rgba.data(), icon.side * 4)) {
      if (SDL_SetWindowIcon(windows[0], surface)) REXLOG_INFO("Window icon: the logo from {}", nxeart.string());
      SDL_DestroySurface(surface);
    }
  }
  SDL_free(windows);
}

}  // namespace

void GiantsrecompApp::OnPostSetup() {
  // Harness games run without physical input; the default hybrid mode would claim the player's real
  // portal and could save to a figure on it. A portal_mode from the command line or config still wins.
  if (!REXCVAR_GET(physical_input) && rex::cvar::SetFlagAsProgramDefault("portal_mode", "software"))
    REXLOG_INFO("Portal: software, because physical_input is off and nothing set portal_mode");
  skylanders::InstallPortal(user_data_root() / "figures");
  giantsrecomp::harness::Install(runtime());
  SetWindowIconFromDisc(game_data_root() / "nxeart");
  giantsrecomp::InstallColorGrading(rex::filesystem::GetExecutableFolder() / "data" / "color_grading");
  giantsrecomp::InstallAmbientOcclusion();
  giantsrecomp::InstallSoftShadows();
  // The F3 debug overlay's FPS line only shows once something calls this; nothing did, so it
  // silently stayed blank. Sampled from the SDK's dedicated guest-swap counter (which only
  // advances on an actual presented guest frame -- see CommandProcessor::guest_frame_count())
  // rather than counting how often the overlay itself gets redrawn: the overlay is repainted at
  // the host's presentation rate, which is a different clock than the guest's and would have
  // reported host FPS mislabeled as "Guest".
  SetGuestFrameStats([this] { return ComputeFrameStats(); });
}

void GiantsrecompApp::OnConfigureFonts(ImFontAtlas* atlas) {
  // The SDK's built-in font (ProggyTiny, forced OversampleH/V=1 + PixelSnapH) is a tiny debug
  // font with no antialiasing. Add a real, readable, antialiased font (ImFontConfig's default
  // oversampling applies since we don't override it) and make it the default everywhere,
  // including the SDK's own F3/console/F7 overlays.
  const float font_size = 18.0f * float(REXCVAR_GET(ui_scale));
  ImFont* font = nullptr;
#ifdef _WIN32
  font = atlas->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", font_size);
#else
  // No single well-known path across distros; try common ones in order and keep the first that
  // exists. Falls through to the SDK's built-in ProggyTiny font if none of these are installed.
  static constexpr const char* kLinuxFontCandidates[] = {
      "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
      "/usr/share/fonts/dejavu/DejaVuSans.ttf",
      "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
      "/usr/share/fonts/liberation/LiberationSans-Regular.ttf",
      "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
  };
  for (const char* path : kLinuxFontCandidates) {
    if (!std::filesystem::exists(path)) continue;
    font = atlas->AddFontFromFileTTF(path, font_size);
    if (font) break;
  }
#endif
  if (font) ImGui::GetIO().FontDefault = font;
}

void GiantsrecompApp::OnConfigureStyle(ImGuiStyle& imgui_style, rex::ui::Style& ui_style) {
  (void)ui_style;
  // Replace the SDK's green terminal-console theme with ImGui's normal dark theme, plus a
  // light blue accent so it still has some identity.
  ImGui::StyleColorsDark(&imgui_style);
  imgui_style.WindowRounding = 4.0f;
  imgui_style.FrameRounding = 3.0f;
  imgui_style.Colors[ImGuiCol_Button] = ImVec4(0.20f, 0.45f, 0.80f, 0.75f);
  imgui_style.Colors[ImGuiCol_ButtonHovered] = ImVec4(0.26f, 0.55f, 0.90f, 0.90f);
  imgui_style.Colors[ImGuiCol_ButtonActive] = ImVec4(0.16f, 0.38f, 0.70f, 1.00f);
  imgui_style.Colors[ImGuiCol_Header] = ImVec4(0.20f, 0.45f, 0.80f, 0.55f);
  imgui_style.Colors[ImGuiCol_HeaderHovered] = ImVec4(0.26f, 0.55f, 0.90f, 0.70f);
  imgui_style.Colors[ImGuiCol_HeaderActive] = ImVec4(0.16f, 0.38f, 0.70f, 0.85f);
  imgui_style.Colors[ImGuiCol_TitleBgActive] = ImVec4(0.16f, 0.38f, 0.70f, 1.00f);
  imgui_style.ScaleAllSizes(float(REXCVAR_GET(ui_scale)));
}

void GiantsrecompApp::OnCreateDialogs(rex::ui::ImGuiDrawer* drawer) {
  // Settings live in the game's own Settings menu, so the SDK's F4 overlay is off.
  rex::ui::UnregisterBind("bind_settings");
  // Figures are managed in the pause menu; only the warning that a figure file could not be saved stays.
  // Never freed, like the portals: destroying it during static destruction would touch a drawer that is gone.
  new skylanders::SaveErrorBanner(drawer);
}

void GiantsrecompApp::OnConfigurePaths(rex::PathConfig& paths) {
  // game_data_root is read from the cvar registry before the config file loads (see
  // ReXApp::SetupEnvironment), so --game_data_root can't be set via giantsrecomp.toml the way
  // portal_mode etc. can. Defaulting to "rom" (relative to the working directory, matching every
  // documented way of running this game) means most users need neither the flag nor a config
  // entry for it.
  if (paths.game_data_root.empty()) paths.game_data_root = "rom";
  game_data_root_ = paths.game_data_root;
  giantsrecomp::game_ui::Install(paths.config_path);
}

void GiantsrecompApp::OnPostLoadXexImage() {
  // The game's own stick deadzone (0.25 per axis, read by sub_821D2CE0/sub_821D2DC8) snaps
  // diagonals; the SDK's stick_deadzone replaces it. No script writes these (INPUT2 watch).
  uint8_t* base = rex::system::kernel_state()->memory()->virtual_membase();
  rex::memory::store_and_swap<float>(base + 0x82656630, 0.0f);
  rex::memory::store_and_swap<float>(base + 0x82656634, 0.0f);
}

void GiantsrecompApp::OnPostInitLogging() {
  // ReXApp reports a missing --game_data_root itself when it builds the runtime.
  if (game_data_root_.empty()) return;
  const auto xex = game_data_root_ / "default.xex";
  // Utf8() and wide messages, not path::string(): that throws for characters outside the ANSI
  // code page, and this runs on every startup.
  REXLOG_INFO("Checking {} against the pinned SHA-256", giantsrecomp::Utf8(xex));
  const auto result = giantsrecomp::VerifyXex(xex, GIANTSRECOMP_XEX_SHA256);
  const auto problem = giantsrecomp::DescribeXexProblem(xex, result, GIANTSRECOMP_XEX_SHA256);
  if (problem.empty()) {
    REXLOG_INFO("default.xex verified");
    return;
  }
  Fatal(problem);
}

void GiantsrecompApp::Fatal(const std::string& message) {
  REXLOG_ERROR("{}", message);
#ifdef _WIN32
  // message is UTF-8; std::filesystem::path(std::string) assumes the ANSI code page on Windows
  // and mangles anything outside it, so go through the char8_t overload instead (see Utf8()'s
  // own comment for why path::string() has the same trap in the other direction).
  const std::u8string u8(reinterpret_cast<const char8_t*>(message.data()), message.size());
  const auto wide = std::filesystem::path(u8).wstring();
  MessageBoxW(nullptr, wide.c_str(), L"GiantsRecomp", MB_OK | MB_ICONERROR);
#endif
  std::exit(2);
}

// Called once per host-rendered overlay frame (see OnPostSetup's comment above), which is a
// different, faster-or-slower clock than the guest's. So rather than counting these calls, each
// one just samples the SDK's presented-guest-frame counter and computes guest FPS from how much
// *that* advanced over the window -- the call frequency of this function doesn't matter.
rex::ui::FrameStats GiantsrecompApp::ComputeFrameStats() {
  const auto now = std::chrono::steady_clock::now();
  uint64_t guest_frame_count = 0;
  if (auto* graphics_system = runtime() ? runtime()->graphics_system() : nullptr) {
    guest_frame_count = graphics_system->guest_frame_count();
  }

  if (last_frame_stats_time_) {
    double elapsed_seconds = std::chrono::duration<double>(now - *last_frame_stats_time_).count();
    if (elapsed_seconds >= kFpsRefreshIntervalSeconds) {
      uint64_t delta_frames = guest_frame_count - last_guest_frame_count_;
      // Guard against a zero (or negative/wrapped) delta: with the overlay open but the guest
      // stalled/paused/loading, no new frames were presented in this window, so leave the
      // cached values as-is rather than dividing by a frame count of zero.
      if (delta_frames > 0 && guest_frame_count > last_guest_frame_count_) {
        cached_fps_ = double(delta_frames) / elapsed_seconds;
        cached_frame_time_ms_ = (elapsed_seconds / double(delta_frames)) * 1000.0;
      }
      last_guest_frame_count_ = guest_frame_count;
      last_frame_stats_time_ = now;
    }
  } else {
    last_guest_frame_count_ = guest_frame_count;
    last_frame_stats_time_ = now;
  }

  rex::ui::FrameStats stats;
  stats.fps = cached_fps_;
  stats.frame_time_ms = cached_frame_time_ms_;
  stats.frame_count = guest_frame_count;
  return stats;
}
