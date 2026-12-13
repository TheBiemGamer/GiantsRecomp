// Saves one setting changed in the game's menus to giantsrecomp.toml.

#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace giantsrecomp::game_ui {

// Returns the settings file text with `key = value` set in table [category]. Other lines,
// comments included, stay as they are.
std::string WithSetting(std::string text, std::string_view category, std::string_view key, std::string_view value);

// Writes one setting to the file. rex::cvar::SaveConfig is not used: it would also save every
// command-line override (--harness_exit, --audio_mute, ...) and drop the file's comments.
bool SaveSetting(const std::filesystem::path& path, std::string_view category, std::string_view key,
                 std::string_view value);

}  // namespace giantsrecomp::game_ui
