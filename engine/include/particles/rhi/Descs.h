#pragma once

#include "particles/rhi/Handle.h"
#include "particles/rhi/Types.h"

#include <span>
#include <string_view>

namespace particles::rhi {

struct BufferDesc
{
    BufferUsage usage = BufferUsage::Vertex;
    BufferMemory memory = BufferMemory::Static;
    uint32_t size = 0;
    // Required for Static buffers; optional for Dynamic ones.
    const void* initialData = nullptr;
    std::string_view debugName;
};

// A 2D or 3D texture. Formats: RGBA8Unorm, RGBA8UnormSrgb, RGBA16Float, RGBA32Float, and for
// depth render targets D24UnormS8Uint and D32Float.
// - Sampled textures get their contents at creation and never change.
// - Render targets (`renderTarget`) are written by render passes (RenderPassDesc::colorTargets,
//   RenderPassDesc::depthTarget) or ICommandList::CopyTexture and read by later passes; float
//   ones need DeviceCaps::floatRenderTargets. Their contents start undefined: clear them in the
//   first pass that uses them.
// Shaders that read float textures with texelFetch must still sample them with Filter::Nearest:
// 32-bit float textures are not filterable everywhere. Depth textures are read the same way
// (texelFetch, Filter::Nearest): the red channel is the depth, 0..1.
struct TextureDesc
{
    TextureDimension dimension = TextureDimension::Texture2D;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t depth = 1; // slices of a 3D texture
    Format format = Format::RGBA8Unorm;
    // Tightly packed rows, top row first, then the next slice: bytes for RGBA8Unorm, 32-bit
    // floats for both float formats (RGBA16Float is converted). Required unless renderTarget.
    const void* initialData = nullptr;
    // Build the full mip chain from the top level (2D RGBA8Unorm only).
    bool generateMips = false;
    bool renderTarget = false;
    std::string_view debugName;
};

struct ShaderDesc
{
    ShaderStage stage = ShaderStage::Vertex;
    // Backend-specific source: GLSL ES 3.00 for WebGL2 (HLSL for DX12 later).
    std::string_view source;
    std::string_view debugName;
};

struct VertexBufferLayout
{
    uint32_t slot = 0; // Slot passed to ICommandList::SetVertexBuffer.
    uint32_t stride = 0;
    VertexStepRate stepRate = VertexStepRate::PerVertex;
};

// `location` is `layout(location = N)` in GLSL and semantic TEXCOORD<N> in HLSL.
struct VertexAttribute
{
    uint32_t location = 0;
    Format format = Format::Unknown;
    uint32_t bufferSlot = 0;
    uint32_t offset = 0;
};

// Connects a uniform block declared in the shaders to the slot used by
// ICommandList::SetUniformBuffer. WebGL2 needs the block name because GLSL ES 3.00
// has no layout(binding); in HLSL the slot is register(b<slot>).
struct UniformBufferBinding
{
    std::string_view name;
    uint32_t slot = 0;
};

struct SamplerState
{
    Filter filter = Filter::Linear;
    AddressMode address = AddressMode::Clamp;
};

// Connects a texture declared in the shaders to the slot used by ICommandList::SetTexture.
// The sampler is fixed per pipeline, like a static sampler in D3D12. WebGL2 finds the
// texture by the name of its sampler2D uniform; in HLSL the slot is register(t<slot>, s<slot>).
struct TextureBinding
{
    std::string_view name;
    uint32_t slot = 0;
    SamplerState sampler;
};

struct RasterizerState
{
    CullMode cullMode = CullMode::None;
    FrontFace frontFace = FrontFace::CounterClockwise;
};

struct DepthStencilState
{
    bool depthTestEnable = false;
    bool depthWriteEnable = false;
    CompareOp depthCompare = CompareOp::LessEqual;
};

struct BlendState
{
    bool enable = false;
    BlendFactor srcColor = BlendFactor::One;
    BlendFactor dstColor = BlendFactor::Zero;
    BlendOp colorOp = BlendOp::Add;
    BlendFactor srcAlpha = BlendFactor::One;
    BlendFactor dstAlpha = BlendFactor::Zero;
    BlendOp alphaOp = BlendOp::Add;
    uint8_t writeMask = ColorWrite::All;

    // Presets for the usual particle blend modes.
    static constexpr BlendState Opaque() { return {}; }

    static constexpr BlendState AlphaBlend()
    {
        return { true, BlendFactor::SrcAlpha, BlendFactor::OneMinusSrcAlpha, BlendOp::Add,
                 BlendFactor::One, BlendFactor::OneMinusSrcAlpha, BlendOp::Add, ColorWrite::All };
    }

    static constexpr BlendState PremultipliedAlpha()
    {
        return { true, BlendFactor::One, BlendFactor::OneMinusSrcAlpha, BlendOp::Add,
                 BlendFactor::One, BlendFactor::OneMinusSrcAlpha, BlendOp::Add, ColorWrite::All };
    }

    // Order-independent: particles drawn with it need no sorting.
    static constexpr BlendState Additive()
    {
        return { true, BlendFactor::SrcAlpha, BlendFactor::One, BlendOp::Add,
                 BlendFactor::Zero, BlendFactor::One, BlendOp::Add, ColorWrite::All };
    }

    static constexpr BlendState Multiply()
    {
        return { true, BlendFactor::DstColor, BlendFactor::Zero, BlendOp::Add,
                 BlendFactor::Zero, BlendFactor::One, BlendOp::Add, ColorWrite::All };
    }
};

// Immutable pipeline state object: everything a draw needs except bound resources
// and dynamic state (viewport, scissor). Alpha test is not part of it: shaders discard.
struct PipelineDesc
{
    ShaderHandle vertexShader;
    ShaderHandle pixelShader;

    std::span<const VertexBufferLayout> vertexBuffers;
    std::span<const VertexAttribute> vertexAttributes;
    std::span<const UniformBufferBinding> uniformBuffers;
    std::span<const TextureBinding> textures;

    PrimitiveTopology topology = PrimitiveTopology::TriangleList;
    RasterizerState rasterizer;
    DepthStencilState depthStencil;
    BlendState blend;

    // Formats of the targets the pipeline renders into (D3D12 bakes them into the PSO).
    Format colorFormat = Format::Unknown;
    Format depthFormat = Format::Unknown;

    std::string_view debugName;
};

// A pass renders into the swapchain back buffer and its depth buffer, or into up to
// kMaxColorTargets render target textures of one size, with an optional depth render target
// of the same size. Pixel shader output N goes to colorTargets[N].
//
// Texture targets keep the RHI's top-left convention: viewport and scissor row 0 is the
// texture's first row in memory, the one texelFetch reads at y = 0. A pixel shader that reads
// a texture of its target's size at its own pixel (texelFetch at the fragment coordinate) gets
// the texel under it on every backend.
//
// A texture cannot be read by a pass that renders into it: copy it first (CopyTexture).
struct RenderPassDesc
{
    // Empty: the swapchain, unless there is a depth target (a depth-only pass, e.g. a shadow map).
    std::span<const TextureHandle> colorTargets;
    LoadOp colorLoadOp = LoadOp::Clear;          // applies to every color target
    Color clearColor{};
    TextureHandle depthTarget{};        // texture targets only; null: no depth
    LoadOp depthLoadOp = LoadOp::Clear; // ignored without a depth buffer
    float clearDepth = 1.0f;
    std::string_view debugName;
};

} // namespace particles::rhi
