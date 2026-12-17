#pragma once

#include "particles/rhi/Handle.h"

#include <cstdint>

namespace particles {

struct GizmoView;
struct TranslateGizmo;

namespace rhi {
class ICommandList;
class IDevice;
} // namespace rhi

// Draws the editor's move gizmo (TranslateGizmo) into the swapchain over the finished frame, so
// post-processing does not touch its colors and nothing in the scene hides it. It has a depth
// buffer of its own (the swapchain's, cleared), so the arrows hide each other correctly. The mesh
// is built on the CPU every frame: a few hundred vertices, already sized and shaded for the view.
class GizmoRenderer
{
public:
    GizmoRenderer() = default;
    ~GizmoRenderer();

    GizmoRenderer(const GizmoRenderer&) = delete;
    GizmoRenderer& operator=(const GizmoRenderer&) = delete;

    bool Init(rhi::IDevice& device);
    void Shutdown();

    // Runs its own pass into the swapchain; draws nothing when the gizmo is hidden.
    void Draw(rhi::ICommandList& commands, rhi::BufferHandle frameConstants, const TranslateGizmo& gizmo,
              const GizmoView& view);

    uint32_t GetDrawCallCount() const { return m_drawn ? 1 : 0; }

private:
    rhi::IDevice* m_device = nullptr;

    rhi::BufferHandle m_vertices;
    rhi::ShaderHandle m_vertexShader;
    rhi::ShaderHandle m_pixelShader;
    rhi::PipelineHandle m_pipeline;
    bool m_drawn = false;
};

} // namespace particles
