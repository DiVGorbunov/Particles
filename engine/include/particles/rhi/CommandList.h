#pragma once

#include "particles/rhi/Descs.h"
#include "particles/rhi/Handle.h"
#include "particles/rhi/Types.h"

#include <cstdint>

namespace particles::rhi {

// Records the GPU work of one frame. Obtained from IDevice::BeginFrame and valid until
// IDevice::EndFrame. Draws must happen inside a render pass with a pipeline set.
//
// Bindings (pipeline, buffers, textures) persist across draws within a frame; viewport and scissor
// are reset to the full target at the start of every render pass.
class ICommandList
{
public:
    virtual ~ICommandList() = default;

    ICommandList(const ICommandList&) = delete;
    ICommandList& operator=(const ICommandList&) = delete;

protected:
    ICommandList() = default;

public:
    virtual void BeginRenderPass(const RenderPassDesc& desc) = 0;
    virtual void EndRenderPass() = 0;

    // Copies all of `source` into `destination`, outside render passes. Both are render target
    // textures of the same size and format (color or depth).
    virtual void CopyTexture(TextureHandle source, TextureHandle destination) = 0;

    virtual void SetPipeline(PipelineHandle pipeline) = 0;
    virtual void SetViewport(const Viewport& viewport) = 0;
    virtual void SetScissor(const Rect& scissor) = 0;

    virtual void SetVertexBuffer(uint32_t slot, BufferHandle buffer, uint32_t offset = 0) = 0;
    virtual void SetIndexBuffer(BufferHandle buffer, IndexFormat format, uint32_t offset = 0) = 0;
    // `offset` must be a multiple of DeviceCaps::uniformBufferOffsetAlignment.
    virtual void SetUniformBuffer(uint32_t slot, BufferHandle buffer, uint32_t offset, uint32_t size) = 0;
    // The pipeline's TextureBinding with this slot decides how the texture is sampled.
    virtual void SetTexture(uint32_t slot, TextureHandle texture) = 0;

    // No base vertex / first instance: WebGL2 lacks them. Offset the vertex buffers instead.
    virtual void Draw(uint32_t vertexCount, uint32_t instanceCount = 1, uint32_t firstVertex = 0) = 0;
    virtual void DrawIndexed(uint32_t indexCount, uint32_t instanceCount = 1, uint32_t firstIndex = 0) = 0;
};

} // namespace particles::rhi
