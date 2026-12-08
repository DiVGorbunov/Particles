#pragma once

#include "particles/render/Renderer.h"

#include <emscripten/html5_webgl.h>

#include <string>

namespace particles {

// WebGL 2.0 backend. Owns its own WebGL context on a page <canvas>, so it never
// shares GL state with the Qt UI, which renders into separate canvases.
class WebGLRenderer final : public IRenderer
{
public:
    WebGLRenderer() = default;
    ~WebGLRenderer() override;

    bool Init(const SurfaceDesc& surface) override;
    void Shutdown() override;

    void BeginFrame() override;
    void Clear(const Color& color) override;
    void EndFrame() override;

    RenderBackend GetBackend() const override { return RenderBackend::WebGL2; }
    Extent2D GetSurfaceExtent() const override { return m_extent; }
    std::string GetDeviceDescription() const override { return m_deviceDescription; }

private:
    bool MakeCurrent() const;
    void SyncCanvasSize();

    std::string m_canvasSelector;
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE m_context = 0;
    Extent2D m_extent;
    std::string m_deviceDescription;
};

} // namespace particles
