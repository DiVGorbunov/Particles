#pragma once

#include "particles/rhi/Types.h"
#include "particles/simulation/Renderers.h"

namespace particles {

// Formats of the targets the Renderer draws the scene into before post-processing. The scene
// is drawn in linear HDR (colors above 1 are kept for bloom and tonemapping) where the device
// renders into float textures, else in RGBA8 (clamped at 1: no bloom from brightness).
inline constexpr rhi::Format kSceneDepthFormat = rhi::Format::D24UnormS8Uint;
// Distortion particles add signed screen offsets into a buffer of this format.
inline constexpr rhi::Format kDistortionFormat = rhi::Format::RGBA16Float;

constexpr rhi::Format GetSceneColorFormat(const rhi::DeviceCaps& caps)
{
    return caps.floatRenderTargets ? rhi::Format::RGBA16Float : rhi::Format::RGBA8Unorm;
}

// The color target format of a scene draw with this blend mode.
constexpr rhi::Format GetSceneTargetFormat(const rhi::DeviceCaps& caps, BlendMode mode)
{
    return mode == BlendMode::Distortion ? kDistortionFormat : GetSceneColorFormat(caps);
}

} // namespace particles
