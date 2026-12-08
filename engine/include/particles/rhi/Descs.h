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

// 2D texture whose contents are given at creation and never change.
struct TextureDesc
{
    uint32_t width = 0;
    uint32_t height = 0;
    Format format = Format::RGBA8Unorm; // the only texture format so far
    // Required: tightly packed rows, top row first.
    const void* initialData = nullptr;
    // Build the full mip chain from the top level.
    bool generateMips = false;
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

// For now passes render into the swapchain back buffer; texture targets come later.
struct RenderPassDesc
{
    LoadOp colorLoadOp = LoadOp::Clear;
    Color clearColor;
    LoadOp depthLoadOp = LoadOp::Clear;
    float clearDepth = 1.0f;
    std::string_view debugName;
};

} // namespace particles::rhi
