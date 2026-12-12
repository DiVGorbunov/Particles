#pragma once

#include "particles/rhi/Descs.h"
#include "particles/simulation/Renderers.h"
#include "render/FrameConstants.h"
#include "render/Lighting.h"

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

// The pixel shader a draw uses: the blend mode's (GetPixelShaderVariant), or one of the passes
// that draw particles a second way (order-independent transparency, shadows).
enum class PixelShaderVariant : uint8_t
{
    Opaque,      // ALPHA_CUTOUT: discards pixels whose alpha is below 0.5, writes alpha 1
    Translucent, // SOFT_FADE: SoftFade() and the scene depth are available
    Distortion,  // SOFT_FADE and DISTORTION: writes a screen offset instead of a color
    // SOFT_FADE and OIT: alpha-blended, into the two targets of weighted blended OIT (see
    // kOitBlendState): output 0 is (rgb * a * w, a), output 1 is (a * w).
    Oit,
    // SHADOW_DENSITY: rendered from the sun, writes the density and its depth moments
    // (d, d z, d z^2), added up (see render/Lighting.h).
    ShadowDensity,
};
inline constexpr size_t kPixelShaderVariantCount = 5;

constexpr PixelShaderVariant GetPixelShaderVariant(BlendMode mode)
{
    switch (mode)
    {
    case BlendMode::Opaque:     return PixelShaderVariant::Opaque;
    case BlendMode::Distortion: return PixelShaderVariant::Distortion;
    default:                    return PixelShaderVariant::Translucent;
    }
}

// Whether the variant reads the scene depth (soft particles).
constexpr bool UsesSceneDepth(PixelShaderVariant variant)
{
    return variant == PixelShaderVariant::Translucent || variant == PixelShaderVariant::Distortion ||
           variant == PixelShaderVariant::Oit;
}

// Whether a draw of this variant can be lit (LIT: the lighting of render/Lighting.h).
constexpr bool CanBeLit(PixelShaderVariant variant)
{
    return variant == PixelShaderVariant::Opaque || variant == PixelShaderVariant::Translucent ||
           variant == PixelShaderVariant::Oit;
}

// Weighted blended OIT (McGuire and Bavoil, 2013) with one blend state for both targets: color
// adds up, alpha multiplies by (1 - a). Target 0 is cleared to (0, 0, 0, 1): its rgb sums the
// weighted colors, its alpha is the revealage (the share of the background still visible).
// Target 1's red sums the weights; its alpha is not written by the shader (0 keeps it).
inline constexpr rhi::BlendState kOitBlendState = {
    true, rhi::BlendFactor::One, rhi::BlendFactor::One, rhi::BlendOp::Add,
    rhi::BlendFactor::Zero, rhi::BlendFactor::OneMinusSrcAlpha, rhi::BlendOp::Add, rhi::ColorWrite::All,
};
inline constexpr rhi::Format kOitFormat = rhi::Format::RGBA16Float;

// Particle shadows add up densities and their moments.
inline constexpr rhi::BlendState kShadowDensityBlendState = {
    true, rhi::BlendFactor::One, rhi::BlendFactor::One, rhi::BlendOp::Add,
    rhi::BlendFactor::One, rhi::BlendFactor::One, rhi::BlendOp::Add, rhi::ColorWrite::All,
};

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
// defines, FrameConstants, kSoftFadeGlsl (variants that read the scene depth) and, when `lit`,
// LIT and kLightingGlsl, all at high precision. The body starts at medium precision and
// declares no default precision of its own.
inline std::string MakePixelShaderSource(std::string_view body, PixelShaderVariant variant, bool lit = false)
{
    std::string source = "#version 300 es\n";
    switch (variant)
    {
    case PixelShaderVariant::Opaque:        source += "#define ALPHA_CUTOUT\n"; break;
    case PixelShaderVariant::Translucent:   source += "#define SOFT_FADE\n"; break;
    case PixelShaderVariant::Distortion:    source += "#define SOFT_FADE\n#define DISTORTION\n"; break;
    case PixelShaderVariant::Oit:           source += "#define SOFT_FADE\n#define OIT\n"; break;
    case PixelShaderVariant::ShadowDensity: source += "#define SHADOW_DENSITY\n"; break;
    }
    lit = lit && CanBeLit(variant);
    if (lit)
    {
        source += "#define LIT\n";
    }
    source += "precision highp float;\nprecision highp int;\n";
    source += PARTICLES_GLSL_FRAME_CONSTANTS;
    if (UsesSceneDepth(variant))
    {
        source += kSoftFadeGlsl;
    }
    if (lit)
    {
        source += kLightingGlsl;
    }
    source += "precision mediump float;\n";
    source += body;
    return source;
}

// The texture bindings of a pipeline: `own` (the type's textures), the scene depth for variants
// that read it, and the lighting textures when lit.
template <size_t N>
struct PipelineTextures
{
    rhi::TextureBinding bindings[N + 1 + std::size(kLightingTextureBindings)];
    size_t count = 0;

    std::span<const rhi::TextureBinding> Get() const { return { bindings, count }; }
};

template <size_t N>
PipelineTextures<N> MakePipelineTextures(const rhi::TextureBinding (&own)[N], PixelShaderVariant variant,
                                         bool lit = false)
{
    PipelineTextures<N> textures;
    for (const rhi::TextureBinding& binding : own)
    {
        textures.bindings[textures.count++] = binding;
    }
    if (UsesSceneDepth(variant))
    {
        textures.bindings[textures.count++] = {
            .name = "uSceneDepth",
            .slot = kSceneDepthSlot,
            .sampler = { .filter = rhi::Filter::Nearest, .address = rhi::AddressMode::Clamp },
        };
    }
    if (lit && CanBeLit(variant))
    {
        for (const rhi::TextureBinding& binding : kLightingTextureBindings)
        {
            textures.bindings[textures.count++] = binding;
        }
    }
    return textures;
}

// The uniform blocks of a pipeline: `own` (FrameConstants and the type's blocks) and, when lit,
// LightingConstants.
template <size_t N>
struct PipelineUniformBuffers
{
    rhi::UniformBufferBinding bindings[N + 1];
    size_t count = 0;

    std::span<const rhi::UniformBufferBinding> Get() const { return { bindings, count }; }
};

template <size_t N>
PipelineUniformBuffers<N> MakePipelineUniformBuffers(const rhi::UniformBufferBinding (&own)[N],
                                                     PixelShaderVariant variant, bool lit)
{
    PipelineUniformBuffers<N> buffers;
    for (const rhi::UniformBufferBinding& binding : own)
    {
        buffers.bindings[buffers.count++] = binding;
    }
    if (lit && CanBeLit(variant))
    {
        buffers.bindings[buffers.count++] = { .name = "LightingConstants", .slot = kLightingSlot };
    }
    return buffers;
}

} // namespace particles
