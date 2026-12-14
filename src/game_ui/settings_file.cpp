#include "game_ui/settings_file.h"

#include <fstream>
#include <sstream>
#include <system_error>

namespace giantsrecomp::game_ui {

std::string WithSetting(std::string text, std::string_view category, std::string_view key, std::string_view value) {
  const std::string quoted_header = "[\"" + std::string(category) + "\"]";
  const std::string bare_header = "[" + std::string(category) + "]";
  size_t header_end = std::string::npos;
  for (size_t pos = 0; pos < text.size();) {
    size_t eol = text.find('\n', pos);
    if (eol == std::string::npos) eol = text.size();
    const size_t start = text.find_first_not_of(" \t", pos);
    if (start < eol) {
      const std::string_view line(text.data() + start, eol - start);
      if (line.starts_with(key)) {
        const size_t eq = line.find_first_not_of(" \t", key.size());
        if (eq != std::string_view::npos && line[eq] == '=') {
          // The cvar loader flattens tables, so the key is replaced wherever it is.
          const size_t vstart = text.find_first_not_of(" \t", start + eq + 1);
          if (vstart >= eol) return text.insert(eol, " " + std::string(value));
          size_t vend = text.find_first_of(" \t#\r", vstart);
          if (const char q = text[vstart]; q == '"' || q == '\'') {
            vend = vstart + 1;
            while (vend < eol && text[vend] != q) vend += (q == '"' && text[vend] == '\\') ? 2 : 1;
            ++vend;
          }
          if (vend == std::string::npos || vend > eol) vend = eol;
          return text.replace(vstart, vend - vstart, value);
        }
      }
      const std::string_view trimmed = line.substr(0, line.find_last_not_of(" \t\r") + 1);
      if (trimmed == quoted_header || trimmed == bare_header) header_end = eol;
    }
    pos = eol + 1;
  }
  const std::string entry = std::string(key) + " = " + std::string(value);
  if (header_end != std::string::npos) {
    return text.insert(header_end < text.size() ? header_end + 1 : header_end,
                       header_end < text.size() ? entry + "\n" : "\n" + entry + "\n");
  }
  if (!text.empty() && text.back() != '\n') text += '\n';
  if (!text.empty()) text += '\n';
  return text + quoted_header + "\n" + entry + "\n";
}

bool SaveSetting(const std::filesystem::path& path, std::string_view category, std::string_view key,
                 std::string_view value) {
  std::string text;
  if (std::ifstream in{path, std::ios::binary}) {
    std::stringstream ss;
    ss << in.rdbuf();
    text = ss.str();
  }
  const std::filesystem::path tmp = path.string() + ".tmp";
  {
    std::ofstream out{tmp, std::ios::binary | std::ios::trunc};
    if (!(out << WithSetting(std::move(text), category, key, value))) return false;
  }
  std::error_code ec;
  std::filesystem::rename(tmp, path, ec);  // a crash mid-write leaves the old file intact
  return !ec;
}

}  // namespace giantsrecomp::game_ui
