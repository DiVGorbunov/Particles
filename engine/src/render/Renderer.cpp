#include "render/Renderer.h"

#include "particles/rhi/CommandList.h"
#include "particles/rhi/Device.h"
#include "particles/scene/ParticleSystemComponent.h"
#include "particles/scene/Scene.h"

namespace particles {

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
    return m_particleRenderer.Init(m_device);
}

void Renderer::Shutdown()
{
    m_particleRenderer.Shutdown();
}

RenderStats Renderer::RenderFrame(const Scene& scene, const Color& clearColor)
{
    // Collect: every emitter of every particle system, in scene order.
    m_particleRenderer.BeginFrame();
    for (const auto& object : scene.GetObjects())
    {
        if (const auto* particleSystem = object->GetComponent<ParticleSystemComponent>())
        {
            const Transform systemToWorld = object->GetWorldTransform();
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

    commands->BeginRenderPass({
        .colorLoadOp = rhi::LoadOp::Clear,
        .clearColor = clearColor,
        .depthLoadOp = rhi::LoadOp::Clear,
        .clearDepth = 1.0f,
        .debugName = "Main",
    });
    m_particleRenderer.Draw(*commands);
    commands->EndRenderPass();

    m_device.EndFrame();

    return { m_particleRenderer.GetParticleCount(), m_particleRenderer.GetDrawCallCount() };
}

} // namespace particles
