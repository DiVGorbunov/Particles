#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace particles {

struct Color
{
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};

struct Extent2D
{
    uint32_t width = 0;
    uint32_t height = 0;

    friend bool operator==(const Extent2D&, const Extent2D&) = default;
};

enum class RenderBackend : uint8_t
{
    WebGL2,
    DX12,
};

constexpr std::string_view ToString(RenderBackend backend)
{
    switch (backend)
    {
    case RenderBackend::WebGL2: return "WebGL2";
    case RenderBackend::DX12:   return "DX12";
    }
    return "Unknown";
}

// The backend a build targets by default: WebGL2 on the web, DX12 on Windows.
constexpr RenderBackend DefaultRenderBackend()
{
#if defined(__EMSCRIPTEN__)
    return RenderBackend::WebGL2;
#else
    return RenderBackend::DX12;
#endif
}

// Platform surface the renderer presents into. Each backend reads the field it understands.
struct SurfaceDesc
{
    // Web: CSS selector of the target <canvas> element, e.g. "#viewport".
    std::string canvasSelector;

    // Desktop: native window handle (HWND on Windows).
    void* nativeWindowHandle = nullptr;
};

} // namespace particles
