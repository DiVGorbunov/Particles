#pragma once

#include "particles/rhi/Descs.h"
#include "particles/simulation/Renderers.h"
#include "render/FrameConstants.h"

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <span>
#include <string>
#include <string_view>

namespace particles {

// Every BlendMode, in enum value order: renderers keep one pipeline per mode, indexed by it.
inline constexpr BlendMode kBlendModes[] = { BlendMode::Additive, BlendMode::AlphaBlend, BlendMode::Opaque,
                                             BlendMode::Distortion };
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
    case BlendMode::Distortion: return "Distortion";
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
    // Screen offsets of overlapping particles add up (signed: the target is a float texture).
    case BlendMode::Distortion:
        return { true, rhi::BlendFactor::One, rhi::BlendFactor::One, rhi::BlendOp::Add,
                 rhi::BlendFactor::One, rhi::BlendFactor::One, rhi::BlendOp::Add, rhi::ColorWrite::All };
    }
    return rhi::BlendState::Additive();
}

// Everything is tested against the scene depth; only opaque draws write it.
constexpr rhi::DepthStencilState ToDepthState(BlendMode mode)
{
    return { .depthTestEnable = true, .depthWriteEnable = IsOpaque(mode), .depthCompare = rhi::CompareOp::LessEqual };
}

// The pixel shader a blend mode draws with.
enum class PixelShaderVariant : uint8_t
{
    Opaque,      // ALPHA_CUTOUT: discards pixels whose alpha is below 0.5, writes alpha 1
    Translucent, // SOFT_FADE: SoftFade() and the scene depth are available
    Distortion,  // SOFT_FADE and DISTORTION: writes a screen offset instead of a color
};

constexpr PixelShaderVariant GetPixelShaderVariant(BlendMode mode)
{
    switch (mode)
    {
    case BlendMode::Opaque:     return PixelShaderVariant::Opaque;
    case BlendMode::Distortion: return PixelShaderVariant::Distortion;
    default:                    return PixelShaderVariant::Translucent;
    }
}

// GLSL ES 3.00 for the translucent variants: soft particles against the scene depth.
inline constexpr std::string_view kSoftFadeGlsl = R"(
uniform highp sampler2D uSceneDepth;

// Distance from the camera plane of a depth buffer value.
float LinearDepth(float depth)
{
    return uDepthParams.x / (depth * uDepthParams.y + uDepthParams.z);
}

// Soft particles: 1 where the pixel is at least `fadeDistance` in front of the opaque scene
// behind it, down to 0 where it meets it; always 1 for a distance of 0.
float SoftFade(float fadeDistance)
{
    if (fadeDistance <= 0.0)
    {
        return 1.0;
    }
    float scene = LinearDepth(texelFetch(uSceneDepth, ivec2(gl_FragCoord.xy), 0).r);
    float self = LinearDepth(gl_FragCoord.z);
    return clamp((scene - self) / fadeDistance, 0.0, 1.0);
}
)";

// A GLSL ES 3.00 pixel shader from `body`: the source after the version line, the variant's
// defines, FrameConstants and (translucent variants) kSoftFadeGlsl, all at high precision. The
// body starts at medium precision and declares no default precision of its own.
inline std::string MakePixelShaderSource(std::string_view body, PixelShaderVariant variant)
{
    std::string source = "#version 300 es\n";
    switch (variant)
    {
    case PixelShaderVariant::Opaque:      source += "#define ALPHA_CUTOUT\n"; break;
    case PixelShaderVariant::Translucent: source += "#define SOFT_FADE\n"; break;
    case PixelShaderVariant::Distortion:  source += "#define SOFT_FADE\n#define DISTORTION\n"; break;
    }
    source += "precision highp float;\nprecision highp int;\n";
    source += PARTICLES_GLSL_FRAME_CONSTANTS;
    if (variant != PixelShaderVariant::Opaque)
    {
        source += kSoftFadeGlsl;
    }
    source += "precision mediump float;\n";
    source += body;
    return source;
}

// The texture bindings of a pipeline: `own` (the type's textures) and, for translucent
// variants, the scene depth.
template <size_t N>
struct PipelineTextures
{
    rhi::TextureBinding bindings[N + 1];
    size_t count = 0;

    std::span<const rhi::TextureBinding> Get() const { return { bindings, count }; }
};

template <size_t N>
PipelineTextures<N> MakePipelineTextures(const rhi::TextureBinding (&own)[N], BlendMode mode)
{
    PipelineTextures<N> textures;
    for (const rhi::TextureBinding& binding : own)
    {
        textures.bindings[textures.count++] = binding;
    }
    if (GetPixelShaderVariant(mode) != PixelShaderVariant::Opaque)
    {
        textures.bindings[textures.count++] = {
            .name = "uSceneDepth",
            .slot = kSceneDepthSlot,
            .sampler = { .filter = rhi::Filter::Nearest, .address = rhi::AddressMode::Clamp },
        };
    }
    return textures;
}

} // namespace particles
