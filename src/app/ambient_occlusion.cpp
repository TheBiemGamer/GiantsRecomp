#include "app/ambient_occlusion.h"

#include <bit>
#include <cmath>
#include <cstring>

#include <rex/cvar.h>
#include <rex/graphics/pixel_shader_overrides.h>
#include <rex/graphics/shader_constant_overrides.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>
#include <rex/system/kernel_state.h>

REXCVAR_DEFINE_BOOL(ambient_occlusion, false, "Graphics",
                    "Ambient occlusion: soft shade where objects meet and in corners of the 3D "
                    "scene. Vulkan only.")
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace giantsrecomp {
namespace {

// tfb_dof_PS: tf0 sharp scene, tf1 half-res blur, tf2 depth, tf3 1D focus mapper. Its float
// constants arrive packed as [0] c0, [1] c1, [2] c2, [3] c255. Only c1.x and c255.xy are read by
// the game's code, so c1.yzw and c255.zw carry our values (see OnConstant).
constexpr uint64_t kDepthOfFieldPs = 0x1ABE8431B29F3C7Aull;

// The vertex constant the scene shaders (tfbmulti2) read their fog from: (0, start, end, 1 / range).
constexpr uint32_t kFogVertexConstant = 204;

// Camera chain (game-facts "Recomp tools"): registry -> viewport system -> active viewport ->
// scene renderer -> render traversal; projection rows at traversal + 0x120.
constexpr uint32_t kRegistry = 0x826F429C, kViewportSystemMeta = 0x82671378;

constexpr const char kShader[] = R"(
layout(location = 0) in vec4 xe_in_interpolator_0;
layout(location = 1) centroid in vec4 xe_in_interpolator_1;
layout(location = 0) out vec4 xe_out_color_0;
layout(set = 3, binding = 0) uniform texture2DArray t0u;
layout(set = 3, binding = 1) uniform texture2DArray t0s;
layout(set = 3, binding = 2) uniform texture2DArray t1u;
layout(set = 3, binding = 3) uniform texture2DArray t1s;
layout(set = 3, binding = 4) uniform texture2DArray t2u;
layout(set = 3, binding = 5) uniform texture2DArray t2s;
layout(set = 3, binding = 6) uniform texture2DArray t3u;
layout(set = 3, binding = 7) uniform texture2DArray t3s;
layout(set = 3, binding = 8) uniform sampler s0;
layout(set = 3, binding = 9) uniform sampler s1;
layout(set = 3, binding = 10) uniform sampler s2;
layout(set = 3, binding = 11) uniform sampler s3;

const float RADIUS = 1.0;  // metres
const int TAPS = 16;
const vec2 NEAR_FADE = vec2(15.0, 20.0);  // view depth where AO starts and reaches full strength

vec2 guest_size(uint fc) {
  uint b = xe_fetch_dword(fc, 2u);
  return vec2(bitfieldExtract(b, 0, 13) + 1u, bitfieldExtract(b, 13, 13) + 1u);
}
// The translator's tfetch2D: its 1.5/1024 texel rounding offset, and coarse gradients scaled by
// the fetch constant's LOD bias (the scene texture has mips, so plain texture() is sharper).
vec4 fetch2d(uint fc, texture2DArray u, texture2DArray s, sampler sm, vec2 uv) {
  vec2 c = uv + 0.00146484375 / guest_size(fc);
  float k = exp2(float(bitfieldExtract(int(xe_fetch_dword(fc, 4u)), 12, 10)) * 0.03125);
  vec2 gx = dFdxCoarse(c) * k, gy = dFdyCoarse(c) * k;
  return xe_texture_result(fc, textureGrad(sampler2DArray(u, sm), vec3(c, 0.0), gx, gy),
                           textureGrad(sampler2DArray(s, sm), vec3(c, 0.0), gx, gy));
}

vec4 C0, C1, C2, C255;
ivec2 dsize;

float lin_z(float d) { return d < 0.99 ? C2.x / (C2.y - d) : 1.0e4; }
float depth_at(ivec2 p) {
  p = clamp(p, ivec2(0), dsize - 1);
  return xe_texture_result(2u, texelFetch(sampler2DArray(t2u, s2), ivec3(p, 0), 0),
                           texelFetch(sampler2DArray(t2s, s2), ivec3(p, 0), 0)).x;
}
vec3 view_pos(vec2 p) {
  float z = lin_z(depth_at(ivec2(p)));
  vec2 ndc = vec2(2.0, -2.0) * (p + 0.5) / vec2(dsize) + vec2(-1.0, 1.0);
  return vec3(ndc.x * z / C1.y, ndc.y * z / C1.z, -z);
}

// tfb_dof_PS transliterated instruction by instruction, predicate stack included, so the blend
// matches the game's for every focus mode (c1.x 0: linear ramp, 1: the tf3 curve).
vec4 dof_blend(vec4 sharp, vec4 blur, float d) {
  vec4 r0 = vec4(0.0), r1 = vec4(0.0), r2 = blur, r3 = sharp;
  bool p;
  r1.x = d;
  { float y = C2.y - r1.x; r1.x = 1.0 / C2.z; r1.y = y; }
  r1.y = 1.0 / r1.y;
  r1.y = r1.y * C2.x - C0.z;
  r1.y = r1.y * r1.x;
  r1.x = C0.x > r1.y ? 1.0 : 0.0;
  p = C255.y == 0.0 && r1.x == 0.0; r1.x = p ? 0.0 : C255.y + 1.0;
  if (p) r1.z = r1.y > C0.y ? 1.0 : 0.0;
  p = r1.x == 0.0 && r1.z == 0.0; r1.x = p ? 0.0 : r1.x + 1.0;
  if (p) { float z = r1.y - C0.x; r1.y = 1.0 / C2.w; r1.z = z; }
  if (p) r1.y = r1.z * r1.y;
  p = r1.x == 0.0 && C1.x == 0.0; r1.x = p ? 0.0 : r1.x + 1.0;
  if (p) { r0 = r1.y * r2; r1.y = C255.x - r1.y; }
  if (p) r2 = r1.y * r3 + r0;
  p = r1.x == 1.0; r1.x = p ? 0.0 : (r1.x == 0.0 ? 1.0 : r1.x);
  if (p) r1.z = C1.x == C255.x ? 1.0 : 0.0;
  p = r1.x == 0.0 && r1.z != 0.0; r1.x = p ? 0.0 : r1.x + 1.0;
  if (p) {
    vec3 c = vec3(r1.y + 0.00146484375 / guest_size(3u).x, 0.5, 0.0);
    r1.y = xe_texture_result(3u, textureLod(sampler2DArray(t3u, s3), c, 0.0),
                             textureLod(sampler2DArray(t3s, s3), c, 0.0)).x;
  }
  if (p) r1.z = C255.x - r1.y;
  if (p) r0 = r1.z * r3;
  if (p) r3 = r2 * r1.y + r0;
  r1.x -= 1.0; p = r1.x <= 0.0; if (p) r1.x = 0.0;
  if (p) r2 = r3;
  r1.x -= 1.0; p = r1.x <= 0.0; if (p) r1.x = 0.0;
  r1.x -= 1.0; p = r1.x <= 0.0; if (p) r1.x = 0.0;
  p = r1.x == 1.0; r1.x = p ? 0.0 : (r1.x == 0.0 ? 1.0 : r1.x);
  if (p) r2 = C1.x == 0.0 ? r3 : r2;
  return r2;
}

void main() {
  C0 = xe_float_constants[0]; C1 = xe_float_constants[1];
  C2 = xe_float_constants[2]; C255 = xe_float_constants[3];
  vec2 uv = xe_in_interpolator_0.xy;
  vec4 sharp = fetch2d(0u, t0u, t0s, s0, uv);
  vec4 blur = fetch2d(1u, t1u, t1s, s1, uv);
  float d = fetch2d(2u, t2u, t2s, s2, uv).x;

  dsize = textureSize(sampler2DArray(t2u, s2), 0).xy;
  vec2 pix = floor(uv * vec2(dsize));
  ivec2 ip = ivec2(gl_FragCoord.xy);
  float z = lin_z(d);
  float ao = 1.0;
  if (d < 0.99 && C1.w > 0.0) {
    vec3 P = view_pos(pix);
    vec3 dxp = view_pos(pix + vec2(1, 0)) - P, dxn = P - view_pos(pix - vec2(1, 0));
    vec3 dyp = view_pos(pix + vec2(0, 1)) - P, dyn = P - view_pos(pix - vec2(0, 1));
    vec3 N = normalize(cross(abs(dxp.z) < abs(dxn.z) ? dxp : dxn, abs(dyp.z) < abs(dyn.z) ? dyp : dyn));
    if (dot(N, P) > 0.0) N = -N;
    float rpx = clamp(RADIUS * C1.z * 0.5 * float(dsize.y) / z, 2.0, 64.0);
    // Interleaved over each 2x2 quad: four rotations and radius offsets, merged below.
    float k = float((ip.x & 1) + 2 * (ip.y & 1));
    float a0 = k * 1.5707963 + 0.39269908;
    float sum = 0.0;
    for (int i = 0; i < TAPS; ++i) {
      float a = a0 + float(i) * 2.39996323;
      float r = rpx * sqrt((float(i) + (k + 0.5) * 0.25) / float(TAPS));
      vec3 v = view_pos(pix + vec2(cos(a), sin(a)) * r) - P;
      float vv = dot(v, v);
      // The bias and epsilon keep grass tufts and other tiny geometry from speckling flat ground.
      sum += max(0.0, dot(v, N) - (0.05 + 0.015 * z)) / (vv + 0.05) *
             (1.0 - smoothstep(RADIUS * RADIUS, 4.0 * RADIUS * RADIUS, vv));
    }
    ao = clamp(1.0 - 2.0 * RADIUS * C1.w * sum / float(TAPS), 0.0, 1.0);
    ao *= ao;
    // Fades out over the level's fog range, where fog hides the scene anyway.
    ao = mix(ao, 1.0, clamp((z - C255.z) / max(C255.w - C255.z, 1.0), 0.0, 1.0));
    // Foreground plants near the camera are blended without depth, so AO from what is behind them
    // would show through; it fades out close to the camera.
    ao = mix(1.0, ao, smoothstep(NEAR_FADE.x, NEAR_FADE.y, z));
  }

  // Depth-aware average over the 2x2 quad (fine derivatives read the neighbour lanes).
  float sx = (ip.x & 1) == 0 ? 1.0 : -1.0, sy = (ip.y & 1) == 0 ? 1.0 : -1.0;
  float ao_x = ao + sx * dFdxFine(ao), z_x = z + sx * dFdxFine(z);
  float ao_y = ao + sy * dFdyFine(ao), z_y = z + sy * dFdyFine(z);
  float ao_d = ao_x + sy * dFdyFine(ao_x), z_d = z_x + sy * dFdyFine(z_x);
  float tol = 0.03 * z + 0.02;
  float w_x = clamp(1.0 - abs(z_x - z) / tol, 0.0, 1.0);
  float w_y = clamp(1.0 - abs(z_y - z) / tol, 0.0, 1.0);
  float w_d = clamp(1.0 - abs(z_d - z) / tol, 0.0, 1.0);
  ao = (ao + w_x * ao_x + w_y * ao_y + w_d * ao_d) / (1.0 + w_x + w_y + w_d);

  // Only the sharp layer is shaded: the half-res blur has no AO, as the far scene has none.
  vec4 shaded = vec4(sharp.rgb * ao, sharp.a);
  xe_out_color_0 = xe_color_output0(dof_blend(shaded, blur, d));
}
)";

bool Readable(uint32_t a) {
  if (a < 0x10000 || (a & 3)) return false;
  auto* heap = rex::system::kernel_state()->memory()->LookupHeap(a);
  uint32_t protect = 0;
  return heap && heap->QueryProtect(a, &protect) && (protect & rex::memory::kMemoryProtectRead);
}

uint32_t U32(uint32_t a) {
  if (!Readable(a)) return 0;
  return rex::memory::load_and_swap<uint32_t>(
      rex::system::kernel_state()->memory()->virtual_membase() + a);
}

float F32(uint32_t a) { return std::bit_cast<float>(U32(a)); }

// The projection's x and y scale (P00, P11) the game renders with; the last good values while the
// chain is not there (loads).
void ReadProjection(float& p00, float& p11) {
  static float last00 = 1.104909f, last11 = 1.964283f;  // Level 213 gameplay at 16:9
  const uint32_t list = U32(U32(kRegistry) + 0x34);
  const uint32_t meta = U32(kViewportSystemMeta);
  const uint32_t system = list && meta ? U32(U32(list + 0x14) + 4 * U32(meta + 0x48)) : 0;
  const uint32_t viewport = system ? U32(U32(U32(system + 0x08) + 0x14)) : 0;
  const uint32_t traversal = viewport ? U32(U32(viewport + 0x1C) + 0x30) : 0;
  if (traversal) {
    const float a = F32(traversal + 0x120), b = F32(traversal + 0x120 + 0x14);
    if (std::isfinite(a) && std::isfinite(b) && a > 0.01f && a < 100.0f && b > 0.01f && b < 100.0f) {
      last00 = a;
      last11 = b;
    }
  }
  p00 = last00;
  p11 = last11;
}

void OnConstant(uint32_t index, float xyzw[4], void*) {
  if (index == 1) {
    ReadProjection(xyzw[1], xyzw[2]);
    xyzw[3] = 1.0f;  // strength; 0 turns AO off with the same shader (debug_pixel_constant_override)
  } else if (index == 255) {
    float fog[4];
    if (rex::graphics::VertexFloatConstantAtDraw(kFogVertexConstant, fog) && fog[1] > 0.0f &&
        fog[2] > fog[1] && fog[2] < 1.0e5f) {
      xyzw[2] = fog[1];
      xyzw[3] = fog[2];
    } else {
      xyzw[2] = 1.0e5f;  // no fog: no fade
      xyzw[3] = 2.0e5f;
    }
  }
}

void Apply() {
  if (!REXCVAR_GET(ambient_occlusion)) {
    rex::graphics::RemovePixelShaderOverride(kDepthOfFieldPs);
    return;
  }
  rex::graphics::PixelShaderOverride ov;
  ov.ucode_hash = kDepthOfFieldPs;
  ov.glsl = kShader;
  rex::graphics::SetPixelShaderOverride(std::move(ov));
  REXLOG_INFO("Ambient occlusion on");
}

}  // namespace

void InstallAmbientOcclusion() {
  rex::graphics::RegisterPixelConstantOverride(kDepthOfFieldPs, OnConstant, nullptr);
  Apply();
  rex::cvar::RegisterChangeCallback("ambient_occlusion",
                                    [](std::string_view, std::string_view) { Apply(); });
}

}  // namespace giantsrecomp
