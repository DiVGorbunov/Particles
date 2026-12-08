#pragma once

#include "particles/core/Math.h"
#include "render/ParticleRenderer.h"

#include <cstdint>

namespace particles {

class Scene;

namespace rhi {
class IDevice;
}

struct RenderStats
{
    uint32_t particleCount = 0;
    uint32_t drawCalls = 0;
};

// Backend-agnostic frame renderer on top of the RHI: collects what the scene wants drawn
// and decides which passes run. Today: one pass into the swapchain with particles.
class Renderer
{
public:
    explicit Renderer(rhi::IDevice& device);
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    bool Init();
    void Shutdown();

    RenderStats RenderFrame(const Scene& scene, const Color& clearColor);

private:
    rhi::IDevice& m_device;
    ParticleRenderer m_particleRenderer;
};

} // namespace particles
