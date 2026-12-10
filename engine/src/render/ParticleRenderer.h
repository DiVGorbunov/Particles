#pragma once

#include "particles/core/Matrix.h"
#include "particles/rhi/Handle.h"
#include "render/ParticleTypeRenderer.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace particles {

class EmitterInstance;
class GpuAssetCache;

namespace rhi {
class ICommandList;
class IDevice;
} // namespace rhi

// Draws the particles of every emitter, each with the type renderer (sprites, ribbons, meshes)
// that matches the emitter's renderer desc, in two phases. Opaque emitters write depth and are
// drawn first, so nothing translucent behind them shows through; the translucent ones follow in
// the order they are submitted, across all types: Renderer submits particle systems from the
// farthest to the nearest, so alpha-blended effects in front cover the ones behind whatever
// they are drawn as.
class ParticleRenderer
{
public:
    ParticleRenderer();
    ~ParticleRenderer();

    ParticleRenderer(const ParticleRenderer&) = delete;
    ParticleRenderer& operator=(const ParticleRenderer&) = delete;

    // `assets` holds the GPU copies of asset images and meshes and outlives the renderer.
    bool Init(rhi::IDevice& device, GpuAssetCache& assets);
    void Shutdown();

    // Per frame: BeginFrame, Submit every emitter; then, inside the render pass, Upload,
    // DrawOpaque and (after the rest of the opaque scene) DrawTranslucent. `view` is the
    // frame's world -> view matrix; `systemToWorld` is the world matrix of the particle
    // system's scene object.
    void BeginFrame(const Matrix4x4& view);
    void Submit(const EmitterInstance& emitter, const Matrix4x4& systemToWorld);
    void Upload();
    void DrawOpaque(rhi::ICommandList& commands, rhi::BufferHandle frameConstants);
    void DrawTranslucent(rhi::ICommandList& commands, rhi::BufferHandle frameConstants);

    uint32_t GetParticleCount() const;
    uint32_t GetDrawCallCount() const
    {
        return static_cast<uint32_t>(m_opaqueDraws.size() + m_translucentDraws.size());
    }

private:
    // One draw call, in submission order.
    struct DrawItem
    {
        ParticleTypeRenderer* renderer = nullptr;
        uint32_t batch = 0;
    };

    ParticleTypeRenderer* FindTypeRenderer(std::string_view typeId) const;
    void DrawList(const std::vector<DrawItem>& draws, rhi::ICommandList& commands, rhi::BufferHandle frameConstants);

    rhi::IDevice* m_device = nullptr;
    std::vector<std::unique_ptr<ParticleTypeRenderer>> m_typeRenderers;
    std::vector<DrawItem> m_opaqueDraws;
    std::vector<DrawItem> m_translucentDraws;
    std::vector<std::string> m_reportedTypes; // types without a type renderer, reported once
};

} // namespace particles
