// Copyright (c) 2026 GiantsRecomp contributors (tsapZ/GiantsRecomp, MIT); adapted for this tree.
//
// Giants' bloom effect object has _bloomRadiusX/_bloomRadiusY/_bloomIntensity/_blurAlpha at
// +44/+48/+52/+56. sub_8219C730 draws the combine pass (tfb_bloom_combine_PS): it loads
// _bloomIntensity into f8 and stores it three times into the pass's colour constant. The midasm
// hook at the first store (0x8219C9E8) scales f8; the object's own field is left alone.

#include <algorithm>

#include <rex/cvar.h>
#include <rex/ppc/context.h>

REXCVAR_DEFINE_DOUBLE(bloom_strength, 1.0, "Graphics",
                      "Strength of the glow around bright areas: 0 = off, 1 = the game's own, up to 3.");

void BloomStrengthHook(PPCRegister& f8) {
  const double scale = std::clamp(REXCVAR_GET(bloom_strength), 0.0, 3.0);
  if (scale == 1.0) return;
  f8.f64 = double(float(f8.f64 * scale));
}
