#include "app/cube_lut.h"

#include <charconv>
#include <cmath>
#include <sstream>

namespace giantsrecomp {

bool ParseCubeLut(std::string_view text, CubeLut& out, std::string& error) {
  out = {};
  size_t expected = 0;
  std::vector<float> values;
  while (!text.empty()) {
    size_t end = text.find('\n');
    std::string_view line = text.substr(0, end);
    text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
      line.remove_suffix(1);
    }
    while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.remove_prefix(1);
    if (line.empty() || line.front() == '#') continue;
    if (line.starts_with("TITLE")) continue;
    if (line.starts_with("LUT_3D_SIZE")) {
      int size = 0;
      std::string_view n = line.substr(11);
      while (!n.empty() && n.front() == ' ') n.remove_prefix(1);
      std::from_chars(n.data(), n.data() + n.size(), size);
      if (size < 2 || size > 64) {
        error = "LUT_3D_SIZE must be 2 to 64";
        return false;
      }
      out.size = uint32_t(size);
      expected = size_t(size) * size * size;
      continue;
    }
    if (line.starts_with("DOMAIN_MIN") || line.starts_with("DOMAIN_MAX")) {
      float a = -1, b = -1, c = -1;
      std::istringstream in{std::string(line.substr(10))};
      in >> a >> b >> c;
      const float want = line[8] == 'I' ? 0.0f : 1.0f;
      if (a != want || b != want || c != want) {
        error = "only DOMAIN_MIN 0 0 0 and DOMAIN_MAX 1 1 1 are supported";
        return false;
      }
      continue;
    }
    if (line.starts_with("LUT_1D_SIZE")) {
      error = "1D LUTs are not supported";
      return false;
    }
    float rgb[3];
    const char* p = line.data();
    const char* last = line.data() + line.size();
    for (float& v : rgb) {
      while (p < last && (*p == ' ' || *p == '\t')) ++p;
      auto r = std::from_chars(p, last, v);
      if (r.ec != std::errc()) {
        error = "unreadable line: " + std::string(line);
        return false;
      }
      p = r.ptr;
    }
    values.insert(values.end(), rgb, rgb + 3);
  }
  if (!expected || values.size() != expected * 3) {
    error = "expected LUT_3D_SIZE and size^3 colour lines";
    return false;
  }
  out.rgba8.resize(expected * 4);
  for (size_t i = 0; i < expected; ++i) {
    for (size_t c = 0; c < 3; ++c) {
      const float v = std::fmin(std::fmax(values[i * 3 + c], 0.0f), 1.0f);
      out.rgba8[i * 4 + c] = uint8_t(std::lround(v * 255.0f));
    }
    out.rgba8[i * 4 + 3] = 255;
  }
  return true;
}

}  // namespace giantsrecomp
