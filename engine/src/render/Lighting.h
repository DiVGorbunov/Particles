#pragma once

#include "particles/core/Math.h"
#include "particles/core/Matrix.h"
#include "particles/rhi/Descs.h"

#include <cstdint>
#include <string_view>

// Lighting of the scene as the shaders see it: one uniform block (LightingConstants) and three
// textures, bound once per frame by the Renderer at fixed slots, and the GLSL that lit pixel
// shaders call (SurfaceLight for meshes, VolumeLight for sprites).
//
// - Sun: a directional light. Its shadows come from a depth map rendered from the sun (scene
//   meshes and opaque mesh particles) over a box around the part of the camera's view within
//   the shadow distance.
// - Particle shadows: lit alpha-blended sprites are also rendered from the sun, adding up their
//   density and its first two depth moments (sum d, sum d z, sum d z^2). A receiver at depth z
//   assumes the density is spread around the mean depth with the stored variance and is
//   attenuated by exp(-density in front of z): smoke darkens itself and the ground below.
//   The variance is a small difference of two sums, and the map holds half floats: with depths
//   over the whole shadow box (about 100 units) rounding was as large as the thickness of a
//   puff, and smoke shadows flickered. So z has its own scale here, with its zero in the middle
//   of the frame's shadow-casting particles, where half floats are the most precise.
// - Ambient: a sky color from above, a ground color from below.
// - Particle lights (Light module): point lights with a smooth falloff to their radius. CPU
//   emitters' lights are in the uniform block, GPU emitters write theirs into a small float
//   texture (row 0: position and radius, row 1: color), so the CPU never reads them back.

namespace particles {

inline constexpr uint32_t kMaxCpuParticleLights = 32;
inline constexpr uint32_t kMaxGpuParticleLights = 32;

// Uniform block "LightingConstants" (std140).
struct LightingConstants
{
    float sunDirection[4]; // xyz: towards the sun, w: 1 when the shadow map is valid
    float sunColor[4];     // rgb: linear color times intensity
    float skyColor[4];     // rgb: linear ambient from above, times its intensity
    float groundColor[4];  // rgb: from below
    Matrix4x4 shadowMatrix; // world -> shadow maps: xy texture coordinates, z depth 0..1
    // x: world size of a shadow map texel, y: shadow depth per world unit, z: particle shadow
    // density (0: none), w: depth bias
    float shadowParams[4];
    // The depth z of the particle density moments from a shadow depth d: d * x + y.
    float particleDepth[4];
    float lightCounts[4];  // x: CPU lights in `lights`, y: GPU lights in the light texture
    float cameraPosition[4]; // xyz: world position of the camera
    float fog[4];            // rgb: linear fog color (the background), w: density per world unit
    float lights[kMaxCpuParticleLights][2][4]; // xyz: position, w: radius; rgb: linear color
};
static_assert(sizeof(LightingConstants) == 1232, "must match the std140 layout of LightingConstants");

inline constexpr uint32_t kLightingSlot = 2; // uniform buffer slot
// Texture slots, after the scene depth (kSceneDepthSlot).
inline constexpr uint32_t kShadowDepthSlot = 8;
inline constexpr uint32_t kShadowDensitySlot = 9;
inline constexpr uint32_t kGpuLightsSlot = 10;

inline constexpr rhi::Format kShadowDepthFormat = rhi::Format::D32Float;
inline constexpr rhi::Format kShadowDensityFormat = rhi::Format::RGBA16Float;
inline constexpr uint32_t kShadowMapSize = 2048;
inline constexpr uint32_t kShadowDensitySize = 512;
// The shadow box moves in whole texels of the coarser map, which are whole texels of both.
static_assert(kShadowMapSize % kShadowDensitySize == 0);

inline constexpr rhi::TextureBinding kLightingTextureBindings[] = {
    { .name = "uShadowDepth", .slot = kShadowDepthSlot,
      .sampler = { .filter = rhi::Filter::Nearest, .address = rhi::AddressMode::Clamp } },
    { .name = "uShadowDensity", .slot = kShadowDensitySlot,
      .sampler = { .filter = rhi::Filter::Linear, .address = rhi::AddressMode::Clamp } },
    { .name = "uGpuLights", .slot = kGpuLightsSlot,
      .sampler = { .filter = rhi::Filter::Nearest, .address = rhi::AddressMode::Clamp } },
};

// GLSL ES 3.00, at high precision (MakePixelShaderSource puts it before the body's mediump):
// world positions and shadow depths need it.
inline constexpr std::string_view kLightingGlsl = R"(
layout(std140) uniform LightingConstants
{
    vec4 uSunDirection;
    vec4 uSunColor;
    vec4 uSkyColor;
    vec4 uGroundColor;
    mat4 uShadowMatrix;
    vec4 uShadowParams;
    vec4 uParticleDepth;
    vec4 uLightCounts;
    vec4 uCameraPosition;
    vec4 uFog;
    vec4 uLights[64];
};

uniform highp sampler2D uShadowDepth;
uniform highp sampler2D uShadowDensity;
uniform highp sampler2D uGpuLights;

vec3 Ambient(vec3 normal)
{
    return mix(uGroundColor.rgb, uSkyColor.rgb, normal.y * 0.5 + 0.5);
}

// 1 outside the shadow box's sides, fading in over its outer tenth, so shadows do not end
// with a hard line.
float ShadowBoxFade(vec2 uv)
{
    vec2 edge = min(uv, 1.0 - uv);
    return clamp(min(edge.x, edge.y) * 10.0, 0.0, 1.0);
}

// Sun visibility from the depth map: a 3x3 bilinear PCF (16 texel reads; depth textures are
// not filtered, so the weights are done by hand).
float SunShadow(vec3 worldPosition)
{
    if (uSunDirection.w < 0.5)
    {
        return 1.0;
    }
    vec3 p = (uShadowMatrix * vec4(worldPosition, 1.0)).xyz;
    float fade = ShadowBoxFade(p.xy);
    if (fade <= 0.0 || p.z >= 1.0)
    {
        return 1.0;
    }
    ivec2 size = textureSize(uShadowDepth, 0);
    vec2 texel = p.xy * vec2(size) - 0.5;
    vec2 base = floor(texel);
    vec2 f = texel - base;
    float depth = p.z - uShadowParams.w;
    float lit = 0.0;
    for (int y = -1; y <= 2; ++y)
    {
        float wy = y == -1 ? 1.0 - f.y : (y == 2 ? f.y : 1.0);
        for (int x = -1; x <= 2; ++x)
        {
            float wx = x == -1 ? 1.0 - f.x : (x == 2 ? f.x : 1.0);
            ivec2 c = clamp(ivec2(base) + ivec2(x, y), ivec2(0), size - 1);
            lit += wx * wy * step(depth, texelFetch(uShadowDepth, c, 0).r);
        }
    }
    return mix(1.0, lit / 9.0, fade);
}

// The share of sun light that gets through the particles in front of this point.
float ParticleTransmittance(vec3 worldPosition)
{
    if (uShadowParams.z <= 0.0)
    {
        return 1.0;
    }
    vec3 p = (uShadowMatrix * vec4(worldPosition, 1.0)).xyz;
    float fade = ShadowBoxFade(p.xy);
    if (fade <= 0.0)
    {
        return 1.0;
    }
    vec3 moments = texture(uShadowDensity, p.xy).rgb;
    if (moments.x < 1e-3)
    {
        return 1.0;
    }
    float mean = moments.y / moments.x;
    // A single sprite has no spread of its own: give every puff some thickness (0.35 units).
    float thickness = 0.35 * uShadowParams.y * uParticleDepth.x;
    float sigma = sqrt(max(moments.z / moments.x - mean * mean, 0.0)) + thickness;
    float depth = p.z * uParticleDepth.x + uParticleDepth.y;
    float inFront = smoothstep(mean - 1.7 * sigma, mean + 1.7 * sigma, depth);
    return mix(1.0, exp(-moments.x * inFront * uShadowParams.z), fade);
}

// A point light with a smooth falloff to zero at its radius. `wrap` 0 is Lambert, 1 lights
// the far side half as much (soft volumes).
vec3 PointLight(vec3 worldPosition, vec3 normal, vec4 positionRadius, vec3 color, float wrap)
{
    vec3 toLight = positionRadius.xyz - worldPosition;
    float distance2 = dot(toLight, toLight);
    float radius2 = positionRadius.w * positionRadius.w;
    if (distance2 >= radius2)
    {
        return vec3(0.0);
    }
    float x = distance2 / radius2;
    float window = (1.0 - x) * (1.0 - x);
    vec3 direction = toLight * inversesqrt(max(distance2, 1e-6));
    float facing = clamp((dot(normal, direction) + wrap) / (1.0 + wrap), 0.0, 1.0);
    return color * (window * facing / (distance2 + 0.25));
}

vec3 ParticleLights(vec3 worldPosition, vec3 normal, float wrap)
{
    vec3 sum = vec3(0.0);
    int cpuCount = int(uLightCounts.x);
    for (int i = 0; i < 32; ++i)
    {
        if (i >= cpuCount)
        {
            break;
        }
        sum += PointLight(worldPosition, normal, uLights[2 * i], uLights[2 * i + 1].rgb, wrap);
    }
    int gpuCount = int(uLightCounts.y);
    for (int i = 0; i < 32; ++i)
    {
        if (i >= gpuCount)
        {
            break;
        }
        vec4 positionRadius = texelFetch(uGpuLights, ivec2(i, 0), 0);
        if (positionRadius.w > 0.0)
        {
            sum += PointLight(worldPosition, normal, positionRadius, texelFetch(uGpuLights, ivec2(i, 1), 0).rgb, wrap);
        }
    }
    return sum;
}

// Light reaching a surface (to multiply its albedo by). The shadow map is read a little off the
// surface, along the normal, against shadow acne.
vec3 SurfaceLight(vec3 worldPosition, vec3 normal)
{
    float facing = max(dot(normal, uSunDirection.xyz), 0.0);
    float sun = 0.0;
    if (facing > 0.0)
    {
        sun = facing * SunShadow(worldPosition + normal * (uShadowParams.x * 1.5)) *
              ParticleTransmittance(worldPosition);
    }
    return Ambient(normal) + uSunColor.rgb * sun + ParticleLights(worldPosition, normal, 0.0);
}

// Light reaching a point of a soft volume (sprites): wrapped all the way round, so the side
// away from the light is dim rather than black, and scattered forward, so smoke between the
// camera and the sun glows at its edges. Shadows are read at `shadowPosition` (a point on the
// puff's sphere, see Billboard::shadowSphere), the rest at the drawn point.
vec3 VolumeLight(vec3 worldPosition, vec3 normal, vec3 shadowPosition)
{
    float facing = clamp((dot(normal, uSunDirection.xyz) + 1.0) * 0.5, 0.0, 1.0);
    vec3 fromCamera = normalize(worldPosition - uCameraPosition.xyz);
    float forward = pow(max(dot(fromCamera, uSunDirection.xyz), 0.0), 6.0);
    float sun = (facing + 1.5 * forward) * SunShadow(shadowPosition) * ParticleTransmittance(shadowPosition);
    return Ambient(normal) + uSunColor.rgb * sun + ParticleLights(worldPosition, normal, 1.0);
}

// Distance fog towards the background color (squared exponential: clear nearby, thick far
// away), so the ground meets the horizon softly.
vec3 ApplyFog(vec3 color, vec3 worldPosition)
{
    float distance = length(worldPosition - uCameraPosition.xyz) * uFog.w;
    return mix(uFog.rgb, color, exp(-distance * distance));
}

)";

} // namespace particles
