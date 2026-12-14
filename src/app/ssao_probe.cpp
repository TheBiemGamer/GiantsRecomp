// GFX4 probe: screen-space ambient occlusion in the game's depth-of-field pass (not for merge).

#include <rex/cvar.h>
#include <rex/graphics/pixel_shader_overrides.h>
#include <rex/logging.h>

#include <string>

REXCVAR_DEFINE_STRING(ssao_probe, "off", "Graphics", "Probe: SSAO in the DOF pass. off, on, debug.")
    .allowed({"off", "on", "debug"})
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace giantsrecomp {
namespace {

// tfb_dof_PS: tf0 sharp scene, tf1 half-res blur, tf2 depth (k_24_8), tf3 focus mapper.
// Float constants packed: [0] = c0 tfb_dof_values, [1] = c1 mapper mode, [2] = c2 depth conversion.
constexpr uint64_t kDepthOfFieldPs = 0x1ABE8431B29F3C7Aull;

constexpr const char kSsaoShader[] = R"(
layout(location = 0) in vec4 xe_in_interpolator_0;
layout(location = 1) centroid in vec4 xe_in_interpolator_1;
layout(location = 0) out vec4 xe_out_color_0;
layout(set = 3, binding = 0) uniform texture2D t0u;
layout(set = 3, binding = 1) uniform texture2D t0s;
layout(set = 3, binding = 2) uniform texture2D t1u;
layout(set = 3, binding = 3) uniform texture2D t1s;
layout(set = 3, binding = 4) uniform texture2D t2u;
layout(set = 3, binding = 5) uniform texture2D t2s;
layout(set = 3, binding = 8) uniform sampler s0;
layout(set = 3, binding = 9) uniform sampler s1;
layout(set = 3, binding = 10) uniform sampler s2;

// shortcut: gameplay projection at 16:9 (GFXP); a real version reads it from the render traversal.
const float P00 = 1.104909, P11 = 1.964283;
const float RADIUS = 1.0;

float depth_at(vec2 uv) {
  return xe_texture_result(2u, textureLod(sampler2D(t2u, s2), uv, 0.0),
                           textureLod(sampler2D(t2s, s2), uv, 0.0)).x;
}
float lin_z(float d) { return xe_float_constants[2].x / (xe_float_constants[2].y - d); }
vec3 view_pos(vec2 uv) {
  float z = lin_z(depth_at(uv));
  return vec3((2.0 * uv.x - 1.0) * z / P00, (1.0 - 2.0 * uv.y) * z / P11, -z);
}

void main() {
  vec4 c0 = xe_float_constants[0], c2 = xe_float_constants[2];
  vec2 uv = xe_in_interpolator_0.xy;
  vec4 sharp = xe_texture_result(0u, texture(sampler2D(t0u, s0), uv), texture(sampler2D(t0s, s0), uv));
  vec4 blur = xe_texture_result(1u, texture(sampler2D(t1u, s1), uv), texture(sampler2D(t1s, s1), uv));
  float d = depth_at(uv);
  float z = lin_z(d);
  // shortcut: focus-mapper mode (c1.x) ignored; it was 0 in all logged gameplay frames.
  float t = clamp(((z - c0.z) / c2.z - c0.x) / c2.w, 0.0, 1.0);
  vec4 col = mix(sharp, blur, t);

  float ao = 1.0;
  if (d < 0.99) {
    uint sb = xe_fetch_dword(2u, 2u);
    vec2 size = vec2(bitfieldExtract(sb, 0, 13) + 1u, bitfieldExtract(sb, 13, 13) + 1u);
    vec2 px = 1.0 / size;
    vec3 P = view_pos(uv);
    vec3 dxp = view_pos(uv + vec2(px.x, 0.0)) - P, dxn = P - view_pos(uv - vec2(px.x, 0.0));
    vec3 dyp = view_pos(uv + vec2(0.0, px.y)) - P, dyn = P - view_pos(uv - vec2(0.0, px.y));
    vec3 dx = abs(dxp.z) < abs(dxn.z) ? dxp : dxn;
    vec3 dy = abs(dyp.z) < abs(dyn.z) ? dyp : dyn;
    vec3 N = normalize(cross(dx, dy));
    if (dot(N, P) > 0.0) N = -N;
    float rpx = clamp(RADIUS * P11 * 0.5 * size.y / z, 2.0, 48.0);
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float sum = 0.0;
    for (int i = 0; i < 12; ++i) {
      float a = noise * 6.2831853 + float(i) * 2.39996323;
      float r = rpx * sqrt((float(i) + 0.5) / 12.0);
      vec3 v = view_pos(uv + vec2(cos(a), sin(a)) * r * px) - P;
      float vv = dot(v, v);
      sum += max(0.0, dot(v, N) - 0.02 * z) / (vv + 0.01) *
             (1.0 - smoothstep(RADIUS * RADIUS, 4.0 * RADIUS * RADIUS, vv));
    }
    ao = clamp(1.0 - 2.0 * RADIUS * sum / 12.0, 0.0, 1.0);
    ao *= ao;
    // Fade out with the game's per-vertex fog range (30.48 m to 335.28 m in Level 213).
    ao = mix(ao, 1.0, clamp((z - 30.48) / 304.8, 0.0, 1.0));
  }
  if (DEBUG) col = vec4(vec3(ao), 1.0);
  else col.rgb *= ao;
  xe_out_color_0 = xe_color_output0(col);
}
)";

void Apply() {
  const std::string mode = REXCVAR_GET(ssao_probe);
  if (mode == "off") {
    rex::graphics::RemovePixelShaderOverride(kDepthOfFieldPs);
    return;
  }
  rex::graphics::PixelShaderOverride ov;
  ov.ucode_hash = kDepthOfFieldPs;
  ov.glsl = std::string("const bool DEBUG = ") + (mode == "debug" ? "true" : "false") + ";\n" + kSsaoShader;
  rex::graphics::SetPixelShaderOverride(std::move(ov));
  REXLOG_INFO("SSAO probe: {}", mode);
}

}  // namespace

void InstallSsaoProbe() { Apply(); }

}  // namespace giantsrecomp
