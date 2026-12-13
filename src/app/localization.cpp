// Language ids from tsapZ/GiantsRecomp (MIT, Copyright (c) 2026 GiantsRecomp contributors).
#include "app/localization.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <string>
#include <unordered_map>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/system/xcontent.h>

// Defined in the SDK (xam_user.cpp); both XGetLanguage and ExGetXConfigSetting read this.
REXCVAR_DECLARE(uint32_t, user_language);
// The console's country (xam_locale.cpp), read by XGetCountry.
REXCVAR_DECLARE(uint32_t, user_country);

REXCVAR_DEFINE_STRING(language, "english", "Game",
                      "Game text and voice language: english, french, german, italian, spanish "
                      "(Spain), spanish_latam (Latin America), portuguese, dutch, swedish, "
                      "norwegian, danish or finnish. A raw Xbox 360 language ID (a number) also works.");

namespace giantsrecomp {

namespace {

bool g_latin_american_spanish = false;
bool g_country_language = false;

std::string Lower(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

}  // namespace

void ApplyLanguageSetting() {
  using rex::system::XLanguage;
  // A direct user_language setting wins over language.
  if (rex::cvar::HasNonDefaultValue("user_language")) {
    g_latin_american_spanish = REXCVAR_GET(user_language) == uint32_t(XLanguage::kSpanish);
    REXLOG_INFO("Language: user_language already set directly ({}); leaving it alone",
               REXCVAR_GET(user_language));
    return;
  }

  // The XLanguage ids whose text and voices this disc carries. German, Italian and Spain's Spanish
  // need the region hook (src/hooks/language_region_hook.cpp).
  static const std::unordered_map<std::string, XLanguage> kNames = {
      {"english", XLanguage::kEnglish},  {"german", XLanguage::kGerman},
      {"french", XLanguage::kFrench},    {"spanish", XLanguage::kSpanish},
      {"spanish_latam", XLanguage::kSpanish}, {"italian", XLanguage::kItalian},
      {"portuguese", XLanguage::kPortuguese},
  };
  // sub_8217F2D8 never maps an XLanguage to these: in its European set it picks them from English
  // plus the console's country (XC_COUNTRY ids), so the SDK's kDutch/kSwedish/kNorwegian don't work.
  static const std::unordered_map<std::string, uint32_t> kCountryLanguages = {
      {"dutch", 74u}, {"swedish", 90u}, {"norwegian", 75u}, {"danish", 25u}, {"finnish", 32u},
  };

  const std::string setting = Lower(REXCVAR_GET(language));
  if (auto it = kNames.find(setting); it != kNames.end()) {
    g_latin_american_spanish = setting == "spanish_latam";
    REXCVAR_SET(user_language, uint32_t(it->second));
    REXLOG_INFO("Language: {} (id {})", setting, uint32_t(it->second));
    return;
  }
  if (auto it = kCountryLanguages.find(setting); it != kCountryLanguages.end()) {
    g_country_language = true;
    REXCVAR_SET(user_language, uint32_t(XLanguage::kEnglish));
    if (!rex::cvar::HasNonDefaultValue("user_country")) {
      REXCVAR_SET(user_country, it->second);
    }
    REXLOG_INFO("Language: {} (English with country {})", setting, REXCVAR_GET(user_country));
    return;
  }

  uint32_t numeric_id = 0;
  auto [ptr, ec] = std::from_chars(setting.data(), setting.data() + setting.size(), numeric_id);
  if (ec == std::errc() && ptr == setting.data() + setting.size()) {
    g_latin_american_spanish = numeric_id == uint32_t(XLanguage::kSpanish);
    REXCVAR_SET(user_language, numeric_id);
    REXLOG_INFO("Language: raw id {}", numeric_id);
    return;
  }

  REXLOG_WARN("Language: '{}' is not a known name or a number; using English", setting);
  REXCVAR_SET(user_language, uint32_t(XLanguage::kEnglish));
}

bool LatinAmericanSpanish() { return g_latin_american_spanish; }
bool CountryLanguage() { return g_country_language; }

}  // namespace giantsrecomp
