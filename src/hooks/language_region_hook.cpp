// Copyright (c) 2026 GiantsRecomp contributors (tsapZ/GiantsRecomp, MIT); adapted for this tree.
//
// Lets the game use the European text packs that are on this NA disc. The game picks its language
// set by console region: sub_8217F2D8 calls XGetGameRegion and for 0x201 or 0x2FE-0x2FF allows the
// European languages (game mask 0x006243F0), else the North American ones (0x00080141). A language
// outside the set becomes English. The SDK returns region 0xFFFF, so German came out English. This
// midasm hook at 0x8217F350 (the compare of that result) reports Europe when the chosen language is
// only in the European set, or is Spain's Spanish (the NA set's Spanish is Latin American).

#include <cstdint>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc/context.h>
#include <rex/system/xcontent.h>

#include "app/localization.h"

REXCVAR_DECLARE(uint32_t, user_language);

void GameRegionForLanguage(PPCRegister& r3) {
  using rex::system::XLanguage;
  constexpr uint32_t kEuropeRegion = 0x2FE;
  const auto language = static_cast<XLanguage>(REXCVAR_GET(user_language));
  const bool europe = language == XLanguage::kGerman || language == XLanguage::kItalian ||
                      (language == XLanguage::kSpanish && !giantsrecomp::LatinAmericanSpanish()) ||
                      giantsrecomp::CountryLanguage();
  if (!europe) return;
  REXLOG_INFO("Language: reporting region {:X} instead of {:X}, for the European language set",
              kEuropeRegion, r3.u32);
  r3.u64 = kEuropeRegion;
}
