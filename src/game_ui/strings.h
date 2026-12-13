// Text for our menu items. The game's string table is per language; ours is kept here, keyed so
// more languages can be added next to English.

#pragma once

namespace giantsrecomp::game_ui {

enum class TextId { kSkipIntro, kPerfOverlay };

inline const char16_t* Text(TextId id) {
  switch (id) {
    case TextId::kSkipIntro: return u"Skip intro movies";
    case TextId::kPerfOverlay: return u"Show performance";
  }
  return u"";
}

}  // namespace giantsrecomp::game_ui
