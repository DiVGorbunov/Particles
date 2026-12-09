#pragma once

#include "particles/core/Matrix.h"
#include "particles/rhi/Handle.h"
#include "particles/simulation/ParticleSystemAsset.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace particles {

class EmitterInstance;
struct Image;

namespace rhi {
class ICommandList;
class IDevice;
} // namespace rhi

// Draws particles as camera-facing textured quads: one static quad, one instance per particle.
// - The sprite texture comes from the emitter's renderer desc (a soft dot when it has none),
//   and a flipbook texture is played frame by frame as the particle ages.
// - Camera-aligned quads are turned on screen by the particle's rotation.
// - With velocity alignment, a quad follows the particle's velocity and is stretched along it;
//   the rotation is not used then.
// - Alpha blending depends on draw order, so the particles of an alpha-blended emitter are
//   drawn back to front. Emitters are drawn in the order they are submitted (Renderer
//   submits particle systems from the farthest to the nearest).
// Emitters submitted during a frame share one dynamic instance buffer; consecutive emitters
// with the same blend mode and texture are merged into one draw call.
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
    // `view` is the frame's world -> view matrix (it orders alpha-blended particles);
    // `systemToWorld` is the world matrix of the particle system's scene object.
    void BeginFrame(const Matrix4x4& view);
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

    // GPU copy of an Image, kept while some asset still references the image.
    struct CachedTexture
    {
        std::shared_ptr<const Image> image;
        rhi::TextureHandle handle; // null if the image could not be uploaded
    };

    static constexpr size_t kBlendModeCount = 2;

    bool EnsureInstanceCapacity(uint32_t count);
    // The texture to draw `image` with: its GPU copy, or the default dot if there is none.
    rhi::TextureHandle GetTexture(const std::shared_ptr<const Image>& image);
    void ReleaseUnusedTextures();
    // Orders the instances from `firstInstance` to the end by distance from the camera,
    // farthest first.
    void SortBackToFront(uint32_t firstInstance);

    rhi::IDevice* m_device = nullptr;

    rhi::BufferHandle m_quadVertices;
    rhi::BufferHandle m_quadIndices;
    rhi::BufferHandle m_instances;
    rhi::TextureHandle m_defaultTexture;
    rhi::ShaderHandle m_vertexShader;
    rhi::ShaderHandle m_pixelShader;
    std::array<rhi::PipelineHandle, kBlendModeCount> m_pipelines{}; // indexed by BlendMode

    std::vector<CachedTexture> m_textures;

    Matrix4x4 m_view;
    uint32_t m_instanceCapacity = 0;
    std::vector<InstanceData> m_instanceData;
    std::vector<Batch> m_batches;
};

} // namespace particles
