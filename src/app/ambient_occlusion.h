// Ambient occlusion: replaces the game's depth-of-field pixel shader with one that shades the sharp
// scene by screen-space occlusion from the depth buffer, then blends exactly as the game does.

#pragma once

namespace giantsrecomp {

// Reads the setting and installs or removes the shader override; follows later setting changes.
void InstallAmbientOcclusion();

}  // namespace giantsrecomp
