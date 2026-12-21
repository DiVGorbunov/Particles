#pragma once

#include "particles/core/Matrix.h"
#include "particles/rhi/Handle.h"
#include "render/ParticleTypeRenderer.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace particles {

class EmitterInstance;
class GpuAssetCache;
class GpuParticleRenderer;
class LightModule;

// A point light carried by a particle (Light module), in world space.
struct ParticleLight
{
    Float3 position;
    float radius = 0.0f;
    Float3 color; // linear, times the intensity
};

struct DepthRange
{
    float nearest = 0.0f;
    float farthest = 0.0f;
};

namespace rhi {
class ICommandList;
class IDevice;
} // namespace rhi

// Draws the particles of every emitter, each with the type renderer (sprites, ribbons, meshes)
// that matches the emitter's renderer desc, in three phases. Opaque emitters write depth and are
// drawn first, so nothing translucent behind them shows through; the translucent ones follow in
// the order they are submitted, across all types: Renderer submits particle systems from the
// farthest to the nearest, so alpha-blended effects in front cover the ones behind whatever
// they are drawn as. Distortion emitters are drawn last, into the distortion buffer.
//
// Emitters simulated on the GPU all go to GpuParticleRenderer, which draws them as sprites and
// runs their simulation in passes of its own before the main pass (Simulate).
//
// Besides those phases, batches are drawn in the passes of render/Lighting.h and OIT:
// - with order-independent transparency, alpha-blended batches of types that support it go to
//   the OIT pass instead of the translucent one (their order no longer matters);
// - opaque batches of types that support it go into the sun's shadow map;
// - lit alpha-blended batches go into the particle shadows (density from the sun).
// Emitters with a Light module also give point lights: the CPU ones are collected here (the
// strongest first), the GPU ones written into a texture by GpuParticleRenderer.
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

    // Per frame: BeginFrame, Submit every emitter, Simulate (outside any render pass); then
    // Upload, the shadow passes (DrawShadowDepth, DrawShadowDensity, with the sun's frame
    // constants), DrawOpaque and (after the rest of the opaque scene) DrawTranslucent into the
    // scene targets, DrawOit into the OIT targets and DrawDistortion into the distortion buffer.
    // `view` is the frame's world -> view matrix; `systemToWorld` is the world matrix of the
    // particle system's scene object. `orderIndependent`: alpha-blended batches go to DrawOit;
    // `collectLights`: Light modules give lights.
    void BeginFrame(const Matrix4x4& view, bool orderIndependent, bool collectLights);
    void Submit(const EmitterInstance& emitter, const Matrix4x4& systemToWorld);
    // The render passes that move GPU particles (and write their lights); also completes the
    // frame's CPU lights. After every Submit.
    void Simulate(rhi::ICommandList& commands);
    void Upload();
    void DrawShadowDepth(rhi::ICommandList& commands, rhi::BufferHandle shadowConstants);
    void DrawShadowDensity(rhi::ICommandList& commands, rhi::BufferHandle shadowConstants);
    void DrawOpaque(rhi::ICommandList& commands, rhi::BufferHandle frameConstants);
    void DrawTranslucent(rhi::ICommandList& commands, rhi::BufferHandle frameConstants);
    void DrawOit(rhi::ICommandList& commands, rhi::BufferHandle frameConstants);
    void DrawDistortion(rhi::ICommandList& commands, rhi::BufferHandle frameConstants);
    bool HasShadowDepth() const { return !m_shadowDepthDraws.empty(); }
    bool HasShadowDensity() const { return !m_shadowDensityDraws.empty(); }
    // The depths, in the shadow map of `worldToShadow` (LightingConstants::shadowMatrix), of the
    // particles DrawShadowDensity draws; none when they are all outside it. The CPU does not know
    // where GPU particles are: their emitter's position stands in for them.
    // Only while the submitted emitters are alive, so within the frame.
    std::optional<DepthRange> FindShadowDensityDepths(const Matrix4x4& worldToShadow) const;
    bool HasOit() const { return !m_oitDraws.empty(); }
    bool HasDistortion() const { return !m_distortionDraws.empty(); }

    // The CPU particle lights of the frame, strongest first, at most kMaxCpuParticleLights.
    std::span<const ParticleLight> GetLights() const { return m_lights; }
    // The GPU particle lights (null without GPU particles) and how many columns are used.
    rhi::TextureHandle GetGpuLightTexture() const;
    uint32_t GetGpuLightCount() const;

    uint32_t GetParticleCount() const;
    // Draws and GPU simulation passes.
    uint32_t GetDrawCallCount() const;

private:
    // One draw call, in submission order.
    struct DrawItem
    {
        ParticleTypeRenderer* renderer = nullptr;
        uint32_t batch = 0;
    };
    struct SubmittedEmitter
    {
        const EmitterInstance* emitter = nullptr;
        Matrix4x4 systemToWorld;
    };

    // Appends a draw unless it is the last one already (a batch extended by the emitter).
    static void AddDraw(std::vector<DrawItem>& draws, ParticleTypeRenderer* renderer, uint32_t batch);
    ParticleTypeRenderer* FindTypeRenderer(std::string_view typeId) const;
    void DrawList(const std::vector<DrawItem>& draws, rhi::ICommandList& commands, rhi::BufferHandle frameConstants,
                  ParticlePass pass);
    void CollectLights(const EmitterInstance& emitter, const LightModule& light, const Matrix4x4& systemToWorld);

    rhi::IDevice* m_device = nullptr;
    std::vector<std::unique_ptr<ParticleTypeRenderer>> m_typeRenderers;
    GpuParticleRenderer* m_gpuRenderer = nullptr; // one of m_typeRenderers
    std::vector<DrawItem> m_opaqueDraws;
    std::vector<DrawItem> m_translucentDraws;
    std::vector<DrawItem> m_distortionDraws;
    std::vector<DrawItem> m_oitDraws;
    std::vector<DrawItem> m_shadowDepthDraws;
    std::vector<DrawItem> m_shadowDensityDraws;
    std::vector<SubmittedEmitter> m_shadowDensityEmitters; // those of m_shadowDensityDraws
    std::vector<ParticleLight> m_lights;
    bool m_orderIndependent = false;
    bool m_collectLights = false;
    std::vector<std::string> m_reportedTypes; // types without a type renderer, reported once
};

} // namespace particles
