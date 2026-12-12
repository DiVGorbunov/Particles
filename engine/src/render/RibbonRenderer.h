#pragma once

#include "render/ParticleTypeRenderer.h"

#include <array>
#include <cstdint>
#include <vector>

namespace particles {

// Draws RibbonRendererDesc emitters: the particles of an emitter, in spawn order, joined into
// one strip.
// - On the CPU: the particles become points of a center line (newest first), with
//   `subdivisions` more points between two particles on a Catmull-Rom curve; each point keeps
//   the particle's size (the strip's width), color and direction of the line there.
// - In the vertex shader: every point turns into two vertices, moved apart across the line
//   and the line of sight, so the strip faces the camera as much as it can.
// The emitters of a frame share one dynamic vertex buffer of triangles; consecutive emitters
// with the same blend mode and texture are merged into one draw call. Segments of one ribbon
// are not sorted, so an alpha-blended ribbon that crosses itself may blend in the wrong order.
class RibbonRenderer final : public ParticleTypeRenderer
{
public:
    RibbonRenderer() = default;
    ~RibbonRenderer() override;

    std::string_view GetTypeId() const override { return RibbonRendererDesc::kTypeId; }

    bool Init(rhi::IDevice& device, GpuAssetCache& assets) override;
    void Shutdown() override;

    void BeginFrame(const Matrix4x4& view) override;
    uint32_t Submit(const EmitterInstance& emitter, const Matrix4x4& systemToWorld, bool canExtendLastBatch) override;
    void Upload() override;
    void DrawBatch(rhi::ICommandList& commands, rhi::BufferHandle frameConstants, uint32_t batch,
                   ParticlePass pass) override;

    uint32_t GetParticleCount() const override { return m_particleCount; }

private:
    struct Vertex
    {
        float x = 0.0f; // world position on the ribbon's center line
        float y = 0.0f;
        float z = 0.0f;
        float halfWidth = 0.0f;
        float tx = 0.0f; // world direction of the center line here
        float ty = 0.0f;
        float tz = 0.0f;
        float u = 0.0f;    // texture U along the ribbon
        float side = 0.0f; // -1 or +1: the edge of the strip this vertex is on
        float softFade = 0.0f; // the renderer's soft fade distance and intensity
        float intensity = 1.0f;
        uint32_t color = 0; // RGBA8, sRGB
    };

    // A point of a ribbon's center line, in world space.
    struct Point
    {
        Float3 position;
        float size = 0.0f;
        Color color;
    };

    struct Batch
    {
        BlendMode blendMode = BlendMode::Additive;
        rhi::TextureHandle texture;
        uint32_t firstVertex = 0;
        uint32_t vertexCount = 0;
    };

    // Appends the triangles of the center line in m_curve.
    void AppendStrip(const RibbonRendererDesc& renderer);
    bool EnsureVertexCapacity(uint32_t count);

    rhi::IDevice* m_device = nullptr;
    GpuAssetCache* m_assets = nullptr;

    rhi::BufferHandle m_vertices;
    rhi::TextureHandle m_defaultTexture;
    rhi::ShaderHandle m_vertexShader;
    rhi::ShaderHandle m_pixelShader;       // blended draws
    rhi::ShaderHandle m_cutoutPixelShader; // opaque draws
    std::array<rhi::PipelineHandle, kBlendModeCount> m_pipelines{}; // indexed by BlendMode

    uint32_t m_vertexCapacity = 0;
    std::vector<Vertex> m_vertexData;
    std::vector<Batch> m_batches;
    uint32_t m_particleCount = 0;

    // Scratch space of Submit, kept to avoid allocations every frame.
    std::vector<Point> m_particlePoints;
    std::vector<Point> m_curve;
};

} // namespace particles
