#pragma once

#include "particles/rhi/CommandList.h"
#include "rhi/webgl/WebGLResources.h"

#include <array>

namespace particles::rhi {

class WebGLDevice;

// WebGL executes commands immediately, so this "command list" applies state to the
// context as it is recorded. Pipeline state and vertex input are applied lazily at draw.
class WebGLCommandList final : public ICommandList
{
public:
    explicit WebGLCommandList(WebGLDevice& device);

    // Called by WebGLDevice at the start and end of a frame.
    void Reset();
    void Finish();

    void BeginRenderPass(const RenderPassDesc& desc) override;
    void EndRenderPass() override;
    void CopyTexture(TextureHandle source, TextureHandle destination) override;

    void SetPipeline(PipelineHandle pipeline) override;
    void SetViewport(const Viewport& viewport) override;
    void SetScissor(const Rect& scissor) override;

    void SetVertexBuffer(uint32_t slot, BufferHandle buffer, uint32_t offset) override;
    void SetIndexBuffer(BufferHandle buffer, IndexFormat format, uint32_t offset) override;
    void SetUniformBuffer(uint32_t slot, BufferHandle buffer, uint32_t offset, uint32_t size) override;
    void SetTexture(uint32_t slot, TextureHandle texture) override;

    void Draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex) override;
    void DrawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex) override;

private:
    struct VertexBufferBinding
    {
        BufferHandle buffer;
        uint32_t offset = 0;
    };

    // Validates the bound state and applies pending pipeline/vertex input changes.
    const WebGLPipeline* PrepareDraw();
    void ApplyPipelineState(const WebGLPipeline& pipeline);
    bool ApplyVertexInput(const WebGLPipeline& pipeline);
    bool ApplyTextures(const WebGLPipeline& pipeline);

    WebGLDevice& m_device;

    PipelineHandle m_pipeline;
    bool m_pipelineDirty = true;

    std::array<VertexBufferBinding, kMaxVertexBuffers> m_vertexBuffers{};
    bool m_vertexInputDirty = true;
    uint32_t m_enabledAttributes = 0; // mirrors the GL enabled vertex attribute arrays

    std::array<TextureHandle, kMaxTextures> m_textures{};
    bool m_texturesDirty = true;

    BufferHandle m_indexBuffer;
    IndexFormat m_indexFormat = IndexFormat::UInt16;
    uint32_t m_indexOffset = 0;

    Extent2D m_targetExtent;
    bool m_inRenderPass = false;
    bool m_offscreen = false; // the pass renders into textures, not the swapchain
};

} // namespace particles::rhi
