#pragma once

#include "render/ParticleTypeRenderer.h"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace particles {

struct GpuEmitterState;

// Simulates and draws the emitters whose particles live on the GPU (EmitterAsset::
// simulationTarget = Gpu; the CPU half is in GpuSimulation.h). ParticleRenderer sends every GPU
// emitter here, whatever its renderer type: GPU particles are drawn as sprites.
//
// Each emitter's particles live in float "state" textures, one texel per particle slot:
//   position:   xyz, age          velocity: xyz, rotation   (two of each: read one, write the other)
//   attributes: lifetime, start size, seed                  color: start color (written at birth)
// Simulate, once per frame before the main pass, runs two passes per emitter that stepped:
// a full-screen pass moves every used slot from the old position and velocity into the new
// ones with the emitter's update program (gravity, vector fields, drag, spin), then a pass of
// points writes the newborns into their slots. In the main pass DrawBatch draws one instanced
// quad per used slot: the vertex shader reads its particle from the textures, hides dead slots
// and applies size, colour, stretch and flipbook frame from the particle's age.
//
// Particles are drawn in slot order, not sorted, so alpha-blended GPU emitters may blend in the
// wrong order. Rendering into float textures needs DeviceCaps::floatRenderTargets; without it
// GPU emitters are not drawn.
class GpuParticleRenderer final : public ParticleTypeRenderer
{
public:
    // Not a renderer type of the registry: ParticleRenderer picks this renderer by simulation target.
    static constexpr std::string_view kTypeId = "GpuSprite";

    GpuParticleRenderer();
    ~GpuParticleRenderer() override;

    std::string_view GetTypeId() const override { return kTypeId; }

    bool Init(rhi::IDevice& device, GpuAssetCache& assets) override;
    void Shutdown() override;

    void BeginFrame(const Matrix4x4& view) override;
    uint32_t Submit(const EmitterInstance& emitter, const Matrix4x4& systemToWorld, bool canExtendLastBatch) override;
    // The simulation and spawn passes of the submitted emitters: once per frame, after every
    // Submit and outside any render pass. Releases the storage of emitters not submitted.
    void Simulate(rhi::ICommandList& commands);
    void Upload() override {}
    void DrawBatch(rhi::ICommandList& commands, rhi::BufferHandle frameConstants, uint32_t batch) override;

    uint32_t GetParticleCount() const override { return m_particleCount; }
    // Simulate and spawn passes run this frame.
    uint32_t GetPassCount() const { return m_passCount; }

private:
    struct Storage; // one emitter's state textures and buffers

    struct Batch
    {
        Storage* storage = nullptr;
        BlendMode blendMode = BlendMode::Additive;
        rhi::TextureHandle texture;
    };

    Storage* FindOrCreateStorage(const GpuEmitterState& state, std::string_view emitterName);
    void DestroyStorage(Storage& storage);
    void FillConstants(Storage& storage, const EmitterInstance& emitter, const Matrix4x4& systemToWorld);
    bool EnsureSpawnCapacity(Storage& storage, uint32_t count);
    // Logs `message` once per `key`.
    void Report(const std::string& key, const std::string& message);

    rhi::IDevice* m_device = nullptr;
    GpuAssetCache* m_assets = nullptr;

    rhi::BufferHandle m_quadVertices;
    rhi::BufferHandle m_quadIndices;
    rhi::TextureHandle m_defaultTexture;           // the soft dot of sprites without a texture
    rhi::TextureHandle m_defaultDistortionTexture; // the ring lens of distortion sprites without one
    rhi::TextureHandle m_emptyField;     // bound to vector field slots an emitter does not use

    rhi::ShaderHandle m_simulateVertexShader;
    rhi::ShaderHandle m_simulatePixelShader;
    rhi::ShaderHandle m_spawnVertexShader;
    rhi::ShaderHandle m_spawnPixelShader;
    rhi::ShaderHandle m_drawVertexShader;
    std::array<rhi::ShaderHandle, 3> m_drawPixelShaders{}; // indexed by PixelShaderVariant
    rhi::PipelineHandle m_simulatePipeline;
    rhi::PipelineHandle m_spawnPipeline;
    std::array<rhi::PipelineHandle, kBlendModeCount> m_drawPipelines{}; // indexed by BlendMode

    std::vector<std::unique_ptr<Storage>> m_storages;
    std::vector<Batch> m_batches;
    uint32_t m_particleCount = 0;
    uint32_t m_passCount = 0;
    bool m_supported = false; // the device can render into float textures
    std::vector<std::string> m_reported;
};

} // namespace particles
