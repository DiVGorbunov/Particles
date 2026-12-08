#pragma once

#include "particles/core/Math.h"
#include "render/ParticleRenderer.h"

namespace particles {

class ParticleEmitter;

namespace rhi {
class IDevice;
}

// Backend-agnostic frame renderer on top of the RHI: decides which passes run and
// which sub-renderers draw in them. Today: one pass into the swapchain with particles.
class Renderer
{
public:
    explicit Renderer(rhi::IDevice& device);
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    bool Init();
    void Shutdown();

    void RenderFrame(const ParticleEmitter& emitter, const Color& clearColor);

private:
    rhi::IDevice& m_device;
    ParticleRenderer m_particleRenderer;
};

} // namespace particles
