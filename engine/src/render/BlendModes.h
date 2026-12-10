#pragma once

#include "particles/rhi/Descs.h"
#include "particles/simulation/Renderers.h"

#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>

namespace particles {

// Every BlendMode, in enum value order: renderers keep one pipeline per mode, indexed by it.
inline constexpr BlendMode kBlendModes[] = { BlendMode::Additive, BlendMode::AlphaBlend, BlendMode::Opaque };
inline constexpr size_t kBlendModeCount = std::size(kBlendModes);

constexpr bool IsOpaque(BlendMode mode)
{
    return mode == BlendMode::Opaque;
}

constexpr std::string_view GetBlendModeName(BlendMode mode)
{
    switch (mode)
    {
    case BlendMode::Additive:   return "Additive";
    case BlendMode::AlphaBlend: return "AlphaBlend";
    case BlendMode::Opaque:     return "Opaque";
    }
    return "Unknown";
}

constexpr rhi::BlendState ToBlendState(BlendMode mode)
{
    switch (mode)
    {
    case BlendMode::Additive:   return rhi::BlendState::Additive();
    case BlendMode::AlphaBlend: return rhi::BlendState::AlphaBlend();
    case BlendMode::Opaque:     return rhi::BlendState::Opaque();
    }
    return rhi::BlendState::Additive();
}

// Everything is tested against the scene depth; only opaque draws write it.
constexpr rhi::DepthStencilState ToDepthState(BlendMode mode)
{
    return { .depthTestEnable = true, .depthWriteEnable = IsOpaque(mode), .depthCompare = rhi::CompareOp::LessEqual };
}

// A GLSL ES 3.00 pixel shader from `body` (the source after the #version line). With
// `alphaCutout` (opaque draws) ALPHA_CUTOUT is defined: the shader then discards pixels whose
// alpha is below 0.5 and writes alpha 1.
inline std::string MakePixelShaderSource(std::string_view body, bool alphaCutout)
{
    std::string source = "#version 300 es\n";
    if (alphaCutout)
    {
        source += "#define ALPHA_CUTOUT\n";
    }
    source += body;
    return source;
}

} // namespace particles
