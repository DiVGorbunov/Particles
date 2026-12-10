#pragma once

#include "render/ParticleTypeRenderer.h"

#include <array>
#include <cstdint>
#include <vector>

namespace particles {

// Draws SpriteRendererDesc emitters as camera-facing textured quads: one static quad, one
// instance per particle.
// - The sprite texture comes from the emitter's renderer desc (a soft dot when it has none),
//   and a flipbook texture is played frame by frame as the particle ages.
// - Camera-aligned quads are turned on screen by the particle's rotation.
// - With velocity alignment, a quad follows the particle's velocity and is stretched along it;
//   the rotation is not used then.
// - Alpha blending depends on draw order, so the particles of an alpha-blended emitter are
//   drawn back to front.
// The emitters of a frame share one dynamic instance buffer; consecutive emitters with the same
// blend mode and texture are merged into one draw call.
class SpriteRenderer final : public ParticleTypeRenderer
{
public:
    SpriteRenderer() = default;
    ~SpriteRenderer() override;

    std::string_view GetTypeId() const override { return SpriteRendererDesc::kTypeId; }

    bool Init(rhi::IDevice& device, GpuAssetCache& assets) override;
    void Shutdown() override;

    void BeginFrame(const Matrix4x4& view) override;
    uint32_t Submit(const EmitterInstance& emitter, const Matrix4x4& systemToWorld, bool canExtendLastBatch) override;
    void Upload() override;
    void DrawBatch(rhi::ICommandList& commands, rhi::BufferHandle frameConstants, uint32_t batch) override;

    uint32_t GetParticleCount() const override { return static_cast<uint32_t>(m_instanceData.size()); }

private:
    struct InstanceData
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float size = 0.0f;
        float vx = 0.0f; // world-space velocity; zero for camera-aligned sprites
        float vy = 0.0f;
        float vz = 0.0f;
        float stretch = 1.0f;
        float u0 = 0.0f; // current flipbook frame: top-left corner and size in UV
        float v0 = 0.0f;
        float du = 1.0f;
        float dv = 1.0f;
        float rotation = 0.0f; // radians, counter-clockwise on screen
        uint32_t color = 0;    // RGBA8
    };

    struct Batch
    {
        BlendMode blendMode = BlendMode::Additive;
        rhi::TextureHandle texture;
        uint32_t firstInstance = 0;
        uint32_t instanceCount = 0;
    };

    bool EnsureInstanceCapacity(uint32_t count);
    // Orders the instances from `firstInstance` to the end by distance from the camera,
    // farthest first.
    void SortBackToFront(uint32_t firstInstance);

    rhi::IDevice* m_device = nullptr;
    GpuAssetCache* m_assets = nullptr;

    rhi::BufferHandle m_quadVertices;
    rhi::BufferHandle m_quadIndices;
    rhi::BufferHandle m_instances;
    rhi::TextureHandle m_defaultTexture;
    rhi::ShaderHandle m_vertexShader;
    rhi::ShaderHandle m_pixelShader;       // blended draws
    rhi::ShaderHandle m_cutoutPixelShader; // opaque draws
    std::array<rhi::PipelineHandle, kBlendModeCount> m_pipelines{}; // indexed by BlendMode

    Matrix4x4 m_view;
    uint32_t m_instanceCapacity = 0;
    std::vector<InstanceData> m_instanceData;
    std::vector<Batch> m_batches;
};

} // namespace particles
