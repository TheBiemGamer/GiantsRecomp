// Native items inside the game's own script menus.

#pragma once

#include <filesystem>

namespace giantsrecomp::game_ui {

// config_path: the giantsrecomp.toml that settings changed in the menus are saved to.
void Install(const std::filesystem::path& config_path);

}  // namespace giantsrecomp::game_ui
