#pragma once

#include "particles/rhi/Handle.h"
#include "particles/simulation/ParticleSystemAsset.h"

#include <array>
#include <cstdint>
#include <vector>

namespace particles {

class EmitterInstance;
struct Matrix4x4;

namespace rhi {
class ICommandList;
class IDevice;
} // namespace rhi

// Draws particles as camera-facing quads: one static quad, one instance per particle.
// A quad is aligned with the particle's velocity and stretched along it by `stretch`.
// Emitters submitted during a frame share one dynamic instance buffer; consecutive
// emitters with the same blend mode are merged into one draw call.
class ParticleRenderer
{
public:
    ParticleRenderer() = default;
    ~ParticleRenderer();

    ParticleRenderer(const ParticleRenderer&) = delete;
    ParticleRenderer& operator=(const ParticleRenderer&) = delete;

    bool Init(rhi::IDevice& device);
    void Shutdown();

    // Per frame: BeginFrame, Submit every emitter, then Draw inside the render pass.
    // `systemToWorld` is the world matrix of the particle system's scene object.
    void BeginFrame();
    void Submit(const EmitterInstance& emitter, const Matrix4x4& systemToWorld);
    void Draw(rhi::ICommandList& commands, rhi::BufferHandle frameConstants);

    uint32_t GetParticleCount() const { return static_cast<uint32_t>(m_instanceData.size()); }
    uint32_t GetDrawCallCount() const { return static_cast<uint32_t>(m_batches.size()); }

private:
    struct InstanceData
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float size = 0.0f;
        float vx = 0.0f; // world-space velocity
        float vy = 0.0f;
        float vz = 0.0f;
        float stretch = 1.0f;
        uint32_t color = 0; // RGBA8
    };

    struct Batch
    {
        BlendMode blendMode = BlendMode::Additive;
        uint32_t firstInstance = 0;
        uint32_t instanceCount = 0;
    };

    static constexpr size_t kBlendModeCount = 2;

    bool EnsureInstanceCapacity(uint32_t count);

    rhi::IDevice* m_device = nullptr;

    rhi::BufferHandle m_quadVertices;
    rhi::BufferHandle m_quadIndices;
    rhi::BufferHandle m_instances;
    rhi::ShaderHandle m_vertexShader;
    rhi::ShaderHandle m_pixelShader;
    std::array<rhi::PipelineHandle, kBlendModeCount> m_pipelines{}; // indexed by BlendMode

    uint32_t m_instanceCapacity = 0;
    std::vector<InstanceData> m_instanceData;
    std::vector<Batch> m_batches;
};

} // namespace particles
