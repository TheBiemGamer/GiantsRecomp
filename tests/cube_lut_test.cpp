#include "app/cube_lut.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using giantsrecomp::CubeLut;
using giantsrecomp::ParseCubeLut;

static int g_failures = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      ++g_failures;                                                        \
    }                                                                      \
  } while (0)

int main(int argc, char** argv) {
  CubeLut lut;
  std::string error;

  CHECK(ParseCubeLut("TITLE \"t\"\r\n# c\nLUT_3D_SIZE 2\nDOMAIN_MIN 0 0 0\nDOMAIN_MAX 1 1 1\n"
                     "0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n  1 1 1.5\n",
                     lut, error));
  CHECK(lut.size == 2 && lut.rgba8.size() == 32);
  CHECK(lut.rgba8[4] == 255 && lut.rgba8[5] == 0);   // entry 1 is red: red runs fastest
  CHECK(lut.rgba8[16 + 2] == 255);                   // entry 4 is blue
  CHECK(lut.rgba8[28] == 255 && lut.rgba8[31] == 255);  // 1.5 clamps to 1

  CHECK(!ParseCubeLut("LUT_3D_SIZE 2\n0 0 0\n", lut, error));
  CHECK(!ParseCubeLut("LUT_3D_SIZE 1\n0 0 0\n", lut, error));
  CHECK(!ParseCubeLut("LUT_1D_SIZE 4\n", lut, error));
  CHECK(!ParseCubeLut("LUT_3D_SIZE 2\nDOMAIN_MAX 2 2 2\n", lut, error));
  CHECK(!ParseCubeLut("LUT_3D_SIZE 2\n0 0 x\n", lut, error));

  // The shipped LUTs parse, and the neutral one is the identity.
  if (argc > 1) {
    for (const char* name : {"neutral", "vivid", "warm", "cool"}) {
      std::ifstream file(std::filesystem::path(argv[1]) / (std::string(name) + ".cube"));
      std::stringstream text;
      text << file.rdbuf();
      CHECK(ParseCubeLut(text.str(), lut, error) && lut.size == 32);
      if (std::string(name) == "neutral") {
        CHECK(lut.rgba8[(31 + 32 * 5) * 4 + 0] == 255 && lut.rgba8[(31 + 32 * 5) * 4 + 1] == 41);
      }
    }
  }

  if (g_failures) std::fprintf(stderr, "%d failure(s)\n", g_failures);
  return g_failures ? 1 : 0;
}
