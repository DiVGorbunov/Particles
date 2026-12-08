#pragma once

#include "particles/rhi/Handle.h"

#include <cstdint>
#include <span>
#include <vector>

namespace particles {

struct Particle;

namespace rhi {
class ICommandList;
class IDevice;
} // namespace rhi

// Draws particles as camera-facing quads: one static quad, one instance per particle,
// instance data streamed into a dynamic vertex buffer every frame.
class ParticleRenderer
{
public:
    ParticleRenderer() = default;
    ~ParticleRenderer();

    ParticleRenderer(const ParticleRenderer&) = delete;
    ParticleRenderer& operator=(const ParticleRenderer&) = delete;

    bool Init(rhi::IDevice& device);
    void Shutdown();

    // Must be called inside a render pass targeting the swapchain.
    void Draw(rhi::ICommandList& commands, std::span<const Particle> particles);

private:
    struct InstanceData
    {
        float x = 0.0f;
        float y = 0.0f;
        float size = 0.0f;
        uint32_t color = 0; // RGBA8
    };

    bool EnsureInstanceCapacity(uint32_t count);

    rhi::IDevice* m_device = nullptr;

    rhi::BufferHandle m_quadVertices;
    rhi::BufferHandle m_quadIndices;
    rhi::BufferHandle m_instances;
    rhi::BufferHandle m_frameConstants;
    rhi::ShaderHandle m_vertexShader;
    rhi::ShaderHandle m_pixelShader;
    rhi::PipelineHandle m_pipeline;

    uint32_t m_instanceCapacity = 0;
    std::vector<InstanceData> m_instanceData;
};

} // namespace particles
