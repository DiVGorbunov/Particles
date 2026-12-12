#pragma once

#include "render/MeshDrawer.h"
#include "render/ParticleTypeRenderer.h"

#include <cstdint>
#include <vector>

namespace particles {

// Draws emitters whose renderer is a MeshRendererDesc: a copy of the mesh per particle, at the
// particle's position, scaled by its size, turned by its rotation (about the spin axis, or
// about the velocity) and tinted by its color. The copies are drawn instanced by a MeshDrawer;
// those of an alpha-blended emitter are sorted back to front.
class MeshParticleRenderer final : public ParticleTypeRenderer
{
public:
    MeshParticleRenderer() = default;
    ~MeshParticleRenderer() override;

    std::string_view GetTypeId() const override { return MeshRendererDesc::kTypeId; }

    bool Init(rhi::IDevice& device, GpuAssetCache& assets) override;
    void Shutdown() override;

    void BeginFrame(const Matrix4x4& view) override;
    uint32_t Submit(const EmitterInstance& emitter, const Matrix4x4& systemToWorld, bool canExtendLastBatch) override;
    void Upload() override;
    void DrawBatch(rhi::ICommandList& commands, rhi::BufferHandle frameConstants, uint32_t batch,
                   ParticlePass pass) override;
    // Opaque mesh particles cast sun shadows.
    bool SupportsPass(ParticlePass pass) const override
    {
        return pass == ParticlePass::Scene || pass == ParticlePass::ShadowDepth;
    }

    uint32_t GetParticleCount() const override { return m_drawer.GetInstanceCount(); }

private:
    MeshDrawer m_drawer;
    Matrix4x4 m_view;
    std::vector<MeshInstance> m_instances; // scratch space of Submit
};

} // namespace particles
