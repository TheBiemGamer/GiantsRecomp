// Reads the .cube 3D colour lookup format (Adobe/Resolve) that colour grading takes.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace giantsrecomp {

struct CubeLut {
  uint32_t size = 0;
  // size^3 texels, red changing fastest, then green, then blue.
  std::vector<uint8_t> rgba8;
};

// Parses the text of a .cube file (LUT_3D_SIZE 2 to 64, domain 0 to 1). Returns false with a
// reason in error on a malformed file.
bool ParseCubeLut(std::string_view text, CubeLut& out, std::string& error);

}  // namespace giantsrecomp
