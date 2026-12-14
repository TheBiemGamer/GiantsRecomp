// Native items inside the game's own script menus.

#pragma once

#include <filesystem>

namespace giantsrecomp::game_ui {

// config_path: the giantsrecomp.toml that settings changed in the menus are saved to.
void Install(const std::filesystem::path& config_path);

// Once per presented frame: keeps the font's button glyphs in the style `button_prompts` asks for.
void ButtonGlyphsOnFrame();

}  // namespace giantsrecomp::game_ui
