#include "render/GridRenderer.h"

#include "particles/core/Math.h"
#include "particles/rhi/CommandList.h"
#include "particles/rhi/Device.h"
#include "render/FrameConstants.h"
#include "render/SceneTargets.h"

#include <cmath>
#include <cstddef>
#include <vector>

namespace particles {

namespace {

constexpr float kHalfExtent = 5.0f; // the grid covers [-5, 5] on X and Z
constexpr float kCellSize = 0.5f;

constexpr Color kMinorLineColor = { 0.35f, 0.38f, 0.45f, 0.35f };
constexpr Color kMajorLineColor = { 0.45f, 0.49f, 0.58f, 0.6f }; // every whole unit
constexpr Color kAxisXColor = { 0.85f, 0.3f, 0.3f, 0.9f };
constexpr Color kAxisZColor = { 0.3f, 0.45f, 0.9f, 0.9f };

constexpr const char* kVertexShaderSource =
    "#version 300 es\n" PARTICLES_GLSL_FRAME_CONSTANTS PARTICLES_GLSL_COLOR R"(
layout(location = 0) in vec3 aPosition;
layout(location = 1) in vec4 aColor;

out vec4 vColor;
out vec2 vPlanePosition;

void main()
{
    vColor = vec4(SrgbToLinear(aColor.rgb), aColor.a);
    vPlanePosition = aPosition.xz;
    gl_Position = uProjection * (uView * vec4(aPosition, 1.0));
}
)";

constexpr const char* kPixelShaderSource = R"(#version 300 es
precision mediump float;

// Lines fade out between these distances from the origin; kFadeEnd matches kHalfExtent.
const float kFadeStart = 3.0;
const float kFadeEnd = 5.0;

in vec4 vColor;
in vec2 vPlanePosition;

out vec4 outColor;

void main()
{
    float fade = 1.0 - smoothstep(kFadeStart, kFadeEnd, length(vPlanePosition));
    outColor = vec4(vColor.rgb, vColor.a * fade);
}
)";

struct GridVertex
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    uint32_t color = 0; // RGBA8
};

std::vector<GridVertex> BuildGridLines()
{
    std::vector<GridVertex> vertices;
    const int halfCells = static_cast<int>(std::lround(kHalfExtent / kCellSize));

    const auto addLine = [&](const Float3& from, const Float3& to, const Color& color) {
        const uint32_t packed = PackRGBA8(color);
        vertices.push_back({ from.x, from.y, from.z, packed });
        vertices.push_back({ to.x, to.y, to.z, packed });
    };

    for (int i = -halfCells; i <= halfCells; ++i)
    {
        const float offset = static_cast<float>(i) * kCellSize;
        const bool major = std::fmod(std::abs(offset), 1.0f) < 1e-4f;
        const Color& color = major ? kMajorLineColor : kMinorLineColor;

        // The axes are drawn separately on top; skip the lines they replace.
        if (i != 0)
        {
            addLine({ -kHalfExtent, 0.0f, offset }, { kHalfExtent, 0.0f, offset }, color); // along X
            addLine({ offset, 0.0f, -kHalfExtent }, { offset, 0.0f, kHalfExtent }, color); // along Z
        }
    }
    addLine({ -kHalfExtent, 0.0f, 0.0f }, { kHalfExtent, 0.0f, 0.0f }, kAxisXColor);
    addLine({ 0.0f, 0.0f, -kHalfExtent }, { 0.0f, 0.0f, kHalfExtent }, kAxisZColor);
    return vertices;
}

} // namespace

GridRenderer::~GridRenderer()
{
    Shutdown();
}

bool GridRenderer::Init(rhi::IDevice& device)
{
    m_device = &device;

    const std::vector<GridVertex> vertices = BuildGridLines();
    m_vertexCount = static_cast<uint32_t>(vertices.size());

    m_vertices = device.CreateBuffer({
        .usage = rhi::BufferUsage::Vertex,
        .memory = rhi::BufferMemory::Static,
        .size = m_vertexCount * static_cast<uint32_t>(sizeof(GridVertex)),
        .initialData = vertices.data(),
        .debugName = "GridVertices",
    });
    m_vertexShader = device.CreateShader({
        .stage = rhi::ShaderStage::Vertex,
        .source = kVertexShaderSource,
        .debugName = "GridVS",
    });
    m_pixelShader = device.CreateShader({
        .stage = rhi::ShaderStage::Pixel,
        .source = kPixelShaderSource,
        .debugName = "GridPS",
    });
    if (!m_vertices || !m_vertexShader || !m_pixelShader)
    {
        Shutdown();
        return false;
    }

    constexpr rhi::VertexBufferLayout vertexBuffers[] = {
        { .slot = 0, .stride = sizeof(GridVertex), .stepRate = rhi::VertexStepRate::PerVertex },
    };
    constexpr rhi::VertexAttribute vertexAttributes[] = {
        { .location = 0, .format = rhi::Format::RGB32Float, .bufferSlot = 0, .offset = offsetof(GridVertex, x) },
        { .location = 1, .format = rhi::Format::RGBA8Unorm, .bufferSlot = 0, .offset = offsetof(GridVertex, color) },
    };
    constexpr rhi::UniformBufferBinding uniformBuffers[] = {
        { .name = "FrameConstants", .slot = kFrameConstantsSlot },
    };

    rhi::PipelineDesc pipeline;
    pipeline.vertexShader = m_vertexShader;
    pipeline.pixelShader = m_pixelShader;
    pipeline.vertexBuffers = vertexBuffers;
    pipeline.vertexAttributes = vertexAttributes;
    pipeline.uniformBuffers = uniformBuffers;
    pipeline.topology = rhi::PrimitiveTopology::LineList;
    // The grid is drawn after the opaque meshes (its lines blend over them) and before the
    // translucent particles; it writes depth, so translucent particles below the floor end up
    // behind it. Soft particles do not fade at its lines: it is drawn after the scene depth is
    // copied for them.
    pipeline.depthStencil = { .depthTestEnable = true, .depthWriteEnable = true,
                              .depthCompare = rhi::CompareOp::LessEqual };
    pipeline.blend = rhi::BlendState::AlphaBlend();
    pipeline.colorFormat = GetSceneColorFormat(device.GetCaps());
    pipeline.depthFormat = kSceneDepthFormat;
    pipeline.debugName = "Grid";

    m_pipeline = device.CreatePipeline(pipeline);
    if (!m_pipeline)
    {
        Shutdown();
        return false;
    }
    return true;
}

void GridRenderer::Shutdown()
{
    if (m_device == nullptr)
    {
        return;
    }

    m_device->Destroy(m_pipeline);
    m_device->Destroy(m_vertexShader);
    m_device->Destroy(m_pixelShader);
    m_device->Destroy(m_vertices);

    m_pipeline = {};
    m_vertexShader = {};
    m_pixelShader = {};
    m_vertices = {};
    m_vertexCount = 0;
    m_device = nullptr;
}

void GridRenderer::Draw(rhi::ICommandList& commands, rhi::BufferHandle frameConstants)
{
    if (!m_pipeline)
    {
        return;
    }

    commands.SetPipeline(m_pipeline);
    commands.SetVertexBuffer(0, m_vertices);
    commands.SetUniformBuffer(kFrameConstantsSlot, frameConstants, 0, sizeof(FrameConstants));
    commands.Draw(m_vertexCount);
}

} // namespace particles
