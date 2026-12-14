// The settings the game's PC Settings pages show. The launcher reads this file at build time
// (launcher/build.rs) to show the same list, so keep the entries in this shape.

#pragma once

#include <span>

namespace giantsrecomp::game_ui::settings_table {

enum class PageId { kTop, kDisplay, kGraphics, kControls, kButtons, kGame, kSound };

inline constexpr const char16_t* kPageText[] = {u"PC Settings", u"Display", u"Graphics", u"Controls",
                                         u"Buttons",     u"Game",    u"Sound and portal"};
struct Choice {
  const char16_t* text;
  const char* value;
};
inline constexpr Choice kOnOff[] = {{u"No", "false"}, {u"Yes", "true"}};  // shown with the game's own No/Yes
inline constexpr Choice kScale[] = {{u"1x", "1"}, {u"2x", "2"}, {u"3x", "3"}, {u"4x", "4"}};
inline constexpr Choice kFps[] = {{u"30", "0"},    {u"60", "60"},   {u"120", "120"},
                           {u"144", "144"}, {u"165", "165"}, {u"240", "240"}, {u"Off", "1000"}};  // 1000 never caps
inline constexpr Choice kAniso[] = {{u"Game", "-1"}, {u"Off", "0"}, {u"2x", "2"},
                             {u"4x", "3"},    {u"8x", "4"},  {u"16x", "5"}};
inline constexpr Choice kBloom[] = {{u"Off", "0"}, {u"0.5", "0.5"}, {u"1.0", "1"}, {u"1.5", "1.5"},
                             {u"2.0", "2"}, {u"2.5", "2.5"}, {u"3.0", "3"}};
inline constexpr Choice kButtonIcons[] = {{u"Auto", "auto"}, {u"Xbox", "xbox"}, {u"PlayStation", "playstation"},
                                   {u"Nintendo", "nintendo"}};
inline constexpr Choice kScene[] = {{u"Native", "native"}, {u"Console", "console"}};
inline constexpr Choice kColour[] = {{u"Off", "off"},   {u"Vivid", "vivid"},  {u"Warm", "warm"},
                              {u"Cool", "cool"}, {u"Custom", "custom"}};
inline constexpr Choice kSkipButton[] = {{u"Off", "off"}, {u"Start", "start"}, {u"A", "a"}, {u"Both", "start_or_a"}};
inline constexpr Choice kWindowSize[] = {{u"Auto", ""},
                                  {u"720p", "1280x720"},
                                  {u"1080p", "1920x1080"},
                                  {u"1440p", "2560x1440"},
                                  {u"4K", "3840x2160"}};
inline constexpr Choice kPercent[] = {{u"Off", "0"}, {u"25%", "25"}, {u"50%", "50"}, {u"75%", "75"}, {u"100%", "100"}};
// Three letters at most, so the value box stays narrow next to the long label.
inline constexpr Choice kVolume[] = {{u"Off", "0"}, {u"25", "0.25"}, {u"50", "0.5"}, {u"75", "0.75"}, {u"100", "1"}};
inline constexpr Choice kDeadzone[] = {{u"0%", "0"},     {u"5%", "0.05"},  {u"10%", "0.1"}, {u"15%", "0.15"},
                                {u"20%", "0.2"},  {u"25%", "0.25"}, {u"30%", "0.3"}};
inline constexpr Choice kPadButton[] = {{u"A", "a"},         {u"B", "b"},       {u"X", "x"},         {u"Y", "y"},
                                 {u"LB", "lb"},       {u"RB", "rb"},     {u"Back", "back"},   {u"Start", "start"},
                                 {u"LS", "ls"},       {u"RS", "rs"},     {u"Up", "up"},       {u"Down", "down"},
                                 {u"Left", "left"},   {u"Right", "right"}, {u"None", "none"}};
inline constexpr Choice kSurround[] = {{u"Auto", "auto"}, {u"Off", "stereo"}};
inline constexpr Choice kPortalMode[] = {{u"Both", "hybrid"}, {u"Virtual", "software"}, {u"Real", "usb"}, {u"Off", "none"}};
inline constexpr Choice kPortalSound[] = {{u"On", "auto"}, {u"Off", "off"}};
// Each language in its own name; the game's font has these letters for its own languages.
inline constexpr Choice kLanguage[] = {{u"English", "english"},    {u"Fran\u00e7ais", "french"},
                                {u"Deutsch", "german"},     {u"Italiano", "italian"},
                                {u"Espa\u00f1ol", "spanish"}, {u"Latino", "spanish_latam"},
                                {u"Portugu\u00eas", "portuguese"}, {u"Nederlands", "dutch"},
                                {u"Svenska", "swedish"},    {u"Norsk", "norwegian"},
                                {u"Dansk", "danish"},       {u"Suomi", "finnish"}};

// One row on one of our pages. A page shows at most 5 rows (more would run into the title or the prompt
// bar), so a longer page goes on over pages of 4 rows and a "More" link.
struct Setting {
  PageId page;
  const char16_t* label;
  const char* cvar;
  std::span<const Choice> choices;
  bool restart;  // saved now, used after a restart; the cvar keeps its value until then
};
// Full screen is a restart setting: its live change would resize the window from the guest thread.
inline const Setting kSettings[] = {
    {PageId::kDisplay, u"Render scale (restart)", "resolution_scale", kScale, true},
    {PageId::kDisplay, u"3D res. (restart)", "scene_resolution", kScene, true},
    {PageId::kDisplay, u"FPS limit (restart)", "frame_rate_limit", kFps, true},
    {PageId::kDisplay, u"Fit picture to window", "present_use_actual_aspect", kOnOff, false},
    {PageId::kDisplay, u"Show performance", "perf_overlay", kOnOff, false},
    {PageId::kDisplay, u"Window size (restart)", "resolution", kWindowSize, true},
    {PageId::kDisplay, u"Full screen (restart)", "fullscreen", kOnOff, true},
    {PageId::kDisplay, u"VSync", "vsync", kOnOff, false},
    {PageId::kGraphics, u"Filtering (restart)", "anisotropic_override", kAniso, true},
    {PageId::kGraphics, u"Glow strength", "bloom_strength", kBloom, false},
    {PageId::kGraphics, u"Wide view", "ultrawide_fov", kOnOff, false},
    {PageId::kGraphics, u"Wide HUD", "ultrawide_hud", kOnOff, false},
    {PageId::kGraphics, u"Colour", "color_grade", kColour, false},
    {PageId::kControls, u"Keyboard as controller", "mnk_mode", kOnOff, false},
    {PageId::kControls, u"Movie skip button", "movie_skip_button", kSkipButton, false},
    {PageId::kControls, u"A skips story movies", "movie_skip_with_a", kOnOff, false},
    {PageId::kControls, u"Skip any cutscene", "cutscene_skip_always", kOnOff, false},
    {PageId::kControls, u"Button icons", "button_prompts", kButtonIcons, false},
    {PageId::kControls, u"Rumble", "rumble_strength", kPercent, false},
    {PageId::kControls, u"Stick deadzone", "stick_deadzone", kDeadzone, false},
    {PageId::kButtons, u"A button", "pad_bind_a", kPadButton, false},
    {PageId::kButtons, u"B button", "pad_bind_b", kPadButton, false},
    {PageId::kButtons, u"X button", "pad_bind_x", kPadButton, false},
    {PageId::kButtons, u"Y button", "pad_bind_y", kPadButton, false},
    {PageId::kButtons, u"Left bumper", "pad_bind_lb", kPadButton, false},
    {PageId::kButtons, u"Right bumper", "pad_bind_rb", kPadButton, false},
    {PageId::kButtons, u"Back button", "pad_bind_back", kPadButton, false},
    {PageId::kButtons, u"Start button", "pad_bind_start", kPadButton, false},
    {PageId::kButtons, u"Left stick press", "pad_bind_ls", kPadButton, false},
    {PageId::kButtons, u"Right stick press", "pad_bind_rs", kPadButton, false},
    {PageId::kButtons, u"D-pad up", "pad_bind_up", kPadButton, false},
    {PageId::kButtons, u"D-pad down", "pad_bind_down", kPadButton, false},
    {PageId::kButtons, u"D-pad left", "pad_bind_left", kPadButton, false},
    {PageId::kButtons, u"D-pad right", "pad_bind_right", kPadButton, false},
    {PageId::kGame, u"Language (restart)", "language", kLanguage, true},
    {PageId::kGame, u"Skip intro movies", "skip_intro", kOnOff, false},
    {PageId::kGame, u"Skip opening movie", "skip_opening_movie", kOnOff, false},
    {PageId::kGame, u"Faster startup", "fast_boot", kOnOff, false},
    {PageId::kGame, u"Nightmare from start", "nightmare_from_start", kOnOff, false},
    {PageId::kGame, u"Fix speed at high FPS", "game_step_floor_fix", kOnOff, false},
    {PageId::kGame, u"Fix motion at high FPS", "frame_rate_motion_fix", kOnOff, false},
    {PageId::kSound, u"Surround (restart)", "audio_channels", kSurround, true},
    {PageId::kSound, u"Portal (restart)", "portal_mode", kPortalMode, true},
    {PageId::kSound, u"Portal sound (restart)", "portal_audio", kPortalSound, true},
    {PageId::kSound, u"Portal volume (restart)", "portal_speaker_volume", kVolume, true},
};

}  // namespace giantsrecomp::game_ui::settings_table
