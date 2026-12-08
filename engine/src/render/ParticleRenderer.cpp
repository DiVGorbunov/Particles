#include "render/ParticleRenderer.h"

#include "particles/core/Log.h"
#include "particles/rhi/CommandList.h"
#include "particles/rhi/Device.h"
#include "simulation/ParticleEmitter.h"

#include <algorithm>
#include <cstddef>

namespace particles {

namespace {

// GLSL ES 3.00 for the WebGL2 backend. With DX12 these become HLSL compiled for both backends.
constexpr const char* kVertexShaderSource = R"(#version 300 es
layout(std140) uniform FrameConstants
{
    vec2 uWorldToClip; // world units -> clip space scale
    vec2 uPadding;
};

layout(location = 0) in vec2 aCorner;   // quad corner, -0.5..0.5
layout(location = 1) in vec3 aInstance; // xy: particle position, z: size
layout(location = 2) in vec4 aColor;

out vec2 vCorner;
out vec4 vColor;

void main()
{
    vCorner = aCorner;
    vColor = aColor;
    vec2 world = aInstance.xy + aCorner * aInstance.z;
    gl_Position = vec4(world * uWorldToClip, 0.0, 1.0);
}
)";

constexpr const char* kPixelShaderSource = R"(#version 300 es
precision mediump float;

in vec2 vCorner;
in vec4 vColor;

out vec4 outColor;

void main()
{
    // Soft round sprite without a texture: 1 at the center, 0 at the quad's inscribed circle.
    float falloff = clamp(1.0 - length(vCorner) * 2.0, 0.0, 1.0);
    outColor = vec4(vColor.rgb, vColor.a * falloff * falloff);
}
)";

struct FrameConstants
{
    float worldToClip[2];
    float padding[2];
};
static_assert(sizeof(FrameConstants) == 16, "must match the std140 layout of FrameConstants");

constexpr float kQuadCorners[] = {
    -0.5f, -0.5f,
     0.5f, -0.5f,
     0.5f,  0.5f,
    -0.5f,  0.5f,
};
constexpr uint16_t kQuadIndices[] = { 0, 1, 2, 0, 2, 3 };

constexpr uint32_t kInitialInstanceCapacity = 1024;

} // namespace

ParticleRenderer::~ParticleRenderer()
{
    Shutdown();
}

bool ParticleRenderer::Init(rhi::IDevice& device)
{
    m_device = &device;

    m_quadVertices = device.CreateBuffer({
        .usage = rhi::BufferUsage::Vertex,
        .memory = rhi::BufferMemory::Static,
        .size = sizeof(kQuadCorners),
        .initialData = kQuadCorners,
        .debugName = "ParticleQuadVertices",
    });
    m_quadIndices = device.CreateBuffer({
        .usage = rhi::BufferUsage::Index,
        .memory = rhi::BufferMemory::Static,
        .size = sizeof(kQuadIndices),
        .initialData = kQuadIndices,
        .debugName = "ParticleQuadIndices",
    });
    m_frameConstants = device.CreateBuffer({
        .usage = rhi::BufferUsage::Uniform,
        .memory = rhi::BufferMemory::Dynamic,
        .size = sizeof(FrameConstants),
        .debugName = "ParticleFrameConstants",
    });
    m_vertexShader = device.CreateShader({
        .stage = rhi::ShaderStage::Vertex,
        .source = kVertexShaderSource,
        .debugName = "ParticleVS",
    });
    m_pixelShader = device.CreateShader({
        .stage = rhi::ShaderStage::Pixel,
        .source = kPixelShaderSource,
        .debugName = "ParticlePS",
    });

    if (!m_quadVertices || !m_quadIndices || !m_frameConstants || !m_vertexShader || !m_pixelShader ||
        !EnsureInstanceCapacity(kInitialInstanceCapacity))
    {
        Shutdown();
        return false;
    }

    constexpr rhi::VertexBufferLayout vertexBuffers[] = {
        { .slot = 0, .stride = 2 * sizeof(float), .stepRate = rhi::VertexStepRate::PerVertex },
        { .slot = 1, .stride = sizeof(InstanceData), .stepRate = rhi::VertexStepRate::PerInstance },
    };
    constexpr rhi::VertexAttribute vertexAttributes[] = {
        { .location = 0, .format = rhi::Format::RG32Float, .bufferSlot = 0, .offset = 0 },
        { .location = 1, .format = rhi::Format::RGB32Float, .bufferSlot = 1, .offset = offsetof(InstanceData, x) },
        { .location = 2, .format = rhi::Format::RGBA8Unorm, .bufferSlot = 1, .offset = offsetof(InstanceData, color) },
    };
    constexpr rhi::UniformBufferBinding uniformBuffers[] = {
        { .name = "FrameConstants", .slot = 0 },
    };

    rhi::PipelineDesc pipeline;
    pipeline.vertexShader = m_vertexShader;
    pipeline.pixelShader = m_pixelShader;
    pipeline.vertexBuffers = vertexBuffers;
    pipeline.vertexAttributes = vertexAttributes;
    pipeline.uniformBuffers = uniformBuffers;
    pipeline.topology = rhi::PrimitiveTopology::TriangleList;
    // Typical particle setup: test against the scene depth, but never write it.
    pipeline.depthStencil = { .depthTestEnable = true, .depthWriteEnable = false,
                              .depthCompare = rhi::CompareOp::LessEqual };
    pipeline.blend = rhi::BlendState::Additive();
    pipeline.colorFormat = device.GetSwapchainColorFormat();
    pipeline.depthFormat = device.GetSwapchainDepthFormat();
    pipeline.debugName = "ParticlesAdditive";

    m_pipeline = device.CreatePipeline(pipeline);
    if (!m_pipeline)
    {
        Shutdown();
        return false;
    }
    return true;
}

void ParticleRenderer::Shutdown()
{
    if (m_device == nullptr)
    {
        return;
    }

    m_device->Destroy(m_pipeline);
    m_device->Destroy(m_vertexShader);
    m_device->Destroy(m_pixelShader);
    m_device->Destroy(m_instances);
    m_device->Destroy(m_frameConstants);
    m_device->Destroy(m_quadIndices);
    m_device->Destroy(m_quadVertices);

    m_pipeline = {};
    m_vertexShader = {};
    m_pixelShader = {};
    m_instances = {};
    m_frameConstants = {};
    m_quadIndices = {};
    m_quadVertices = {};
    m_instanceCapacity = 0;
    m_instanceData.clear();
    m_device = nullptr;
}

void ParticleRenderer::Draw(rhi::ICommandList& commands, std::span<const Particle> particles)
{
    if (particles.empty() || !m_pipeline)
    {
        return;
    }

    const auto count = static_cast<uint32_t>(particles.size());
    if (!EnsureInstanceCapacity(count))
    {
        return;
    }

    m_instanceData.clear();
    for (const Particle& particle : particles)
    {
        m_instanceData.push_back({ particle.position.x, particle.position.y, particle.size, PackRGBA8(particle.color) });
    }
    m_device->UpdateBuffer(m_instances, 0, m_instanceData.data(), count * sizeof(InstanceData));

    // The viewport is 2 world units tall; keep the aspect ratio of the swapchain.
    const Extent2D extent = m_device->GetSwapchainExtent();
    const float aspect = extent.height > 0 ? static_cast<float>(extent.width) / extent.height : 1.0f;
    const FrameConstants constants = { { 1.0f / aspect, 1.0f }, { 0.0f, 0.0f } };
    m_device->UpdateBuffer(m_frameConstants, 0, &constants, sizeof(constants));

    commands.SetPipeline(m_pipeline);
    commands.SetVertexBuffer(0, m_quadVertices);
    commands.SetVertexBuffer(1, m_instances);
    commands.SetIndexBuffer(m_quadIndices, rhi::IndexFormat::UInt16);
    commands.SetUniformBuffer(0, m_frameConstants, 0, sizeof(FrameConstants));
    commands.DrawIndexed(6, count);
}

bool ParticleRenderer::EnsureInstanceCapacity(uint32_t count)
{
    if (count <= m_instanceCapacity && m_instances)
    {
        return true;
    }

    const uint32_t capacity = std::max({ count, m_instanceCapacity * 2, kInitialInstanceCapacity });
    const rhi::BufferHandle instances = m_device->CreateBuffer({
        .usage = rhi::BufferUsage::Vertex,
        .memory = rhi::BufferMemory::Dynamic,
        .size = capacity * static_cast<uint32_t>(sizeof(InstanceData)),
        .debugName = "ParticleInstances",
    });
    if (!instances)
    {
        return false;
    }

    m_device->Destroy(m_instances);
    m_instances = instances;
    m_instanceCapacity = capacity;
    m_instanceData.reserve(capacity);
    return true;
}

} // namespace particles
