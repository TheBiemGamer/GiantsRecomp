#pragma once

namespace giantsrecomp {

// Resolves the `language` cvar (a name, or a raw numeric Xbox 360 language ID) and applies it to
// the `user_language` cvar that XGetLanguage/ExGetXConfigSetting read. Call once at startup,
// before the game can query either.
void ApplyLanguageSetting();

// Whether Spanish means the disc's Latin American set (language = spanish_latam, or a raw
// user_language 5) instead of Spain's. Valid after ApplyLanguageSetting.
bool LatinAmericanSpanish();

// Whether the language is Dutch or a Nordic one, which the game takes from English plus the
// console's country, in its European set only. Valid after ApplyLanguageSetting.
bool CountryLanguage();

}  // namespace giantsrecomp
