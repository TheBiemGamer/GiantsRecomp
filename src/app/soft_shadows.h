// Soft shadows: replaces the 3x3 box blur the game runs over its shadow intensity texture with a
// wider Gaussian, for softer shadow edges.

#pragma once

namespace giantsrecomp {

// Reads the setting and installs or removes the shader override; follows later setting changes.
void InstallSoftShadows();

}  // namespace giantsrecomp
