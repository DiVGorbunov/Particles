#pragma once

#include "particles/rhi/Descs.h"
#include "particles/rhi/Types.h"

#include <GLES3/gl3.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// Backend objects stored in the WebGLDevice handle pools, and enum conversions to GL.

namespace particles::rhi {

struct WebGLBuffer
{
    GLuint id = 0;
    GLenum target = 0;
    BufferUsage usage = BufferUsage::Vertex;
    BufferMemory memory = BufferMemory::Static;
    uint32_t size = 0;
    std::string debugName;
};

struct WebGLTexture
{
    GLuint id = 0;
    GLenum target = GL_TEXTURE_2D; // or GL_TEXTURE_3D
    Format format = Format::RGBA8Unorm;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t depth = 1;
    bool mipmapped = false;
    bool renderTarget = false;
    std::string debugName;
};

// A framebuffer object for one set of color target textures and a depth texture, kept while
// they live.
struct WebGLFramebuffer
{
    GLuint id = 0;
    std::array<GLuint, kMaxColorTargets> textures{}; // GL texture ids, 0 past the last
    GLuint depth = 0;                                // 0: none
};

// Internal format and upload format/type of a texture format; internalFormat 0 = unsupported.
struct GLTextureFormat
{
    GLenum internalFormat = 0;
    GLenum format = 0;
    GLenum type = 0;
    bool isFloat = false;
    GLenum depthAttachment = 0; // depth formats: the framebuffer attachment point
};

constexpr GLTextureFormat ToGLTextureFormat(Format format)
{
    switch (format)
    {
    case Format::RGBA8Unorm:     return { GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, false };
    case Format::RGBA8UnormSrgb: return { GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, false };
    case Format::RGBA16Float:    return { GL_RGBA16F, GL_RGBA, GL_FLOAT, true };
    case Format::RGBA32Float:    return { GL_RGBA32F, GL_RGBA, GL_FLOAT, true };
    case Format::D24UnormS8Uint:
        return { GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, false, GL_DEPTH_STENCIL_ATTACHMENT };
    case Format::D32Float:
        return { GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT, false, GL_DEPTH_ATTACHMENT };
    default: return {};
    }
}

struct WebGLTextureBinding
{
    uint32_t slot = 0;
    SamplerState sampler;
};

struct WebGLShader
{
    GLuint id = 0;
    ShaderStage stage = ShaderStage::Vertex;
    std::string debugName;
};

struct WebGLPipeline
{
    GLuint program = 0;
    GLenum topology = GL_TRIANGLES;

    // Vertex input, indexed by buffer slot; bit N of usedVertexBuffers marks slot N as declared.
    std::array<VertexBufferLayout, kMaxVertexBuffers> vertexBuffers{};
    uint32_t usedVertexBuffers = 0;
    std::vector<VertexAttribute> attributes;

    // Texture units the program samples; the unit equals the binding slot.
    std::vector<WebGLTextureBinding> textures;

    RasterizerState rasterizer;
    DepthStencilState depthStencil;
    BlendState blend;
    std::string debugName;
};

struct GLVertexFormat
{
    GLint components = 0; // 0 = not a vertex format
    GLenum type = 0;
    GLboolean normalized = GL_FALSE;
};

constexpr GLVertexFormat ToGLVertexFormat(Format format)
{
    switch (format)
    {
    case Format::R32Float:    return { 1, GL_FLOAT, GL_FALSE };
    case Format::RG32Float:   return { 2, GL_FLOAT, GL_FALSE };
    case Format::RGB32Float:  return { 3, GL_FLOAT, GL_FALSE };
    case Format::RGBA32Float: return { 4, GL_FLOAT, GL_FALSE };
    case Format::RGBA8Unorm:  return { 4, GL_UNSIGNED_BYTE, GL_TRUE };
    default:                  return {};
    }
}

constexpr GLenum ToGL(BufferUsage usage)
{
    switch (usage)
    {
    case BufferUsage::Vertex:  return GL_ARRAY_BUFFER;
    case BufferUsage::Index:   return GL_ELEMENT_ARRAY_BUFFER;
    case BufferUsage::Uniform: return GL_UNIFORM_BUFFER;
    }
    return GL_ARRAY_BUFFER;
}

constexpr GLenum ToGL(PrimitiveTopology topology)
{
    switch (topology)
    {
    case PrimitiveTopology::TriangleList:  return GL_TRIANGLES;
    case PrimitiveTopology::TriangleStrip: return GL_TRIANGLE_STRIP;
    case PrimitiveTopology::LineList:      return GL_LINES;
    case PrimitiveTopology::PointList:     return GL_POINTS;
    }
    return GL_TRIANGLES;
}

constexpr GLenum ToGL(CompareOp op)
{
    switch (op)
    {
    case CompareOp::Never:        return GL_NEVER;
    case CompareOp::Less:         return GL_LESS;
    case CompareOp::Equal:        return GL_EQUAL;
    case CompareOp::LessEqual:    return GL_LEQUAL;
    case CompareOp::Greater:      return GL_GREATER;
    case CompareOp::NotEqual:     return GL_NOTEQUAL;
    case CompareOp::GreaterEqual: return GL_GEQUAL;
    case CompareOp::Always:       return GL_ALWAYS;
    }
    return GL_ALWAYS;
}

constexpr GLenum ToGL(BlendFactor factor)
{
    switch (factor)
    {
    case BlendFactor::Zero:             return GL_ZERO;
    case BlendFactor::One:              return GL_ONE;
    case BlendFactor::SrcColor:         return GL_SRC_COLOR;
    case BlendFactor::OneMinusSrcColor: return GL_ONE_MINUS_SRC_COLOR;
    case BlendFactor::SrcAlpha:         return GL_SRC_ALPHA;
    case BlendFactor::OneMinusSrcAlpha: return GL_ONE_MINUS_SRC_ALPHA;
    case BlendFactor::DstColor:         return GL_DST_COLOR;
    case BlendFactor::OneMinusDstColor: return GL_ONE_MINUS_DST_COLOR;
    case BlendFactor::DstAlpha:         return GL_DST_ALPHA;
    case BlendFactor::OneMinusDstAlpha: return GL_ONE_MINUS_DST_ALPHA;
    }
    return GL_ONE;
}

constexpr GLenum ToGL(BlendOp op)
{
    switch (op)
    {
    case BlendOp::Add:             return GL_FUNC_ADD;
    case BlendOp::Subtract:        return GL_FUNC_SUBTRACT;
    case BlendOp::ReverseSubtract: return GL_FUNC_REVERSE_SUBTRACT;
    case BlendOp::Min:             return GL_MIN;
    case BlendOp::Max:             return GL_MAX;
    }
    return GL_FUNC_ADD;
}

constexpr GLenum ToGL(AddressMode mode)
{
    switch (mode)
    {
    case AddressMode::Clamp:  return GL_CLAMP_TO_EDGE;
    case AddressMode::Repeat: return GL_REPEAT;
    case AddressMode::Mirror: return GL_MIRRORED_REPEAT;
    }
    return GL_CLAMP_TO_EDGE;
}

// Minification filter; a texture without mips must not use a mipmap filter, or it samples black.
constexpr GLenum ToGLMinFilter(Filter filter, bool mipmapped)
{
    if (filter == Filter::Nearest)
    {
        return mipmapped ? GL_NEAREST_MIPMAP_NEAREST : GL_NEAREST;
    }
    return mipmapped ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR;
}

constexpr GLenum ToGLMagFilter(Filter filter)
{
    return filter == Filter::Nearest ? GL_NEAREST : GL_LINEAR;
}

constexpr GLenum ToGL(IndexFormat format)
{
    return format == IndexFormat::UInt16 ? GL_UNSIGNED_SHORT : GL_UNSIGNED_INT;
}

constexpr uint32_t IndexSize(IndexFormat format)
{
    return format == IndexFormat::UInt16 ? 2u : 4u;
}

} // namespace particles::rhi
