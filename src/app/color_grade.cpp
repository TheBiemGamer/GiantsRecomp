#include "app/color_grade.h"
#include "app/cube_lut.h"

#include <fstream>
#include <sstream>

#include <rex/cvar.h>
#include <rex/graphics/pixel_shader_overrides.h>
#include <rex/logging.h>

REXCVAR_DEFINE_STRING(color_grade, "off", "Graphics",
                      "Colour grading: the colour look of the 3D scene, not the HUD. off, vivid, "
                      "warm, cool, or custom (the .cube file in color_grade_file).")
    .allowed({"off", "vivid", "warm", "cool", "custom"})
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

REXCVAR_DEFINE_STRING(color_grade_file, "", "Graphics",
                      "The .cube colour lookup file color_grade = custom uses: a full path, or a "
                      "file name in the game's data/color_grading folder.")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace giantsrecomp {
namespace {

// The frontbuffer copy (scene x c255.xxxy x tint c0 x vertex colour). The game also runs it in the
// depth-of-field and pause-menu blur chains with tint alpha 1; only the final scene copy has tint
// alpha 0, in play and in the pause menu (which skips depth of field), so only that one is graded.
constexpr uint64_t kFrontbufferCopyPs = 0xDB0CFCBAA4D9CFD7ull;

constexpr const char kGradeShader[] = R"(
layout(location = 0) in vec4 xe_in_interpolator_0;
layout(location = 1) in vec4 xe_in_interpolator_1;
layout(location = 0) out vec4 xe_out_color_0;
layout(set = 3, binding = 0) uniform texture2D scene_u;
layout(set = 3, binding = 1) uniform texture2D scene_s;
layout(set = 3, binding = 2) uniform texture3D lut;
layout(set = 3, binding = 3) uniform sampler scene_sampler;
layout(set = 3, binding = 4) uniform sampler lut_sampler;

void main() {
  uint size_bits = xe_fetch_dword(0u, 2u);
  vec2 size = vec2(bitfieldExtract(size_bits, 0, 13) + 1u, bitfieldExtract(size_bits, 13, 13) + 1u);
  // The same sub-texel offset the translator adds to this tfetch.
  vec2 uv = xe_in_interpolator_0.xy + 0.00146484375 / size;
  vec4 c = xe_texture_result(0u, texture(sampler2D(scene_u, scene_sampler), uv),
                             texture(sampler2D(scene_s, scene_sampler), uv));
  if (xe_float_constants[0].w == 0.0) {
    float n = float(textureSize(sampler3D(lut, lut_sampler), 0).x);
    c.rgb = texture(sampler3D(lut, lut_sampler),
                    clamp(c.rgb, 0.0, 1.0) * ((n - 1.0) / n) + 0.5 / n).rgb;
  }
  c *= xe_float_constants[1].xxxy * xe_float_constants[0] * xe_in_interpolator_1;
  xe_out_color_0 = xe_color_output0(c);
}
)";

std::filesystem::path g_lut_folder;

bool ReadFile(const std::filesystem::path& path, std::string& out) {
  std::ifstream file(path, std::ios::binary);
  if (!file) return false;
  std::ostringstream text;
  text << file.rdbuf();
  out = text.str();
  return true;
}

void Apply() {
  const std::string grade = REXCVAR_GET(color_grade);
  if (grade == "off") {
    rex::graphics::RemovePixelShaderOverride(kFrontbufferCopyPs);
    return;
  }
  if (grade == "custom" && REXCVAR_GET(color_grade_file).empty()) {
    REXLOG_WARN("Colour grading off: color_grade = custom needs a .cube file in color_grade_file");
    rex::graphics::RemovePixelShaderOverride(kFrontbufferCopyPs);
    return;
  }
  std::filesystem::path path = grade == "custom"
                                   ? std::filesystem::path(REXCVAR_GET(color_grade_file))
                                   : std::filesystem::path(grade + ".cube");
  if (path.is_relative()) path = g_lut_folder / path;
  std::string text, error;
  CubeLut lut;
  if (!ReadFile(path, text) || !ParseCubeLut(text, lut, error)) {
    REXLOG_WARN("Colour grading off: cannot use {}: {}", path.string(),
                error.empty() ? "file not found" : error);
    rex::graphics::RemovePixelShaderOverride(kFrontbufferCopyPs);
    return;
  }
  rex::graphics::PixelShaderOverride ov;
  ov.ucode_hash = kFrontbufferCopyPs;
  ov.glsl = kGradeShader;
  ov.textures.push_back({lut.size, lut.size, lut.size, std::move(lut.rgba8)});
  rex::graphics::SetPixelShaderOverride(std::move(ov));
  REXLOG_INFO("Colour grading: {}", path.string());
}

}  // namespace

void InstallColorGrading(const std::filesystem::path& lut_folder) {
  g_lut_folder = lut_folder;
  Apply();
  rex::cvar::RegisterChangeCallback("color_grade", [](std::string_view, std::string_view) { Apply(); });
  rex::cvar::RegisterChangeCallback("color_grade_file",
                                    [](std::string_view, std::string_view) { Apply(); });
}

}  // namespace giantsrecomp
