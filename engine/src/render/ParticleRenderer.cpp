#include "render/ParticleRenderer.h"

#include "particles/core/Matrix.h"
#include "particles/rhi/CommandList.h"
#include "particles/rhi/Device.h"
#include "particles/simulation/ParticleSystemInstance.h"
#include "render/FrameConstants.h"

#include <algorithm>
#include <cstddef>

namespace particles {

namespace {

// GLSL ES 3.00 for the WebGL2 backend. With DX12 these become HLSL compiled for both backends.
constexpr const char* kVertexShaderSource = "#version 300 es\n" PARTICLES_GLSL_FRAME_CONSTANTS R"(
layout(location = 0) in vec2 aCorner;   // quad corner, -0.5..0.5
layout(location = 1) in vec4 aInstance; // xyz: world position, w: size
layout(location = 2) in vec4 aColor;
layout(location = 3) in vec4 aVelocity; // xyz: world velocity, w: stretch (length / width)

out vec2 vCorner;
out vec4 vColor;

void main()
{
    vCorner = aCorner;
    vColor = aColor;

    // Billboard expanded in view space, so it always faces the camera. Its X axis follows the
    // velocity as seen on the view plane, and the quad is stretched along it.
    vec4 viewPosition = uView * vec4(aInstance.xyz, 1.0);
    vec3 viewVelocity = mat3(uView) * aVelocity.xyz;
    float speed = length(viewVelocity);
    float planarSpeed = length(viewVelocity.xy);
    vec2 axisX = planarSpeed > 1e-6 ? viewVelocity.xy / planarSpeed : vec2(1.0, 0.0);
    vec2 axisY = vec2(-axisX.y, axisX.x);

    // Flying towards or away from the camera foreshortens the streak.
    float facing = speed > 1e-6 ? planarSpeed / speed : 0.0;
    float stretch = 1.0 + (aVelocity.w - 1.0) * facing;

    viewPosition.xy += (axisX * (aCorner.x * stretch) + axisY * aCorner.y) * aInstance.w;
    gl_Position = uProjection * viewPosition;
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

constexpr float kQuadCorners[] = {
    -0.5f, -0.5f,
     0.5f, -0.5f,
     0.5f,  0.5f,
    -0.5f,  0.5f,
};
constexpr uint16_t kQuadIndices[] = { 0, 1, 2, 0, 2, 3 };

constexpr uint32_t kInitialInstanceCapacity = 1024;

constexpr rhi::BlendState ToBlendState(BlendMode mode)
{
    switch (mode)
    {
    case BlendMode::Additive:   return rhi::BlendState::Additive();
    case BlendMode::AlphaBlend: return rhi::BlendState::AlphaBlend();
    }
    return rhi::BlendState::Additive();
}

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

    if (!m_quadVertices || !m_quadIndices || !m_vertexShader || !m_pixelShader ||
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
        { .location = 1, .format = rhi::Format::RGBA32Float, .bufferSlot = 1, .offset = offsetof(InstanceData, x) },
        { .location = 2, .format = rhi::Format::RGBA8Unorm, .bufferSlot = 1, .offset = offsetof(InstanceData, color) },
        { .location = 3, .format = rhi::Format::RGBA32Float, .bufferSlot = 1, .offset = offsetof(InstanceData, vx) },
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
    pipeline.topology = rhi::PrimitiveTopology::TriangleList;
    // Typical particle setup: test against the scene depth, but never write it.
    pipeline.depthStencil = { .depthTestEnable = true, .depthWriteEnable = false,
                              .depthCompare = rhi::CompareOp::LessEqual };
    pipeline.colorFormat = device.GetSwapchainColorFormat();
    pipeline.depthFormat = device.GetSwapchainDepthFormat();

    // One pipeline per blend mode; everything else is shared.
    for (const BlendMode mode : { BlendMode::Additive, BlendMode::AlphaBlend })
    {
        pipeline.blend = ToBlendState(mode);
        pipeline.debugName = mode == BlendMode::Additive ? "ParticlesAdditive" : "ParticlesAlphaBlend";
        rhi::PipelineHandle& handle = m_pipelines[static_cast<size_t>(mode)];
        handle = device.CreatePipeline(pipeline);
        if (!handle)
        {
            Shutdown();
            return false;
        }
    }
    return true;
}

void ParticleRenderer::Shutdown()
{
    if (m_device == nullptr)
    {
        return;
    }

    for (rhi::PipelineHandle& pipeline : m_pipelines)
    {
        m_device->Destroy(pipeline);
        pipeline = {};
    }
    m_device->Destroy(m_vertexShader);
    m_device->Destroy(m_pixelShader);
    m_device->Destroy(m_instances);
    m_device->Destroy(m_quadIndices);
    m_device->Destroy(m_quadVertices);

    m_vertexShader = {};
    m_pixelShader = {};
    m_instances = {};
    m_quadIndices = {};
    m_quadVertices = {};
    m_instanceCapacity = 0;
    m_instanceData.clear();
    m_batches.clear();
    m_device = nullptr;
}

void ParticleRenderer::BeginFrame()
{
    m_instanceData.clear();
    m_batches.clear();
}

void ParticleRenderer::Submit(const EmitterInstance& emitter, const Matrix4x4& systemToWorld)
{
    const ParticleData& particles = emitter.GetParticles();
    if (particles.count == 0)
    {
        return;
    }

    // Local-space emitters simulate relative to their object; bring them into world space.
    // Scene objects have a uniform scale, so the length of any axis is that scale.
    const bool localSpace = emitter.GetAsset().simulationSpace == SimulationSpace::Local;
    const float systemScale = localSpace ? Length(systemToWorld.GetColumn(0)) : 1.0f;
    const auto firstInstance = static_cast<uint32_t>(m_instanceData.size());
    for (uint32_t i = 0; i < particles.count; ++i)
    {
        Float3 position = particles.position[i];
        Float3 velocity = particles.velocity[i];
        float size = particles.size[i];
        if (localSpace)
        {
            position = systemToWorld.TransformPoint(position);
            velocity = systemToWorld.TransformVector(velocity);
            size *= systemScale;
        }
        m_instanceData.push_back({
            .x = position.x, .y = position.y, .z = position.z, .size = size,
            .vx = velocity.x, .vy = velocity.y, .vz = velocity.z, .stretch = particles.stretch[i],
            .color = PackRGBA8(particles.color[i]),
        });
    }

    const BlendMode blendMode = emitter.GetAsset().renderer.blendMode;
    if (!m_batches.empty() && m_batches.back().blendMode == blendMode)
    {
        m_batches.back().instanceCount += particles.count;
    }
    else
    {
        m_batches.push_back({ blendMode, firstInstance, particles.count });
    }
}

void ParticleRenderer::Draw(rhi::ICommandList& commands, rhi::BufferHandle frameConstants)
{
    if (m_instanceData.empty() || m_device == nullptr)
    {
        return;
    }

    const auto instanceCount = static_cast<uint32_t>(m_instanceData.size());
    if (!EnsureInstanceCapacity(instanceCount))
    {
        return;
    }
    m_device->UpdateBuffer(m_instances, 0, m_instanceData.data(), instanceCount * sizeof(InstanceData));

    commands.SetVertexBuffer(0, m_quadVertices);
    commands.SetIndexBuffer(m_quadIndices, rhi::IndexFormat::UInt16);
    commands.SetUniformBuffer(kFrameConstantsSlot, frameConstants, 0, sizeof(FrameConstants));

    for (const Batch& batch : m_batches)
    {
        commands.SetPipeline(m_pipelines[static_cast<size_t>(batch.blendMode)]);
        // No first-instance parameter in the RHI: offset the instance buffer instead.
        commands.SetVertexBuffer(1, m_instances, batch.firstInstance * static_cast<uint32_t>(sizeof(InstanceData)));
        commands.DrawIndexed(6, batch.instanceCount);
    }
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
    return true;
}

} // namespace particles
