#include "render/Renderer.h"

#include "particles/rhi/CommandList.h"
#include "particles/rhi/Device.h"
#include "simulation/ParticleEmitter.h"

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

void Renderer::RenderFrame(const ParticleEmitter& emitter, const Color& clearColor)
{
    rhi::ICommandList* commands = m_device.BeginFrame();
    if (commands == nullptr)
    {
        return;
    }

    commands->BeginRenderPass({
        .colorLoadOp = rhi::LoadOp::Clear,
        .clearColor = clearColor,
        .depthLoadOp = rhi::LoadOp::Clear,
        .clearDepth = 1.0f,
        .debugName = "Main",
    });
    m_particleRenderer.Draw(*commands, emitter.GetParticles());
    commands->EndRenderPass();

    m_device.EndFrame();
}

} // namespace particles
