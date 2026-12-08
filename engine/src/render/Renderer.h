#pragma once

#include "particles/core/Math.h"
#include "particles/rhi/Handle.h"
#include "render/GridRenderer.h"
#include "render/ParticleRenderer.h"

#include <cstdint>

namespace particles {

class Scene;
struct FrameConstants;

namespace rhi {
class IDevice;
}

struct RenderStats
{
    uint32_t particleCount = 0;
    uint32_t drawCalls = 0;
};

// Backend-agnostic frame renderer on top of the RHI: collects what the scene wants drawn
// and decides which passes run. Today: one pass into the swapchain with the reference grid
// and the particles, seen from the scene's camera.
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
    FrameConstants ComputeFrameConstants(const Scene& scene) const;

    rhi::IDevice& m_device;
    rhi::BufferHandle m_frameConstants;
    GridRenderer m_gridRenderer;
    ParticleRenderer m_particleRenderer;
};

} // namespace particles
