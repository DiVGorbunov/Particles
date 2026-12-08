#include "render/RendererFactory.h"

#include "particles/core/Log.h"

#if PARTICLES_RENDER_WEBGL2
#include "render/webgl/WebGLRenderer.h"
#endif

namespace particles {

std::unique_ptr<IRenderer> CreateRenderer(RenderBackend backend)
{
    switch (backend)
    {
    case RenderBackend::WebGL2:
#if PARTICLES_RENDER_WEBGL2
        return std::make_unique<WebGLRenderer>();
#else
        break;
#endif

    case RenderBackend::DX12:
        // Not implemented yet: src/render/dx12/ will provide DX12Renderer.
        break;
    }

    LogError("Render backend '{}' is not available in this build", ToString(backend));
    return nullptr;
}

} // namespace particles
