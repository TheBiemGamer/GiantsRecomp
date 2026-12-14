#include "app/soft_shadows.h"

#include <rex/cvar.h>
#include <rex/graphics/pixel_shader_overrides.h>
#include <rex/logging.h>

REXCVAR_DEFINE_BOOL(soft_shadows, false, "Graphics",
                    "Soft shadows: softer edges on the shadows characters and objects cast. "
                    "Vulkan only.")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace giantsrecomp {
namespace {

// The shadow blur: nine taps at uv + c[i].yz with weight c[i].x (a 3x3 box, one texel apart).
constexpr uint64_t kShadowBlurPs = 0xBAE061262E81E229ull;

constexpr const char kShader[] = R"(
layout(location = 0) in vec4 xe_in_interpolator_0;
layout(location = 0) out vec4 xe_out_color_0;
layout(set = 3, binding = 0) uniform texture2DArray t0u;
layout(set = 3, binding = 1) uniform texture2DArray t0s;
layout(set = 3, binding = 2) uniform sampler s0;

void main() {
  // One texel of the shadow texture, from the game's corner tap; the kernel follows it at any scale.
  vec2 texel = abs(xe_float_constants[8].yz);
  vec2 uv = xe_in_interpolator_0.xy;
  vec4 sum = vec4(0.0);
  float wsum = 0.0;
  // 7x7 Gaussian, sigma 1.5 texels: about twice the width of the game's box.
  for (int y = -3; y <= 3; ++y) {
    for (int x = -3; x <= 3; ++x) {
      float w = exp(-float(x * x + y * y) / 4.5);
      vec3 c = vec3(uv + vec2(x, y) * texel, 0.0);
      sum += w * xe_texture_result(0u, texture(sampler2DArray(t0u, s0), c),
                                   texture(sampler2DArray(t0s, s0), c));
      wsum += w;
    }
  }
  xe_out_color_0 = xe_color_output0(sum / wsum);
}
)";

void Apply() {
  if (!REXCVAR_GET(soft_shadows)) {
    rex::graphics::RemovePixelShaderOverride(kShadowBlurPs);
    return;
  }
  rex::graphics::PixelShaderOverride ov;
  ov.ucode_hash = kShadowBlurPs;
  ov.glsl = kShader;
  rex::graphics::SetPixelShaderOverride(std::move(ov));
  REXLOG_INFO("Soft shadows on");
}

}  // namespace

void InstallSoftShadows() {
  Apply();
  rex::cvar::RegisterChangeCallback("soft_shadows", [](std::string_view, std::string_view) { Apply(); });
}

}  // namespace giantsrecomp
