#pragma once

#include "particles/rhi/Handle.h"

#include <cstdint>

namespace particles {

namespace rhi {
class ICommandList;
class IDevice;
} // namespace rhi

// Reference grid on the world XZ plane (y = 0) with the X (red) and Z (blue) axes, fading out
// towards its edge. Gives the viewport a sense of scale and orientation.
class GridRenderer
{
public:
    GridRenderer() = default;
    ~GridRenderer();

    GridRenderer(const GridRenderer&) = delete;
    GridRenderer& operator=(const GridRenderer&) = delete;

    bool Init(rhi::IDevice& device);
    void Shutdown();

    void Draw(rhi::ICommandList& commands, rhi::BufferHandle frameConstants);

    uint32_t GetDrawCallCount() const { return m_vertexCount > 0 ? 1 : 0; }

private:
    rhi::IDevice* m_device = nullptr;

    rhi::BufferHandle m_vertices;
    rhi::ShaderHandle m_vertexShader;
    rhi::ShaderHandle m_pixelShader;
    rhi::PipelineHandle m_pipeline;
    uint32_t m_vertexCount = 0;
};

} // namespace particles
