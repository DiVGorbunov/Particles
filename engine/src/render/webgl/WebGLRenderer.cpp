#include "render/webgl/WebGLRenderer.h"

#include "particles/core/Log.h"

#include <GLES3/gl3.h>
#include <emscripten/html5.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace particles {

namespace {

std::string GetGLString(GLenum name)
{
    const auto* value = reinterpret_cast<const char*>(glGetString(name));
    return value ? value : "unknown";
}

} // namespace

WebGLRenderer::~WebGLRenderer()
{
    Shutdown();
}

bool WebGLRenderer::Init(const SurfaceDesc& surface)
{
    if (surface.canvasSelector.empty())
    {
        LogError("WebGLRenderer: SurfaceDesc::canvasSelector is empty");
        return false;
    }
    m_canvasSelector = surface.canvasSelector;

    EmscriptenWebGLContextAttributes attributes;
    emscripten_webgl_init_context_attributes(&attributes);
    attributes.majorVersion = 2;
    attributes.minorVersion = 0;
    attributes.alpha = false;
    attributes.depth = true;
    attributes.stencil = false;
    attributes.antialias = false;
    attributes.powerPreference = EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE;

    m_context = emscripten_webgl_create_context(m_canvasSelector.c_str(), &attributes);
    if (m_context <= 0)
    {
        LogError("WebGLRenderer: cannot create a WebGL 2.0 context on '{}' (error {})", m_canvasSelector,
                 static_cast<int>(m_context));
        m_context = 0;
        return false;
    }

    if (!MakeCurrent())
    {
        Shutdown();
        return false;
    }

    m_deviceDescription = std::format("{} | {} | {}", GetGLString(GL_VERSION), GetGLString(GL_VENDOR),
                                      GetGLString(GL_RENDERER));
    SyncCanvasSize();
    return true;
}

void WebGLRenderer::Shutdown()
{
    if (m_context > 0)
    {
        emscripten_webgl_destroy_context(m_context);
        m_context = 0;
    }
    m_extent = {};
}

void WebGLRenderer::BeginFrame()
{
    // Other code on the page (e.g. Qt) may have made its own context current.
    MakeCurrent();
    SyncCanvasSize();
    glViewport(0, 0, static_cast<GLsizei>(m_extent.width), static_cast<GLsizei>(m_extent.height));
}

void WebGLRenderer::Clear(const Color& color)
{
    glClearColor(color.r, color.g, color.b, color.a);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void WebGLRenderer::EndFrame()
{
    // Nothing to do: the browser presents the canvas when control returns to the event loop.
}

bool WebGLRenderer::MakeCurrent() const
{
    const EMSCRIPTEN_RESULT result = emscripten_webgl_make_context_current(m_context);
    if (result != EMSCRIPTEN_RESULT_SUCCESS)
    {
        LogError("WebGLRenderer: emscripten_webgl_make_context_current failed ({})", static_cast<int>(result));
        return false;
    }
    return true;
}

void WebGLRenderer::SyncCanvasSize()
{
    // Keep the drawing buffer at the canvas' CSS size in physical pixels.
    double cssWidth = 0.0;
    double cssHeight = 0.0;
    emscripten_get_element_css_size(m_canvasSelector.c_str(), &cssWidth, &cssHeight);

    const double pixelRatio = emscripten_get_device_pixel_ratio();
    const Extent2D extent = {
        static_cast<uint32_t>(std::max(1.0, std::round(cssWidth * pixelRatio))),
        static_cast<uint32_t>(std::max(1.0, std::round(cssHeight * pixelRatio))),
    };

    if (extent != m_extent)
    {
        emscripten_set_canvas_element_size(m_canvasSelector.c_str(), static_cast<int>(extent.width),
                                           static_cast<int>(extent.height));
        m_extent = extent;
    }
}

} // namespace particles
