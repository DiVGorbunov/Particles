#include "render/Renderer.h"

#include "particles/rhi/CommandList.h"
#include "particles/rhi/Device.h"
#include "particles/scene/CameraComponent.h"
#include "particles/scene/ParticleSystemComponent.h"
#include "particles/scene/Scene.h"
#include "render/FrameConstants.h"

namespace particles {

namespace {

// Where the scene is viewed from when it has no camera.
constexpr Transform kFallbackCameraPlacement = { .position = { 0.0f, 1.0f, 5.0f } };

} // namespace

Renderer::Renderer(rhi::IDevice& device)
    : m_device(device)
{
}

Renderer::~Renderer()
{
    Shutdown();
}

bool Renderer::Init()
{
    m_frameConstants = m_device.CreateBuffer({
        .usage = rhi::BufferUsage::Uniform,
        .memory = rhi::BufferMemory::Dynamic,
        .size = sizeof(FrameConstants),
        .debugName = "FrameConstants",
    });
    return m_frameConstants && m_gridRenderer.Init(m_device) && m_particleRenderer.Init(m_device);
}

void Renderer::Shutdown()
{
    m_particleRenderer.Shutdown();
    m_gridRenderer.Shutdown();
    m_device.Destroy(m_frameConstants);
    m_frameConstants = {};
}

RenderStats Renderer::RenderFrame(const Scene& scene, const Color& clearColor)
{
    // Collect: every emitter of every particle system, in scene order.
    m_particleRenderer.BeginFrame();
    for (const auto& object : scene.GetObjects())
    {
        if (const auto* particleSystem = object->GetComponent<ParticleSystemComponent>())
        {
            const Matrix4x4 systemToWorld = object->GetWorldMatrix();
            for (const EmitterInstance& emitter : particleSystem->GetInstance().GetEmitters())
            {
                m_particleRenderer.Submit(emitter, systemToWorld);
            }
        }
    }

    rhi::ICommandList* commands = m_device.BeginFrame();
    if (commands == nullptr)
    {
        return {};
    }

    const FrameConstants constants = ComputeFrameConstants(scene);
    m_device.UpdateBuffer(m_frameConstants, 0, &constants, sizeof(constants));

    commands->BeginRenderPass({
        .colorLoadOp = rhi::LoadOp::Clear,
        .clearColor = clearColor,
        .depthLoadOp = rhi::LoadOp::Clear,
        .clearDepth = 1.0f,
        .debugName = "Main",
    });
    m_gridRenderer.Draw(*commands, m_frameConstants);
    m_particleRenderer.Draw(*commands, m_frameConstants);
    commands->EndRenderPass();

    m_device.EndFrame();

    return {
        .particleCount = m_particleRenderer.GetParticleCount(),
        .drawCalls = m_gridRenderer.GetDrawCallCount() + m_particleRenderer.GetDrawCallCount(),
    };
}

FrameConstants Renderer::ComputeFrameConstants(const Scene& scene) const
{
    const Extent2D extent = m_device.GetSwapchainExtent();
    const float aspectRatio = extent.height > 0 ? static_cast<float>(extent.width) / extent.height : 1.0f;
    const ClipDepthRange depthRange =
        m_device.GetCaps().clipSpaceDepthZeroToOne ? ClipDepthRange::ZeroToOne : ClipDepthRange::NegativeOneToOne;

    FrameConstants constants;
    if (const CameraComponent* camera = scene.FindCamera())
    {
        constants.view = camera->GetViewMatrix();
        constants.projection = camera->GetProjectionMatrix(aspectRatio, depthRange);
    }
    else
    {
        constants.view = CameraComponent::MakeViewMatrix(kFallbackCameraPlacement);
        constants.projection = CameraProjection{}.GetMatrix(aspectRatio, depthRange);
    }
    return constants;
}

} // namespace particles
