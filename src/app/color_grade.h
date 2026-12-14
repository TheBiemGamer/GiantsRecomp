// Colour grading: replaces the pixel shader that copies the finished 3D scene to the frontbuffer
// with one that looks each colour up in a 3D LUT (.cube file). The HUD is drawn after it, so it
// stays ungraded.

#pragma once

#include <filesystem>

namespace giantsrecomp {

// Reads the setting and installs or removes the shader override; follows later setting changes.
void InstallColorGrading(const std::filesystem::path& lut_folder);

}  // namespace giantsrecomp
