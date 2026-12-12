#pragma once

#include "particles/core/Math.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace particles::rhi {

// ---------------------------------------------------------------------------------------------
// Backend and device
// ---------------------------------------------------------------------------------------------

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

// Platform surface the device presents into. Each backend reads the field it understands.
struct SurfaceDesc
{
    // Web: CSS selector of the target <canvas> element, e.g. "#viewport".
    std::string canvasSelector;

    // Desktop: native window handle (HWND on Windows).
    void* nativeWindowHandle = nullptr;
};

struct DeviceDesc
{
    SurfaceDesc surface;
};

// What the device supports. Code above the RHI branches on these instead of on the backend.
struct DeviceCaps
{
    bool computeShaders = false;
    // Clip-space depth range: [0, 1] (D3D) when true, [-1, 1] (GL) when false.
    bool clipSpaceDepthZeroToOne = false;
    // RGBA16Float and RGBA32Float textures can be render targets (WebGL2: EXT_color_buffer_float).
    bool floatRenderTargets = false;

    uint32_t maxTextureSize = 0;
    uint32_t maxTexture3DSize = 0;
    // Color targets one render pass can write at once (pixel shader outputs 0..N-1).
    uint32_t maxColorTargets = 1;
    uint32_t maxVertexAttributes = 0;
    uint32_t maxUniformBufferSize = 0;
    // Required alignment of the offset passed to ICommandList::SetUniformBuffer.
    uint32_t uniformBufferOffsetAlignment = 0;
};

// Binding slot limits shared by all backends.
inline constexpr uint32_t kMaxVertexBuffers = 8;
inline constexpr uint32_t kMaxVertexAttributes = 16;
inline constexpr uint32_t kMaxUniformBuffers = 8;
inline constexpr uint32_t kMaxTextures = 16;
inline constexpr uint32_t kMaxColorTargets = 4;

// ---------------------------------------------------------------------------------------------
// Formats
// ---------------------------------------------------------------------------------------------

// Pixel and vertex formats, named after their memory layout (as in DXGI).
enum class Format : uint8_t
{
    Unknown,

    R32Float,
    RG32Float,
    RGB32Float,
    RGBA32Float,
    RGBA16Float,
    RGBA8Unorm,
    // RGBA8Unorm whose RGB is sRGB-encoded: sampling returns linear values (alpha is linear).
    RGBA8UnormSrgb,

    D24UnormS8Uint,
    D32Float,
};

constexpr bool IsDepthFormat(Format format)
{
    return format == Format::D24UnormS8Uint || format == Format::D32Float;
}

// ---------------------------------------------------------------------------------------------
// Resources
// ---------------------------------------------------------------------------------------------

enum class BufferUsage : uint8_t
{
    Vertex,
    Index,
    Uniform,
};

enum class BufferMemory : uint8_t
{
    Static,  // Contents given at creation and never changed (quad geometry, grids).
    Dynamic, // Rewritten by the CPU, typically every frame (particle instances, constants).
};

enum class IndexFormat : uint8_t
{
    UInt16,
    UInt32,
};

enum class TextureDimension : uint8_t
{
    Texture2D,
    Texture3D,
};

enum class ShaderStage : uint8_t
{
    Vertex,
    Pixel,
};

// Texture sampling. With Linear, mipmapped textures are filtered trilinearly.
enum class Filter : uint8_t
{
    Nearest,
    Linear,
};

enum class AddressMode : uint8_t
{
    Clamp,
    Repeat,
    Mirror,
};

// ---------------------------------------------------------------------------------------------
// Pipeline state
// ---------------------------------------------------------------------------------------------

enum class PrimitiveTopology : uint8_t
{
    TriangleList,
    TriangleStrip,
    LineList,
    PointList,
};

enum class VertexStepRate : uint8_t
{
    PerVertex,
    PerInstance,
};

enum class CullMode : uint8_t
{
    None,
    Front,
    Back,
};

enum class FrontFace : uint8_t
{
    CounterClockwise,
    Clockwise,
};

enum class CompareOp : uint8_t
{
    Never,
    Less,
    Equal,
    LessEqual,
    Greater,
    NotEqual,
    GreaterEqual,
    Always,
};

enum class BlendFactor : uint8_t
{
    Zero,
    One,
    SrcColor,
    OneMinusSrcColor,
    SrcAlpha,
    OneMinusSrcAlpha,
    DstColor,
    OneMinusDstColor,
    DstAlpha,
    OneMinusDstAlpha,
};

enum class BlendOp : uint8_t
{
    Add,
    Subtract,
    ReverseSubtract,
    Min,
    Max,
};

namespace ColorWrite {
inline constexpr uint8_t Red = 1 << 0;
inline constexpr uint8_t Green = 1 << 1;
inline constexpr uint8_t Blue = 1 << 2;
inline constexpr uint8_t Alpha = 1 << 3;
inline constexpr uint8_t All = Red | Green | Blue | Alpha;
} // namespace ColorWrite

// ---------------------------------------------------------------------------------------------
// Render passes and dynamic state
// ---------------------------------------------------------------------------------------------

enum class LoadOp : uint8_t
{
    Load,     // Keep the previous contents.
    Clear,    // Clear to the pass' clear value.
    DontCare, // Contents are undefined; the pass overwrites everything it needs.
};

// Pixel rectangle with the origin in the top-left corner of the render target.
struct Viewport
{
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    float minDepth = 0.0f;
    float maxDepth = 1.0f;
};

// Pixel rectangle with the origin in the top-left corner of the render target.
struct Rect
{
    int32_t x = 0;
    int32_t y = 0;
    uint32_t width = 0;
    uint32_t height = 0;
};

} // namespace particles::rhi
