#pragma once

#include "particles/core/Matrix.h"
#include "particles/rhi/Descs.h"
#include "particles/rhi/Handle.h"
#include "particles/simulation/ParticleSystemAsset.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace particles {

class EmitterInstance;
class ParticleTextureCache;

namespace rhi {
class ICommandList;
class IDevice;
} // namespace rhi

// Draws the emitters of one renderer type (SpriteRendererDesc, RibbonRendererDesc, ...); the
// render-side half of a type in the registry of Renderers.h. ParticleRenderer owns one per
// type and hands each emitter to the one whose GetTypeId() matches the emitter's renderer.
//
// Per frame: BeginFrame; Submit every emitter of the type, which returns the batch that draws
// it; then, inside the render pass, Upload once and DrawBatch in the order ParticleRenderer
// keeps across all types, so alpha-blended emitters of different types still draw back to front.
// A batch is one draw call, and must set all the state it draws with: batches of other types
// may run in between.
class ParticleTypeRenderer
{
public:
    static constexpr uint32_t kNoBatch = ~0u;

    virtual ~ParticleTypeRenderer() = default;

    ParticleTypeRenderer(const ParticleTypeRenderer&) = delete;
    ParticleTypeRenderer& operator=(const ParticleTypeRenderer&) = delete;

    // Id of the RendererDesc type this draws (RendererType::id).
    virtual std::string_view GetTypeId() const = 0;

    // `textures` holds the GPU copies of asset images and outlives the renderer.
    virtual bool Init(rhi::IDevice& device, ParticleTextureCache& textures) = 0;
    virtual void Shutdown() = 0;

    // `view` is the frame's world -> view matrix.
    virtual void BeginFrame(const Matrix4x4& view) = 0;
    // Adds the particles of `emitter`, whose renderer has this type; `systemToWorld` places its
    // particle system. Returns the batch that draws them, or kNoBatch if there is nothing to
    // draw. With `canExtendLastBatch`, the emitter submitted just before went to this renderer,
    // so this one may join its batch (and return the same batch).
    virtual uint32_t Submit(const EmitterInstance& emitter, const Matrix4x4& systemToWorld,
                            bool canExtendLastBatch) = 0;
    // Uploads the frame's geometry; called once per frame before any DrawBatch.
    virtual void Upload() = 0;
    virtual void DrawBatch(rhi::ICommandList& commands, rhi::BufferHandle frameConstants, uint32_t batch) = 0;

    virtual uint32_t GetParticleCount() const = 0;

protected:
    ParticleTypeRenderer() = default;
};

// ---------------------------------------------------------------------------------------------
// Helpers shared by the type renderers.
// ---------------------------------------------------------------------------------------------

inline constexpr size_t kBlendModeCount = 2;

constexpr rhi::BlendState ToBlendState(BlendMode mode)
{
    switch (mode)
    {
    case BlendMode::Additive:   return rhi::BlendState::Additive();
    case BlendMode::AlphaBlend: return rhi::BlendState::AlphaBlend();
    }
    return rhi::BlendState::Additive();
}

// The space an emitter's particle positions are in, and how to bring them to world space.
struct ParticleSpace
{
    bool local = false;  // Local simulation space: positions are in the emitter's own space
    Matrix4x4 toWorld;   // emitter space -> world, when local
    float scale = 1.0f;  // uniform scale of toWorld, for sizes
};

inline ParticleSpace GetParticleSpace(const EmitterAsset& asset, const Matrix4x4& systemToWorld)
{
    ParticleSpace space;
    space.local = asset.simulationSpace == SimulationSpace::Local;
    if (space.local)
    {
        // The emitter's placement inside its object, then the object's. Scene objects have a
        // uniform scale, so the length of any axis is that scale.
        space.toWorld = systemToWorld * asset.GetLocalTransform().ToMatrix();
        space.scale = Length(space.toWorld.GetColumn(0));
    }
    return space;
}

} // namespace particles
