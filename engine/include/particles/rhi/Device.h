#pragma once

#include "particles/rhi/Descs.h"
#include "particles/rhi/Handle.h"
#include "particles/rhi/Types.h"

#include <cstdint>
#include <string_view>

namespace particles::rhi {

class ICommandList;

// Render hardware interface: owns GPU resources and the swapchain of one surface.
// One implementation per graphics API (WebGL2 on the web, DX12 on Windows).
//
// Resources are referenced by handles. Destroy() may be called at any time: backends
// that keep frames in flight (DX12) release the GPU object once the GPU is done with it.
class IDevice
{
public:
    virtual ~IDevice() = default;

    IDevice(const IDevice&) = delete;
    IDevice& operator=(const IDevice&) = delete;

protected:
    IDevice() = default;

public:
    virtual bool Init(const DeviceDesc& desc) = 0;
    virtual void Shutdown() = 0;

    virtual RenderBackend GetBackend() const = 0;
    virtual const DeviceCaps& GetCaps() const = 0;
    // Human-readable description of the device/context, for logs and UI.
    virtual std::string_view GetDescription() const = 0;

    // Swapchain. The extent follows the surface size and is updated by BeginFrame.
    virtual Extent2D GetSwapchainExtent() const = 0;
    virtual Format GetSwapchainColorFormat() const = 0;
    virtual Format GetSwapchainDepthFormat() const = 0;

    // Buffers. Dynamic buffers may be updated once per frame, before the draws that read them.
    virtual BufferHandle CreateBuffer(const BufferDesc& desc) = 0;
    virtual bool UpdateBuffer(BufferHandle buffer, uint32_t offset, const void* data, uint32_t size) = 0;
    virtual void Destroy(BufferHandle buffer) = 0;

    virtual TextureHandle CreateTexture(const TextureDesc& desc) = 0;
    virtual void Destroy(TextureHandle texture) = 0;

    // Shaders may be destroyed once the pipelines using them are created.
    virtual ShaderHandle CreateShader(const ShaderDesc& desc) = 0;
    virtual void Destroy(ShaderHandle shader) = 0;

    virtual PipelineHandle CreatePipeline(const PipelineDesc& desc) = 0;
    virtual void Destroy(PipelineHandle pipeline) = 0;

    // Frame. BeginFrame returns nullptr if the frame cannot be rendered; EndFrame submits
    // the recorded work and presents.
    virtual ICommandList* BeginFrame() = 0;
    virtual void EndFrame() = 0;
};

} // namespace particles::rhi
