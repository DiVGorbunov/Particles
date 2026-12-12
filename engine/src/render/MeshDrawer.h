#pragma once

#include "particles/core/Math.h"
#include "particles/rhi/Handle.h"
#include "particles/simulation/Renderers.h"
#include "render/BlendModes.h"
#include "render/GpuAssetCache.h"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace particles {

namespace rhi {
class ICommandList;
class IDevice;
} // namespace rhi

// One placed copy of a mesh.
struct MeshInstance
{
    Float3 position;            // world space
    float scale = 1.0f;         // uniform
    Quat rotation;              // mesh space -> world space
    uint32_t color = ~0u;       // RGBA8 (PackRGBA8), sRGB; multiplies the texture
    float intensity = 1.0f;     // multiplies the color (HDR)
};
static_assert(sizeof(MeshInstance) == 40, "MeshInstance is a vertex buffer element");

// Draws meshes instanced: each pixel is the texture times the instance color, lit by the scene
// (render/Lighting.h) when the batch is lit. Shared by the scene's static meshes (always lit) and
// the mesh particles. Opaque batches can also be drawn into the sun's shadow map.
//
// Per frame: BeginFrame; Add the instances; then, inside the render pass, Upload once and draw
// the batches (DrawBatch, or DrawAll for every batch in order). A batch is one draw call of one
// mesh with one texture, blend mode and lighting, and sets all the state it draws with.
class MeshDrawer
{
public:
    static constexpr uint32_t kNoBatch = ~0u;

    MeshDrawer() = default;
    ~MeshDrawer();

    MeshDrawer(const MeshDrawer&) = delete;
    MeshDrawer& operator=(const MeshDrawer&) = delete;

    // `assets` holds the GPU copies of meshes and images and outlives the drawer.
    bool Init(rhi::IDevice& device, GpuAssetCache& assets, std::string_view debugName);
    void Shutdown();

    void BeginFrame();
    // Adds copies of `mesh` (nullptr: a unit cube) textured with `texture` (nullptr: the mesh's
    // own albedo, or white). With `canExtendLastBatch` they may join the last batch, if it draws
    // the same mesh with the same texture, blend mode and lighting. Returns the batch that draws
    // them, or kNoBatch if there is nothing to draw.
    uint32_t Add(const std::shared_ptr<const Mesh>& mesh, const std::shared_ptr<const Image>& texture,
                 BlendMode blendMode, bool lit, std::span<const MeshInstance> instances, bool canExtendLastBatch);

    // Uploads the frame's instances; once per frame, before any draw.
    void Upload();
    // `shadowDepth`: into the shadow map (depth only, `frameConstants` are the sun's); only
    // opaque batches draw there.
    void DrawBatch(rhi::ICommandList& commands, rhi::BufferHandle frameConstants, uint32_t batch,
                   bool shadowDepth = false);
    // Every batch in the order they were added.
    void DrawAll(rhi::ICommandList& commands, rhi::BufferHandle frameConstants, bool shadowDepth = false);

    uint32_t GetBatchCount() const { return static_cast<uint32_t>(m_batches.size()); }
    uint32_t GetInstanceCount() const { return static_cast<uint32_t>(m_instanceData.size()); }

private:
    struct Batch
    {
        BlendMode blendMode = BlendMode::Opaque;
        bool lit = false;
        GpuMesh mesh;
        rhi::TextureHandle texture;
        uint32_t firstInstance = 0;
        uint32_t instanceCount = 0;
    };

    bool EnsureInstanceCapacity(uint32_t count);

    rhi::IDevice* m_device = nullptr;
    GpuAssetCache* m_assets = nullptr;
    std::string m_debugName;

    std::shared_ptr<const Mesh> m_defaultMesh; // the cube, uploaded through the cache like any mesh
    rhi::TextureHandle m_whiteTexture;
    rhi::BufferHandle m_instances;
    rhi::ShaderHandle m_vertexShader;
    std::array<rhi::ShaderHandle, 2> m_pixelShaders{};       // blended draws, indexed by lit
    std::array<rhi::ShaderHandle, 2> m_cutoutPixelShaders{}; // opaque draws
    // Indexed by BlendMode, then lit.
    std::array<std::array<rhi::PipelineHandle, 2>, kBlendModeCount> m_pipelines{};
    rhi::PipelineHandle m_shadowPipeline;

    uint32_t m_instanceCapacity = 0;
    std::vector<MeshInstance> m_instanceData;
    std::vector<Batch> m_batches;
};

} // namespace particles
