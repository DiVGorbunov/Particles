#include "rhi/DeviceFactory.h"

#include "particles/core/Log.h"

#if PARTICLES_RHI_WEBGL2
#include "rhi/webgl/WebGLDevice.h"
#endif

namespace particles::rhi {

std::unique_ptr<IDevice> CreateDevice(RenderBackend backend)
{
    switch (backend)
    {
    case RenderBackend::WebGL2:
#if PARTICLES_RHI_WEBGL2
        return std::make_unique<WebGLDevice>();
#else
        break;
#endif

    case RenderBackend::DX12:
        // Not implemented yet: src/rhi/dx12/ will provide DX12Device.
        break;
    }

    LogError("Render backend '{}' is not available in this build", ToString(backend));
    return nullptr;
}

} // namespace particles::rhi
