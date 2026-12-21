#pragma once

#include "particles/core/Matrix.h"

#include <cstdint>

namespace particles {

// Per-frame constants shared by every render pass: uniform block "FrameConstants".
struct FrameConstants
{
    Matrix4x4 view;       // world -> view
    Matrix4x4 projection; // view -> clip
    float viewport[4] = {}; // xy: size of the scene targets in pixels, zw: 1 / size
    // Distance from the camera plane of a depth buffer value d (0..1): x / (d * y + z).
    // In the sun's constants instead: the depth of the particle density moments, d * x + y.
    float depthParams[4] = {};
};
static_assert(sizeof(FrameConstants) == 160, "must match the std140 layout of FrameConstants");

// Uniform buffer slot FrameConstants is bound to in every pipeline.
inline constexpr uint32_t kFrameConstantsSlot = 0;

// Texture slot of the scene depth (a copy of the opaque scene's depth buffer) in the pipelines
// of translucent and distortion particles, for soft particles. Set once per frame by the
// Renderer before it draws them; other texture slots stay below it.
inline constexpr uint32_t kSceneDepthSlot = 7;

} // namespace particles

// GLSL ES 3.00 declaration of FrameConstants; shaders concatenate it after their #version line
// (pixel shaders inside highp, see MakePixelShaderSource: a uniform block has one precision).
#define PARTICLES_GLSL_FRAME_CONSTANTS                                                                          \
    "layout(std140) uniform FrameConstants\n"                                                                  \
    "{\n"                                                                                                      \
    "    mat4 uView;\n"                                                                                        \
    "    mat4 uProjection;\n"                                                                                  \
    "    vec4 uViewport;\n"                                                                                    \
    "    vec4 uDepthParams;\n"                                                                                 \
    "};\n"

// GLSL ES 3.00: colors as the editor shows them (sRGB) to the linear values the scene is lit and
// blended in. A power curve, so a product of colors converts to the product of their conversions
// (the CPU and the GPU simulation multiply colors before or after it).
#define PARTICLES_GLSL_COLOR                                                                                   \
    "vec3 SrgbToLinear(vec3 color)\n"                                                                          \
    "{\n"                                                                                                      \
    "    return pow(max(color, vec3(0.0)), vec3(2.2));\n"                                                      \
    "}\n"
