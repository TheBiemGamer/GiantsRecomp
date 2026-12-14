#include "app/game_icon.h"

#include <algorithm>
#include <fstream>
#include <iterator>

// Static, so it doesn't clash with the SDK's own PNG-only copy of stb_image.
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#include <stb_image.h>
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace giantsrecomp {
namespace {

uint32_t U32BE(std::span<const uint8_t> d, size_t o) {
  return uint32_t(d[o]) << 24 | uint32_t(d[o + 1]) << 16 | uint32_t(d[o + 2]) << 8 | d[o + 3];
}

uint32_t U24LE(std::span<const uint8_t> d, size_t o) {
  return d[o] | uint32_t(d[o + 1]) << 8 | uint32_t(d[o + 2]) << 16;
}

}  // namespace

std::vector<uint8_t> ReadStfsFile(std::span<const uint8_t> d, std::string_view name) {
  if (d.size() < 0x1000) return {};
  const std::string_view magic(reinterpret_cast<const char*>(d.data()), 4);
  if (magic != "PIRS" && magic != "LIVE" && magic != "CON ") return {};
  const uint64_t first_block = (uint64_t(U32BE(d, 0x340)) + 0xFFF) & ~uint64_t(0xFFF);
  const uint32_t table_blocks = d[0x37C] | uint32_t(d[0x37D]) << 8;
  const uint32_t table_first = U24LE(d, 0x37E);
  // A hash block follows every 170 data blocks (and every 170^2): one per level in a package that
  // was read-only from the start (block separation bit 0), else two.
  const uint64_t tables = (d[0x37B] & 1) ? 1 : 2;
  auto offset_of = [&](uint64_t block) {
    uint64_t hashes = (block / 170 + 1) * tables;
    if (block >= 170) {
      hashes += (block / 28900 + 1) * tables;
      if (block >= 28900) hashes += tables;
    }
    return first_block + (block + hashes) * 0x1000;
  };
  for (uint32_t b = 0; b < table_blocks; ++b) {
    const uint64_t table = offset_of(table_first + b);
    for (uint64_t e = table; e < table + 0x1000 && e + 0x40 <= d.size(); e += 0x40) {
      const size_t len = d[e + 0x28] & 0x3F;
      if (len == 0 || std::string_view(reinterpret_cast<const char*>(&d[e]), len) != name) continue;
      const uint32_t size = U32BE(d, e + 0x34);
      std::vector<uint8_t> out;
      out.reserve(size);
      for (uint64_t block = U24LE(d, e + 0x2F); out.size() < size; ++block) {
        const uint64_t at = offset_of(block);
        const size_t n = std::min<size_t>(0x1000, size - out.size());
        if (at + n > d.size()) return {};
        out.insert(out.end(), d.begin() + at, d.begin() + at + n);
      }
      return out;
    }
  }
  return {};
}

IconImage CutLogo(std::span<const uint8_t> rgba, int width, int height, int side) {
  if (width <= 0 || height <= 0 || side <= 0 || rgba.size() < size_t(width) * height * 4) return {};
  auto dark = [&](size_t i) {
    return (rgba[i * 4] * 299 + rgba[i * 4 + 1] * 587 + rgba[i * 4 + 2] * 114) / 1000 < 50;
  };
  // Background: everything reachable from the picture's edge without crossing the dark outline.
  std::vector<uint8_t> background(size_t(width) * height, 0);
  std::vector<size_t> todo;
  auto visit = [&](int x, int y) {
    const size_t i = size_t(y) * width + x;
    if (background[i] || dark(i)) return;
    background[i] = 1;
    todo.push_back(i);
  };
  for (int x = 0; x < width; ++x) visit(x, 0), visit(x, height - 1);
  for (int y = 0; y < height; ++y) visit(0, y), visit(width - 1, y);
  while (!todo.empty()) {
    const size_t i = todo.back();
    todo.pop_back();
    const int x = int(i % width), y = int(i / width);
    if (x > 0) visit(x - 1, y);
    if (x + 1 < width) visit(x + 1, y);
    if (y > 0) visit(x, y - 1);
    if (y + 1 < height) visit(x, y + 1);
  }

  int x0 = width, y0 = height, x1 = -1, y1 = -1;
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x)
      if (!background[size_t(y) * width + x])
        x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
  if (x1 < 0) return {};

  // The logo centred in a square of `square` pixels, box-filtered down to `side`.
  const int square = std::max(x1 - x0 + 1, y1 - y0 + 1);
  const int left = x0 - (square - (x1 - x0 + 1)) / 2;
  const int top = y0 - (square - (y1 - y0 + 1)) / 2;
  IconImage icon{side, std::vector<uint8_t>(size_t(side) * side * 4, 0)};
  for (int dy = 0; dy < side; ++dy) {
    const int sy0 = int(int64_t(dy) * square / side);
    const int sy1 = std::max(sy0 + 1, int(int64_t(dy + 1) * square / side));
    for (int dx = 0; dx < side; ++dx) {
      const int sx0 = int(int64_t(dx) * square / side);
      const int sx1 = std::max(sx0 + 1, int(int64_t(dx + 1) * square / side));
      uint64_t sum[3] = {}, alpha = 0, count = 0;
      for (int sy = sy0; sy < sy1; ++sy) {
        for (int sx = sx0; sx < sx1; ++sx, ++count) {
          const int x = left + sx, y = top + sy;
          if (x < x0 || x > x1 || y < y0 || y > y1 || background[size_t(y) * width + x]) continue;
          const size_t i = (size_t(y) * width + x) * 4;
          for (int c = 0; c < 3; ++c) sum[c] += rgba[i + c];
          ++alpha;
        }
      }
      if (alpha == 0) continue;
      uint8_t* out = &icon.rgba[(size_t(dy) * side + dx) * 4];
      for (int c = 0; c < 3; ++c) out[c] = uint8_t(sum[c] / alpha);
      out[3] = uint8_t(alpha * 255 / count);
    }
  }
  return icon;
}

IconImage LoadDiscLogo(const std::filesystem::path& nxeart, int side) {
  std::ifstream file(nxeart, std::ios::binary);
  if (!file) return {};
  const std::vector<uint8_t> package{std::istreambuf_iterator<char>(file), {}};
  const std::vector<uint8_t> jpg = ReadStfsFile(package, "nxeslot.jpg");
  if (jpg.empty()) return {};
  int width = 0, height = 0, channels = 0;
  stbi_uc* pixels = stbi_load_from_memory(jpg.data(), int(jpg.size()), &width, &height, &channels, 4);
  if (!pixels) return {};
  IconImage icon = CutLogo({pixels, size_t(width) * height * 4}, width, height, side);
  stbi_image_free(pixels);
  return icon;
}

}  // namespace giantsrecomp
