#include "rhi/webgl/WebGLDevice.h"

#include "particles/core/Log.h"
#include "rhi/webgl/WebGLCommandList.h"

#include <emscripten/html5.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace particles::rhi {

namespace {

std::string GetGLString(GLenum name)
{
    const auto* value = reinterpret_cast<const char*>(glGetString(name));
    return value ? value : "unknown";
}

uint32_t GetGLInteger(GLenum name)
{
    GLint value = 0;
    glGetIntegerv(name, &value);
    return static_cast<uint32_t>(std::max(value, 0));
}

std::string GetShaderInfoLog(GLuint shader)
{
    GLint length = 0;
    glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
    std::string log(static_cast<size_t>(std::max(length, 1)), '\0');
    glGetShaderInfoLog(shader, length, nullptr, log.data());
    return log;
}

std::string GetProgramInfoLog(GLuint program)
{
    GLint length = 0;
    glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
    std::string log(static_cast<size_t>(std::max(length, 1)), '\0');
    glGetProgramInfoLog(program, length, nullptr, log.data());
    return log;
}

bool ValidateVertexInput(const PipelineDesc& desc, const DeviceCaps& caps, WebGLPipeline& pipeline)
{
    for (const VertexBufferLayout& layout : desc.vertexBuffers)
    {
        if (layout.slot >= kMaxVertexBuffers || layout.stride == 0)
        {
            LogError("WebGL2: pipeline '{}': invalid vertex buffer layout (slot {}, stride {})", desc.debugName,
                     layout.slot, layout.stride);
            return false;
        }
        if (pipeline.usedVertexBuffers & (1u << layout.slot))
        {
            LogError("WebGL2: pipeline '{}': vertex buffer slot {} declared twice", desc.debugName, layout.slot);
            return false;
        }
        pipeline.vertexBuffers[layout.slot] = layout;
        pipeline.usedVertexBuffers |= 1u << layout.slot;
    }

    const uint32_t maxLocations = std::min(caps.maxVertexAttributes, kMaxVertexAttributes);
    uint32_t usedLocations = 0;
    for (const VertexAttribute& attribute : desc.vertexAttributes)
    {
        if (attribute.location >= maxLocations || (usedLocations & (1u << attribute.location)))
        {
            LogError("WebGL2: pipeline '{}': invalid or duplicate attribute location {}", desc.debugName,
                     attribute.location);
            return false;
        }
        if (ToGLVertexFormat(attribute.format).components == 0)
        {
            LogError("WebGL2: pipeline '{}': attribute {} has a non-vertex format", desc.debugName,
                     attribute.location);
            return false;
        }
        if (attribute.bufferSlot >= kMaxVertexBuffers || !(pipeline.usedVertexBuffers & (1u << attribute.bufferSlot)))
        {
            LogError("WebGL2: pipeline '{}': attribute {} reads undeclared vertex buffer slot {}", desc.debugName,
                     attribute.location, attribute.bufferSlot);
            return false;
        }
        usedLocations |= 1u << attribute.location;
        pipeline.attributes.push_back(attribute);
    }
    return true;
}

} // namespace

WebGLDevice::WebGLDevice() = default;

WebGLDevice::~WebGLDevice()
{
    Shutdown();
}

bool WebGLDevice::Init(const DeviceDesc& desc)
{
    if (desc.surface.canvasSelector.empty())
    {
        LogError("WebGL2: SurfaceDesc::canvasSelector is empty");
        return false;
    }
    m_canvasSelector = desc.surface.canvasSelector;

    EmscriptenWebGLContextAttributes attributes;
    emscripten_webgl_init_context_attributes(&attributes);
    attributes.majorVersion = 2;
    attributes.minorVersion = 0;
    attributes.alpha = false;
    attributes.depth = true;
    attributes.stencil = true; // depth + stencil gives a D24S8 back buffer on all browsers
    attributes.antialias = false;
    attributes.powerPreference = EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE;

    m_context = emscripten_webgl_create_context(m_canvasSelector.c_str(), &attributes);
    if (m_context <= 0)
    {
        LogError("WebGL2: cannot create a WebGL 2.0 context on '{}' (error {})", m_canvasSelector,
                 static_cast<int>(m_context));
        m_context = 0;
        return false;
    }

    if (!MakeCurrent())
    {
        Shutdown();
        return false;
    }

    QueryCaps();
    m_description = std::format("{} | {} | {}", GetGLString(GL_VERSION), GetGLString(GL_VENDOR),
                                GetGLString(GL_RENDERER));

    // Vertex input is re-specified per draw from the pipeline, so one VAO stays bound.
    glGenVertexArrays(1, &m_vertexArray);
    glBindVertexArray(m_vertexArray);

    m_commandList = std::make_unique<WebGLCommandList>(*this);
    SyncSwapchainSize();
    return true;
}

void WebGLDevice::Shutdown()
{
    if (m_context == 0)
    {
        return;
    }

    if (MakeCurrent())
    {
        ReleaseAllResources();
        if (m_vertexArray != 0)
        {
            glDeleteVertexArrays(1, &m_vertexArray);
            m_vertexArray = 0;
        }
    }

    m_commandList.reset();
    emscripten_webgl_destroy_context(m_context);
    m_context = 0;
    m_swapchainExtent = {};
    m_inFrame = false;
}

BufferHandle WebGLDevice::CreateBuffer(const BufferDesc& desc)
{
    if (desc.size == 0)
    {
        LogError("WebGL2: buffer '{}' has zero size", desc.debugName);
        return {};
    }
    if (desc.memory == BufferMemory::Static && desc.initialData == nullptr)
    {
        LogError("WebGL2: static buffer '{}' needs initial data", desc.debugName);
        return {};
    }
    if (desc.usage == BufferUsage::Uniform && desc.size > m_caps.maxUniformBufferSize)
    {
        LogError("WebGL2: uniform buffer '{}' is {} bytes, the limit is {}", desc.debugName, desc.size,
                 m_caps.maxUniformBufferSize);
        return {};
    }
    if (!MakeCurrent())
    {
        return {};
    }

    WebGLBuffer buffer;
    buffer.target = ToGL(desc.usage);
    buffer.usage = desc.usage;
    buffer.memory = desc.memory;
    buffer.size = desc.size;
    buffer.debugName = desc.debugName;

    glGenBuffers(1, &buffer.id);
    glBindBuffer(buffer.target, buffer.id);
    glBufferData(buffer.target, desc.size, desc.initialData,
                 desc.memory == BufferMemory::Static ? GL_STATIC_DRAW : GL_DYNAMIC_DRAW);
    glBindBuffer(buffer.target, 0);

    return m_buffers.Add(std::move(buffer));
}

bool WebGLDevice::UpdateBuffer(BufferHandle handle, uint32_t offset, const void* data, uint32_t size)
{
    const WebGLBuffer* buffer = m_buffers.Get(handle);
    if (buffer == nullptr)
    {
        LogError("WebGL2: UpdateBuffer on an invalid or destroyed buffer");
        return false;
    }
    if (buffer->memory != BufferMemory::Dynamic)
    {
        LogError("WebGL2: buffer '{}' is static and cannot be updated", buffer->debugName);
        return false;
    }
    if (data == nullptr || static_cast<uint64_t>(offset) + size > buffer->size)
    {
        LogError("WebGL2: UpdateBuffer out of range on '{}' ({} + {} > {})", buffer->debugName, offset, size,
                 buffer->size);
        return false;
    }
    if (size == 0)
    {
        return true;
    }
    if (!MakeCurrent())
    {
        return false;
    }

    glBindBuffer(buffer->target, buffer->id);
    glBufferSubData(buffer->target, offset, size, data);
    glBindBuffer(buffer->target, 0);
    return true;
}

void WebGLDevice::Destroy(BufferHandle handle)
{
    if (std::optional<WebGLBuffer> buffer = m_buffers.Remove(handle); buffer && MakeCurrent())
    {
        glDeleteBuffers(1, &buffer->id);
    }
}

TextureHandle WebGLDevice::CreateTexture(const TextureDesc& desc)
{
    if (desc.width == 0 || desc.height == 0 || desc.width > m_caps.maxTextureSize ||
        desc.height > m_caps.maxTextureSize)
    {
        LogError("WebGL2: texture '{}' has an invalid size {}x{} (limit {})", desc.debugName, desc.width,
                 desc.height, m_caps.maxTextureSize);
        return {};
    }
    if (desc.format != Format::RGBA8Unorm || desc.initialData == nullptr)
    {
        LogError("WebGL2: texture '{}' needs RGBA8Unorm initial data", desc.debugName);
        return {};
    }
    if (!MakeCurrent())
    {
        return {};
    }

    WebGLTexture texture;
    texture.width = desc.width;
    texture.height = desc.height;
    texture.mipmapped = desc.generateMips;
    texture.debugName = desc.debugName;

    // Remember the binding of the unit we use, so recorded draws are not disturbed.
    GLint previous = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous);

    glGenTextures(1, &texture.id);
    glBindTexture(GL_TEXTURE_2D, texture.id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(desc.width), static_cast<GLsizei>(desc.height), 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, desc.initialData);
    if (desc.generateMips)
    {
        glGenerateMipmap(GL_TEXTURE_2D);
    }
    glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(previous));

    return m_textures.Add(std::move(texture));
}

void WebGLDevice::Destroy(TextureHandle handle)
{
    if (std::optional<WebGLTexture> texture = m_textures.Remove(handle); texture && MakeCurrent())
    {
        glDeleteTextures(1, &texture->id);
    }
}

GLuint WebGLDevice::GetSampler(const SamplerState& state, bool mipmapped)
{
    GLuint& sampler =
        m_samplers[static_cast<size_t>(state.filter)][static_cast<size_t>(state.address)][mipmapped ? 1 : 0];
    if (sampler == 0)
    {
        glGenSamplers(1, &sampler);
        glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, static_cast<GLint>(ToGLMinFilter(state.filter, mipmapped)));
        glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, static_cast<GLint>(ToGLMagFilter(state.filter)));
        glSamplerParameteri(sampler, GL_TEXTURE_WRAP_S, static_cast<GLint>(ToGL(state.address)));
        glSamplerParameteri(sampler, GL_TEXTURE_WRAP_T, static_cast<GLint>(ToGL(state.address)));
    }
    return sampler;
}

ShaderHandle WebGLDevice::CreateShader(const ShaderDesc& desc)
{
    if (desc.source.empty())
    {
        LogError("WebGL2: shader '{}' has no source", desc.debugName);
        return {};
    }
    if (!MakeCurrent())
    {
        return {};
    }

    const GLuint id = glCreateShader(desc.stage == ShaderStage::Vertex ? GL_VERTEX_SHADER : GL_FRAGMENT_SHADER);
    const GLchar* source = desc.source.data();
    const auto length = static_cast<GLint>(desc.source.size());
    glShaderSource(id, 1, &source, &length);
    glCompileShader(id);

    GLint compiled = GL_FALSE;
    glGetShaderiv(id, GL_COMPILE_STATUS, &compiled);
    if (compiled != GL_TRUE)
    {
        LogError("WebGL2: shader '{}' failed to compile:\n{}", desc.debugName, GetShaderInfoLog(id));
        glDeleteShader(id);
        return {};
    }

    return m_shaders.Add(WebGLShader{ id, desc.stage, std::string(desc.debugName) });
}

void WebGLDevice::Destroy(ShaderHandle handle)
{
    if (std::optional<WebGLShader> shader = m_shaders.Remove(handle); shader && MakeCurrent())
    {
        glDeleteShader(shader->id);
    }
}

PipelineHandle WebGLDevice::CreatePipeline(const PipelineDesc& desc)
{
    const WebGLShader* vertexShader = m_shaders.Get(desc.vertexShader);
    const WebGLShader* pixelShader = m_shaders.Get(desc.pixelShader);
    if (vertexShader == nullptr || vertexShader->stage != ShaderStage::Vertex || pixelShader == nullptr ||
        pixelShader->stage != ShaderStage::Pixel)
    {
        LogError("WebGL2: pipeline '{}' needs a valid vertex and pixel shader", desc.debugName);
        return {};
    }

    WebGLPipeline pipeline;
    if (!ValidateVertexInput(desc, m_caps, pipeline))
    {
        return {};
    }
    if (!MakeCurrent())
    {
        return {};
    }

    const GLuint program = glCreateProgram();
    glAttachShader(program, vertexShader->id);
    glAttachShader(program, pixelShader->id);
    glLinkProgram(program);
    glDetachShader(program, vertexShader->id);
    glDetachShader(program, pixelShader->id);

    GLint linked = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &linked);
    if (linked != GL_TRUE)
    {
        LogError("WebGL2: pipeline '{}' failed to link:\n{}", desc.debugName, GetProgramInfoLog(program));
        glDeleteProgram(program);
        return {};
    }

    // GLSL ES 3.00 has no layout(binding): assign uniform block slots by name.
    for (const UniformBufferBinding& binding : desc.uniformBuffers)
    {
        if (binding.slot >= kMaxUniformBuffers)
        {
            LogError("WebGL2: pipeline '{}': uniform buffer slot {} is out of range", desc.debugName, binding.slot);
            glDeleteProgram(program);
            return {};
        }
        const std::string name(binding.name);
        const GLuint blockIndex = glGetUniformBlockIndex(program, name.c_str());
        if (blockIndex == GL_INVALID_INDEX)
        {
            LogWarning("WebGL2: pipeline '{}': uniform block '{}' not found (unused?)", desc.debugName, name);
            continue;
        }
        glUniformBlockBinding(program, blockIndex, binding.slot);
    }

    // Likewise no layout(binding) for samplers: point each sampler2D at the unit of its slot.
    // Setting a uniform needs the program bound; restore the previous one afterwards.
    GLint previousProgram = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &previousProgram);
    glUseProgram(program);
    for (const TextureBinding& binding : desc.textures)
    {
        if (binding.slot >= kMaxTextures)
        {
            LogError("WebGL2: pipeline '{}': texture slot {} is out of range", desc.debugName, binding.slot);
            glUseProgram(static_cast<GLuint>(previousProgram));
            glDeleteProgram(program);
            return {};
        }
        const std::string name(binding.name);
        const GLint location = glGetUniformLocation(program, name.c_str());
        if (location < 0)
        {
            LogWarning("WebGL2: pipeline '{}': sampler '{}' not found (unused?)", desc.debugName, name);
            continue;
        }
        glUniform1i(location, static_cast<GLint>(binding.slot));
        pipeline.textures.push_back({ binding.slot, binding.sampler });
    }
    glUseProgram(static_cast<GLuint>(previousProgram));

    pipeline.program = program;
    pipeline.topology = ToGL(desc.topology);
    pipeline.rasterizer = desc.rasterizer;
    pipeline.depthStencil = desc.depthStencil;
    pipeline.blend = desc.blend;
    pipeline.debugName = desc.debugName;
    return m_pipelines.Add(std::move(pipeline));
}

void WebGLDevice::Destroy(PipelineHandle handle)
{
    if (std::optional<WebGLPipeline> pipeline = m_pipelines.Remove(handle); pipeline && MakeCurrent())
    {
        glDeleteProgram(pipeline->program);
    }
}

ICommandList* WebGLDevice::BeginFrame()
{
    if (m_inFrame)
    {
        LogError("WebGL2: BeginFrame called twice without EndFrame");
        return nullptr;
    }
    if (!MakeCurrent())
    {
        return nullptr;
    }

    SyncSwapchainSize();
    glBindVertexArray(m_vertexArray);
    m_commandList->Reset();
    m_inFrame = true;
    return m_commandList.get();
}

void WebGLDevice::EndFrame()
{
    if (!m_inFrame)
    {
        LogError("WebGL2: EndFrame called without BeginFrame");
        return;
    }
    m_commandList->Finish();
    m_inFrame = false;
    // Nothing to present: the browser shows the canvas when control returns to the event loop.
}

bool WebGLDevice::MakeCurrent() const
{
    if (m_context == 0)
    {
        LogError("WebGL2: device is not initialized");
        return false;
    }
    // Other code on the page (e.g. Qt) may have made its own context current.
    if (emscripten_webgl_get_current_context() == m_context)
    {
        return true;
    }
    const EMSCRIPTEN_RESULT result = emscripten_webgl_make_context_current(m_context);
    if (result != EMSCRIPTEN_RESULT_SUCCESS)
    {
        LogError("WebGL2: emscripten_webgl_make_context_current failed ({})", static_cast<int>(result));
        return false;
    }
    return true;
}

void WebGLDevice::QueryCaps()
{
    m_caps = {};
    m_caps.computeShaders = false;
    m_caps.clipSpaceDepthZeroToOne = false;
    m_caps.maxTextureSize = GetGLInteger(GL_MAX_TEXTURE_SIZE);
    m_caps.maxVertexAttributes = GetGLInteger(GL_MAX_VERTEX_ATTRIBS);
    m_caps.maxUniformBufferSize = GetGLInteger(GL_MAX_UNIFORM_BLOCK_SIZE);
    m_caps.uniformBufferOffsetAlignment = std::max(GetGLInteger(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT), 1u);
}

void WebGLDevice::SyncSwapchainSize()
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

    if (extent != m_swapchainExtent)
    {
        emscripten_set_canvas_element_size(m_canvasSelector.c_str(), static_cast<int>(extent.width),
                                           static_cast<int>(extent.height));
        m_swapchainExtent = extent;
    }
}

void WebGLDevice::ReleaseAllResources()
{
    const size_t leaked = m_buffers.Count() + m_textures.Count() + m_shaders.Count() + m_pipelines.Count();
    if (leaked > 0)
    {
        LogWarning("WebGL2: releasing {} resources still alive at shutdown ({} buffers, {} textures, {} shaders, "
                   "{} pipelines)",
                   leaked, m_buffers.Count(), m_textures.Count(), m_shaders.Count(), m_pipelines.Count());
    }

    m_buffers.ForEach([](WebGLBuffer& buffer) { glDeleteBuffers(1, &buffer.id); });
    m_textures.ForEach([](WebGLTexture& texture) { glDeleteTextures(1, &texture.id); });
    m_shaders.ForEach([](WebGLShader& shader) { glDeleteShader(shader.id); });
    m_pipelines.ForEach([](WebGLPipeline& pipeline) { glDeleteProgram(pipeline.program); });
    m_buffers.Clear();
    m_textures.Clear();
    m_shaders.Clear();
    m_pipelines.Clear();

    // Samplers are device-owned, not handle resources: no leak to report.
    for (auto& byAddress : m_samplers)
    {
        for (auto& byMips : byAddress)
        {
            for (GLuint& sampler : byMips)
            {
                if (sampler != 0)
                {
                    glDeleteSamplers(1, &sampler);
                    sampler = 0;
                }
            }
        }
    }
}

} // namespace particles::rhi
