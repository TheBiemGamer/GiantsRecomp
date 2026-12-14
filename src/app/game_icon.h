// The game's logo as an icon, cut from the player's own disc. No game art is in the repository.

#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string_view>
#include <vector>

namespace giantsrecomp {

struct IconImage {
  int side = 0;
  // side * side pixels, R G B A, rows from the top.
  std::vector<uint8_t> rgba;
};

// One file of an STFS package (PIRS, LIVE or CON), or empty if the package doesn't have it.
std::vector<uint8_t> ReadStfsFile(std::span<const uint8_t> package, std::string_view name);

// Makes the background around the picture's logo transparent, crops to the logo, centres it in a
// square and scales that to side pixels. The logo must have a dark outline. Empty on failure.
IconImage CutLogo(std::span<const uint8_t> rgba, int width, int height, int side);

// The logo from the disc's NXE dashboard tile (nxeslot.jpg in the nxeart package). Empty if the
// file is missing or can't be read.
IconImage LoadDiscLogo(const std::filesystem::path& nxeart, int side);

}  // namespace giantsrecomp
