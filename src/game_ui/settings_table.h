// The settings our pages in the game's Settings tiles show. The launcher reads this file at build
// time (launcher/build.rs) to show the same list, so keep the entries in this shape.

#pragma once

#include <cstddef>
#include <span>

namespace giantsrecomp::game_ui::settings_table {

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

// The four tiles of the game's Settings page. General and Audio pages start with the game's own rows.
enum class Group { kGeneral, kAudio, kControls, kGraphics };
inline constexpr size_t kGroups = 4;

struct Setting {
  Group group;
  const char16_t* label;
  const char* cvar;  // kButtonLayout stands for the 14 pad_bind_* cvars
  std::span<const Choice> choices;
  bool restart;  // saved now, used after a restart; the cvar keeps its value until then
};
inline constexpr const char* kButtonLayout = "button_layout";
inline constexpr Choice kLayout[] = {{u"Standard", "standard"}, {u"Swap A-B", "swap"}, {u"Custom", "custom"}};
inline const Setting kSettings[] = {
    {Group::kGeneral, u"Language (restart)", "language", kLanguage, true},
    {Group::kGeneral, u"Skip intro movies", "skip_intro", kOnOff, false},
    {Group::kGeneral, u"Skip opening movie", "skip_opening_movie", kOnOff, false},
    {Group::kGeneral, u"Faster startup", "fast_boot", kOnOff, false},
    {Group::kGeneral, u"Faster loading screens", "fast_loading_screens", kOnOff, false},
    {Group::kGeneral, u"Nightmare from start", "nightmare_from_start", kOnOff, false},
    {Group::kGeneral, u"Fix speed at high FPS", "game_step_floor_fix", kOnOff, false},
    {Group::kGeneral, u"Fix motion at high FPS", "frame_rate_motion_fix", kOnOff, false},
    {Group::kGeneral, u"Smooth 30 Hz logic (experimental)", "logic_30hz_interp", kOnOff, false},
    {Group::kAudio, u"Surround", "audio_channels", kSurround, false},
    {Group::kAudio, u"Portal", "portal_mode", kPortalMode, false},
    {Group::kAudio, u"Portal sound", "portal_audio", kPortalSound, false},
    {Group::kAudio, u"Portal volume", "portal_speaker_volume", kVolume, false},
    {Group::kControls, u"Button layout", kButtonLayout, kLayout, false},
    {Group::kControls, u"Rumble", "rumble_strength", kPercent, false},
    {Group::kControls, u"Stick deadzone", "stick_deadzone", kDeadzone, false},
    {Group::kControls, u"Button icons", "button_prompts", kButtonIcons, false},
    {Group::kControls, u"Movie skip button", "movie_skip_button", kSkipButton, false},
    {Group::kControls, u"A skips story movies", "movie_skip_with_a", kOnOff, false},
    {Group::kControls, u"Skip any cutscene", "cutscene_skip_always", kOnOff, false},
    {Group::kControls, u"Keyboard as controller", "mnk_mode", kOnOff, false},
    {Group::kGraphics, u"Render scale (restart)", "resolution_scale", kScale, true},
    {Group::kGraphics, u"3D res. (restart)", "scene_resolution", kScene, true},
    {Group::kGraphics, u"FPS limit", "frame_rate_limit", kFps, false},
    {Group::kGraphics, u"Window size", "resolution", kWindowSize, false},
    {Group::kGraphics, u"Full screen", "fullscreen", kOnOff, false},
    {Group::kGraphics, u"VSync", "vsync", kOnOff, false},
    {Group::kGraphics, u"Fit picture to window", "present_use_actual_aspect", kOnOff, false},
    {Group::kGraphics, u"Show performance", "perf_overlay", kOnOff, false},
    {Group::kGraphics, u"Filtering", "anisotropic_override", kAniso, false},
    {Group::kGraphics, u"Glow strength", "bloom_strength", kBloom, false},
    {Group::kGraphics, u"Wide view", "ultrawide_fov", kOnOff, false},
    {Group::kGraphics, u"Wide HUD", "ultrawide_hud", kOnOff, false},
    {Group::kGraphics, u"Colour", "color_grade", kColour, false},
    {Group::kGraphics, u"Ambient occlusion (experimental)", "ambient_occlusion", kOnOff, false},
};

}  // namespace giantsrecomp::game_ui::settings_table
