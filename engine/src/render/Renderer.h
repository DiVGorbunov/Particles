#pragma once

#include "particles/core/Math.h"
#include "particles/rhi/Handle.h"
#include "render/GizmoRenderer.h"
#include "render/GpuAssetCache.h"
#include "render/GridRenderer.h"
#include "render/MeshDrawer.h"
#include "render/ParticleRenderer.h"
#include "render/PostProcess.h"

#include <cstdint>

namespace particles {

class Scene;
struct FrameConstants;
struct LightingConstants;

namespace rhi {
class IDevice;
}

struct RenderStats
{
    uint32_t particleCount = 0;
    uint32_t drawCalls = 0;
};

// Backend-agnostic frame renderer on top of the RHI: collects what the scene wants drawn
// and decides which passes run, seen from the scene's camera. The scene is drawn in linear HDR
// into textures (PostProcess owns them):
//   1. GPU particles move (and write their lights).
//   2. Shadows, seen from the sun: the depth of meshes and opaque mesh particles, then the
//      density of lit alpha-blended sprites (render/Lighting.h).
//   3. Opaque: meshes (lit) and opaque particles, writing depth.
//   4. The depth is copied, for soft particles to read.
//   5. Translucent: the reference grid, then the translucent particles (all of them without
//      order-independent transparency, else all but the alpha-blended sprites).
//   6. OIT: alpha-blended sprites into the OIT targets, then resolved over the scene.
//   7. Distortion particles, into the distortion buffer.
//   8. Post-processing (the camera's settings) into the swapchain.
//   9. The editor's move gizmo, when shown, over the finished image.
// Colors are given as the editor shows them (sRGB) and turned linear for lighting-correct
// blending.
class Renderer
{
public:
    explicit Renderer(rhi::IDevice& device);
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    bool Init();
    void Shutdown();

    RenderStats RenderFrame(const Scene& scene, const Color& clearColor);

private:
    FrameConstants ComputeFrameConstants(const Scene& scene) const;
    // The sun's view for the shadow passes (`shadowConstants`), and everything the lit shaders
    // need but the particle lights.
    void ComputeLighting(const Scene& scene, const FrameConstants& camera, const Color& background,
                         FrameConstants& shadowConstants, LightingConstants& lighting) const;

    rhi::IDevice& m_device;
    rhi::BufferHandle m_frameConstants;
    rhi::BufferHandle m_shadowConstants;   // FrameConstants of the sun
    rhi::BufferHandle m_lightingConstants; // LightingConstants
    rhi::TextureHandle m_shadowDepth;
    rhi::TextureHandle m_shadowDensity; // null without float render targets
    rhi::TextureHandle m_blackTexture;  // stands in for textures a frame does not have
    GpuAssetCache m_assets; // shared by the renderers below, so it outlives them
    GridRenderer m_gridRenderer;
    MeshDrawer m_sceneMeshes; // MeshComponents
    ParticleRenderer m_particleRenderer;
    PostProcess m_postProcess;
    GizmoRenderer m_gizmoRenderer;
};

} // namespace particles
