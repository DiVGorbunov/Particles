#pragma once

#include "particles/rhi/Device.h"
#include "rhi/HandlePool.h"
#include "rhi/webgl/WebGLResources.h"

#include <emscripten/html5_webgl.h>

#include <memory>
#include <span>
#include <string>
#include <vector>

namespace particles::rhi {

class WebGLCommandList;

// WebGL 2.0 device. Owns its own WebGL context on a page <canvas>, so it never shares
// GL state with the Qt UI, which renders into separate canvases.
//
// WebGL keeps GL objects alive while queued GPU work uses them, so Destroy() releases
// immediately and there are no frames in flight to track.
class WebGLDevice final : public IDevice
{
public:
    WebGLDevice();
    ~WebGLDevice() override;

    // Owns the GL context and every GL object: never copied or moved.
    WebGLDevice(const WebGLDevice&) = delete;
    WebGLDevice& operator=(const WebGLDevice&) = delete;

    bool Init(const DeviceDesc& desc) override;
    void Shutdown() override;

    RenderBackend GetBackend() const override { return RenderBackend::WebGL2; }
    const DeviceCaps& GetCaps() const override { return m_caps; }
    std::string_view GetDescription() const override { return m_description; }

    Extent2D GetSwapchainExtent() const override { return m_swapchainExtent; }
    Format GetSwapchainColorFormat() const override { return Format::RGBA8Unorm; }
    Format GetSwapchainDepthFormat() const override { return Format::D24UnormS8Uint; }

    BufferHandle CreateBuffer(const BufferDesc& desc) override;
    bool UpdateBuffer(BufferHandle buffer, uint32_t offset, const void* data, uint32_t size) override;
    void Destroy(BufferHandle buffer) override;

    TextureHandle CreateTexture(const TextureDesc& desc) override;
    void Destroy(TextureHandle texture) override;

    ShaderHandle CreateShader(const ShaderDesc& desc) override;
    void Destroy(ShaderHandle shader) override;

    PipelineHandle CreatePipeline(const PipelineDesc& desc) override;
    void Destroy(PipelineHandle pipeline) override;

    ICommandList* BeginFrame() override;
    void EndFrame() override;

    // Used by WebGLCommandList.
    const WebGLBuffer* GetBuffer(BufferHandle handle) const { return m_buffers.Get(handle); }
    const WebGLPipeline* GetPipeline(PipelineHandle handle) const { return m_pipelines.Get(handle); }
    const WebGLTexture* GetTexture(TextureHandle handle) const { return m_textures.Get(handle); }
    // A GL sampler object for this state, created on first use and shared.
    GLuint GetSampler(const SamplerState& state, bool mipmapped);
    // The framebuffer that renders into these render target textures (color targets and an
    // optional depth target; at least one of them), created on first use; 0 (and logged) if
    // they are not valid targets of one size. `extent` receives their size.
    GLuint GetFramebuffer(std::span<const TextureHandle> colorTargets, TextureHandle depthTarget, Extent2D& extent);

private:
    bool MakeCurrent() const;
    void QueryCaps();
    void SyncSwapchainSize();
    void ReleaseAllResources();

    std::string m_canvasSelector;
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE m_context = 0;
    GLuint m_vertexArray = 0;

    DeviceCaps m_caps;
    std::string m_description;
    Extent2D m_swapchainExtent;

    HandlePool<BufferHandle, WebGLBuffer> m_buffers;
    HandlePool<TextureHandle, WebGLTexture> m_textures;
    HandlePool<ShaderHandle, WebGLShader> m_shaders;
    HandlePool<PipelineHandle, WebGLPipeline> m_pipelines;
    std::vector<WebGLFramebuffer> m_framebuffers;

    // Sampler objects indexed by [filter][address][mipmapped].
    GLuint m_samplers[2][3][2] = {};

    std::unique_ptr<WebGLCommandList> m_commandList;
    bool m_inFrame = false;
};

} // namespace particles::rhi
