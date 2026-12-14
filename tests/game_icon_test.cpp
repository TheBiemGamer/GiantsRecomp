#include "app/game_icon.h"

#include <cstdio>

using giantsrecomp::CutLogo;
using giantsrecomp::IconImage;

static int g_failures = 0;
#define CHECK(cond)                                                        \
  do {                                                                     \
    if (!(cond)) {                                                         \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
      ++g_failures;                                                        \
    }                                                                      \
  } while (0)

static const uint8_t* At(const IconImage& icon, int x, int y) {
  return &icon.rgba[(size_t(y) * icon.side + x) * 4];
}

int main() {
  // A 40x30 sky with a 20x14 logo at (10, 8): a dark outline around an orange inside.
  const int w = 40, h = 30;
  std::vector<uint8_t> picture(size_t(w) * h * 4);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const bool logo = x >= 10 && x < 30 && y >= 8 && y < 22;
      const bool edge = logo && (x == 10 || x == 29 || y == 8 || y == 21);
      uint8_t* p = &picture[(size_t(y) * w + x) * 4];
      const uint8_t sky[] = {150, 200, 255}, line[] = {10, 20, 60}, inside[] = {255, 140, 0};
      const uint8_t* c = edge ? line : logo ? inside : sky;
      p[0] = c[0], p[1] = c[1], p[2] = c[2], p[3] = 255;
    }

  // Same size as the logo's square: centred, 3 rows of transparency above and below.
  IconImage icon = CutLogo(picture, w, h, 20);
  CHECK(icon.side == 20 && icon.rgba.size() == 20 * 20 * 4);
  CHECK(At(icon, 0, 0)[3] == 0 && At(icon, 10, 2)[3] == 0 && At(icon, 10, 17)[3] == 0);
  CHECK(At(icon, 0, 3)[3] == 255 && At(icon, 0, 3)[2] == 60);
  CHECK(At(icon, 10, 10)[3] == 255 && At(icon, 10, 10)[0] == 255 && At(icon, 10, 10)[1] == 140);

  // Half size: the row that is half logo, half nothing is half transparent, not darkened.
  icon = CutLogo(picture, w, h, 10);
  CHECK(icon.side == 10 && At(icon, 5, 0)[3] == 0);
  CHECK(At(icon, 5, 1)[3] > 100 && At(icon, 5, 1)[3] < 150 && At(icon, 5, 1)[2] == 60);
  CHECK(At(icon, 5, 5)[3] == 255);

  // No outline: everything is background, so no icon.
  std::vector<uint8_t> sky(size_t(w) * h * 4, 200);
  CHECK(CutLogo(sky, w, h, 16).rgba.empty());
  CHECK(CutLogo(picture, w, h, 0).rgba.empty());

  const uint8_t junk[0x2000] = {'P', 'I', 'R', 'S'};
  CHECK(giantsrecomp::ReadStfsFile(junk, "nxeslot.jpg").empty());
  CHECK(giantsrecomp::LoadDiscLogo("/no/such/nxeart", 32).rgba.empty());

  if (g_failures == 0) std::printf("game_icon: all checks passed\n");
  return g_failures == 0 ? 0 : 1;
}
