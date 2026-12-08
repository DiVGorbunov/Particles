#pragma once

#include "particles/core/Matrix.h"

#include <cstdint>

namespace particles {

// Per-frame constants shared by every render pass: uniform block "FrameConstants".
struct FrameConstants
{
    Matrix4x4 view;       // world -> view
    Matrix4x4 projection; // view -> clip
};
static_assert(sizeof(FrameConstants) == 128, "must match the std140 layout of FrameConstants");

// Uniform buffer slot FrameConstants is bound to in every pipeline.
inline constexpr uint32_t kFrameConstantsSlot = 0;

} // namespace particles

// GLSL ES 3.00 declaration of FrameConstants; shaders concatenate it after their #version line.
#define PARTICLES_GLSL_FRAME_CONSTANTS                                                                          \
    "layout(std140) uniform FrameConstants\n"                                                                  \
    "{\n"                                                                                                      \
    "    mat4 uView;\n"                                                                                        \
    "    mat4 uProjection;\n"                                                                                  \
    "};\n"
