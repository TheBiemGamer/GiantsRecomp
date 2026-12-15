// giantsrecomp_icon <rom/nxeart> <out.ico> <out.rc>: the exe's icon from the player's disc, made at
// build time. Always writes the .rc; it names the .ico only when the disc's logo could be read, so
// without a disc the exe keeps the default icon.

#include <cstdio>
#include <fstream>
#include <string>

#include "app/game_icon.h"

namespace {

void Put16(std::string& s, uint16_t v) { s += char(v & 0xFF), s += char(v >> 8); }
void Put32(std::string& s, uint32_t v) { Put16(s, uint16_t(v)), Put16(s, uint16_t(v >> 16)); }

// One .ico image: a 32-bit DIB (BGRA, rows from the bottom) and an all-zero AND mask.
std::string Dib(const giantsrecomp::IconImage& icon) {
  const int n = icon.side;
  const uint32_t mask_row = (uint32_t(n) + 31) / 32 * 4;
  std::string s;
  Put32(s, 40), Put32(s, n), Put32(s, uint32_t(n) * 2), Put16(s, 1), Put16(s, 32);
  Put32(s, 0), Put32(s, uint32_t(n) * n * 4 + mask_row * n);
  for (int i = 0; i < 4; ++i) Put32(s, 0);
  for (int y = n - 1; y >= 0; --y)
    for (int x = 0; x < n; ++x) {
      const uint8_t* p = &icon.rgba[(size_t(y) * n + x) * 4];
      s += char(p[2]), s += char(p[1]), s += char(p[0]), s += char(p[3]);
    }
  s.append(size_t(mask_row) * n, '\0');
  return s;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 4) {
    std::fprintf(stderr, "usage: giantsrecomp_icon <rom/nxeart> <out.ico> <out.rc>\n");
    return 2;
  }
  std::string images[4], dir;
  const int sides[4] = {256, 48, 32, 16};
  bool ok = true;
  for (int i = 0; i < 4 && ok; ++i) {
    const giantsrecomp::IconImage icon = giantsrecomp::LoadDiscLogo(argv[1], sides[i]);
    ok = !icon.rgba.empty();
    if (ok) images[i] = Dib(icon);
  }
  std::string rc = "// No game icon: the disc's nxeart package is missing or unreadable.\n";
  if (ok) {
    Put16(dir, 0), Put16(dir, 1), Put16(dir, 4);
    uint32_t offset = 6 + 16 * 4;
    for (int i = 0; i < 4; ++i) {
      dir += char(sides[i] & 0xFF), dir += char(sides[i] & 0xFF), dir += '\0', dir += '\0';
      Put16(dir, 1), Put16(dir, 32), Put32(dir, uint32_t(images[i].size())), Put32(dir, offset);
      offset += uint32_t(images[i].size());
    }
    std::ofstream ico(argv[2], std::ios::binary);
    ico << dir;
    for (const std::string& image : images) ico << image;
    if (!ico) return 1;
    rc = "1 ICON \"" + std::filesystem::path(argv[2]).generic_string() + "\"\n";
  }
  std::printf("game icon: %s\n", ok ? "the logo from the disc's dashboard tile" : "none (no disc logo)");
  std::ofstream(argv[3]) << rc;
  return 0;
}
