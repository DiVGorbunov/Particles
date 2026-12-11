#include "rhi/webgl/WebGLCommandList.h"

#include "particles/core/Log.h"
#include "rhi/webgl/WebGLDevice.h"

#include <cmath>
#include <cstdint>

namespace particles::rhi {

namespace {

const void* ToGLOffset(uint64_t offset)
{
    return reinterpret_cast<const void*>(static_cast<uintptr_t>(offset));
}

GLboolean ToGLBool(bool value)
{
    return value ? GL_TRUE : GL_FALSE;
}

} // namespace

WebGLCommandList::WebGLCommandList(WebGLDevice& device)
    : m_device(device)
{
}

void WebGLCommandList::Reset()
{
    m_pipeline = {};
    m_pipelineDirty = true;
    m_vertexBuffers = {};
    m_vertexInputDirty = true;
    m_textures = {};
    m_texturesDirty = true;
    m_indexBuffer = {};
    m_indexOffset = 0;
    m_inRenderPass = false;
}

void WebGLCommandList::Finish()
{
    if (m_inRenderPass)
    {
        LogError("WebGL2: frame ended inside a render pass");
        EndRenderPass();
    }
}

void WebGLCommandList::BeginRenderPass(const RenderPassDesc& desc)
{
    if (m_inRenderPass)
    {
        LogError("WebGL2: BeginRenderPass '{}' inside another render pass", desc.debugName);
        return;
    }
    GLuint framebuffer = 0;
    m_offscreen = !desc.colorTargets.empty() || desc.depthTarget;
    if (m_offscreen)
    {
        framebuffer = m_device.GetFramebuffer(desc.colorTargets, desc.depthTarget, m_targetExtent);
        if (framebuffer == 0)
        {
            m_offscreen = false;
            return; // logged; draws fail as outside a render pass
        }
    }
    else
    {
        m_targetExtent = m_device.GetSwapchainExtent();
    }
    m_inRenderPass = true;

    const auto width = static_cast<GLsizei>(m_targetExtent.width);
    const auto height = static_cast<GLsizei>(m_targetExtent.height);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glViewport(0, 0, width, height);
    glDepthRangef(0.0f, 1.0f);
    // Scissor is always on, as in D3D12; by default it covers the whole target.
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, width, height);

    // glClear obeys the write masks, so open them; the pipeline restores its own at the next draw.
    if (m_offscreen)
    {
        if (desc.colorLoadOp == LoadOp::Clear)
        {
            glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            const GLfloat color[] = { desc.clearColor.r, desc.clearColor.g, desc.clearColor.b, desc.clearColor.a };
            for (size_t i = 0; i < desc.colorTargets.size(); ++i)
            {
                glClearBufferfv(GL_COLOR, static_cast<GLint>(i), color);
            }
        }
        if (desc.depthTarget && desc.depthLoadOp == LoadOp::Clear)
        {
            const WebGLTexture* depth = m_device.GetTexture(desc.depthTarget);
            glDepthMask(GL_TRUE);
            if (depth->format == Format::D24UnormS8Uint)
            {
                glClearBufferfi(GL_DEPTH_STENCIL, 0, desc.clearDepth, 0);
            }
            else
            {
                glClearBufferfv(GL_DEPTH, 0, &desc.clearDepth);
            }
        }
        m_pipelineDirty = true;
        return;
    }
    GLbitfield clearMask = 0;
    if (desc.colorLoadOp == LoadOp::Clear)
    {
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glClearColor(desc.clearColor.r, desc.clearColor.g, desc.clearColor.b, desc.clearColor.a);
        clearMask |= GL_COLOR_BUFFER_BIT;
    }
    if (desc.depthLoadOp == LoadOp::Clear)
    {
        glDepthMask(GL_TRUE);
        glClearDepthf(desc.clearDepth);
        clearMask |= GL_DEPTH_BUFFER_BIT;
    }
    if (clearMask != 0)
    {
        glClear(clearMask);
    }
    m_pipelineDirty = true;
}

void WebGLCommandList::EndRenderPass()
{
    if (!m_inRenderPass)
    {
        LogError("WebGL2: EndRenderPass without BeginRenderPass");
        return;
    }
    m_inRenderPass = false;
    if (m_offscreen)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        m_offscreen = false;
    }
}

void WebGLCommandList::CopyTexture(TextureHandle source, TextureHandle destination)
{
    if (m_inRenderPass)
    {
        LogError("WebGL2: CopyTexture inside a render pass");
        return;
    }
    const WebGLTexture* from = m_device.GetTexture(source);
    const WebGLTexture* to = m_device.GetTexture(destination);
    if (from == nullptr || to == nullptr || !from->renderTarget || !to->renderTarget || from->format != to->format ||
        from->width != to->width || from->height != to->height)
    {
        LogError("WebGL2: CopyTexture needs two render target textures of one size and format");
        return;
    }
    // A blit between two framebuffers: color or depth, at the same size, so no filtering.
    const bool depth = IsDepthFormat(from->format);
    Extent2D extent;
    const GLuint read = depth ? m_device.GetFramebuffer({}, source, extent)
                              : m_device.GetFramebuffer({ &source, 1 }, {}, extent);
    const GLuint draw = depth ? m_device.GetFramebuffer({}, destination, extent)
                              : m_device.GetFramebuffer({ &destination, 1 }, {}, extent);
    if (read == 0 || draw == 0)
    {
        return; // logged
    }
    const auto width = static_cast<GLint>(from->width);
    const auto height = static_cast<GLint>(from->height);
    // Blits obey the scissor test and the write masks.
    glDisable(GL_SCISSOR_TEST);
    if (depth)
    {
        glDepthMask(GL_TRUE);
    }
    else
    {
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, read);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
    glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, depth ? GL_DEPTH_BUFFER_BIT : GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    m_pipelineDirty = true; // the masks are the pipeline's again at the next draw
}

void WebGLCommandList::SetPipeline(PipelineHandle pipeline)
{
    if (pipeline != m_pipeline)
    {
        m_pipeline = pipeline;
        m_pipelineDirty = true;
        m_vertexInputDirty = true;
        m_texturesDirty = true;
    }
}

void WebGLCommandList::SetViewport(const Viewport& viewport)
{
    // RHI rectangles are top-left based; GL's default framebuffer is bottom-left based. In a
    // texture GL row 0 is the first row in memory, which is the RHI's top row: no flip there.
    const auto x = static_cast<GLint>(std::lround(viewport.x));
    const auto width = static_cast<GLsizei>(std::lround(viewport.width));
    const auto height = static_cast<GLsizei>(std::lround(viewport.height));
    const auto top = static_cast<GLint>(std::lround(viewport.y));
    const GLint y = m_offscreen ? top : static_cast<GLint>(m_targetExtent.height) - top - height;
    glViewport(x, y, width, height);
    glDepthRangef(viewport.minDepth, viewport.maxDepth);
}

void WebGLCommandList::SetScissor(const Rect& scissor)
{
    const auto height = static_cast<GLsizei>(scissor.height);
    const GLint y = m_offscreen ? scissor.y : static_cast<GLint>(m_targetExtent.height) - scissor.y - height;
    glScissor(scissor.x, y, static_cast<GLsizei>(scissor.width), height);
}

void WebGLCommandList::SetVertexBuffer(uint32_t slot, BufferHandle buffer, uint32_t offset)
{
    if (slot >= kMaxVertexBuffers)
    {
        LogError("WebGL2: vertex buffer slot {} is out of range", slot);
        return;
    }
    m_vertexBuffers[slot] = { buffer, offset };
    m_vertexInputDirty = true;
}

void WebGLCommandList::SetIndexBuffer(BufferHandle buffer, IndexFormat format, uint32_t offset)
{
    if (offset % IndexSize(format) != 0)
    {
        LogError("WebGL2: index buffer offset {} is not a multiple of the index size", offset);
        return;
    }
    m_indexBuffer = buffer;
    m_indexFormat = format;
    m_indexOffset = offset;
}

void WebGLCommandList::SetUniformBuffer(uint32_t slot, BufferHandle handle, uint32_t offset, uint32_t size)
{
    const WebGLBuffer* buffer = m_device.GetBuffer(handle);
    if (slot >= kMaxUniformBuffers || buffer == nullptr || buffer->usage != BufferUsage::Uniform)
    {
        LogError("WebGL2: SetUniformBuffer needs a valid uniform buffer and slot < {}", kMaxUniformBuffers);
        return;
    }
    if (offset % m_device.GetCaps().uniformBufferOffsetAlignment != 0 ||
        static_cast<uint64_t>(offset) + size > buffer->size)
    {
        LogError("WebGL2: SetUniformBuffer range {}+{} is misaligned or outside '{}'", offset, size,
                 buffer->debugName);
        return;
    }
    // Indexed uniform buffer bindings are context state, not VAO state: bind right away.
    glBindBufferRange(GL_UNIFORM_BUFFER, slot, buffer->id, offset, size);
}

void WebGLCommandList::SetTexture(uint32_t slot, TextureHandle texture)
{
    if (slot >= kMaxTextures)
    {
        LogError("WebGL2: texture slot {} is out of range", slot);
        return;
    }
    m_textures[slot] = texture;
    m_texturesDirty = true;
}

void WebGLCommandList::Draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex)
{
    if (vertexCount == 0 || instanceCount == 0)
    {
        return;
    }
    const WebGLPipeline* pipeline = PrepareDraw();
    if (pipeline == nullptr)
    {
        return;
    }
    glDrawArraysInstanced(pipeline->topology, static_cast<GLint>(firstVertex), static_cast<GLsizei>(vertexCount),
                          static_cast<GLsizei>(instanceCount));
}

void WebGLCommandList::DrawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex)
{
    if (indexCount == 0 || instanceCount == 0)
    {
        return;
    }
    const WebGLBuffer* indexBuffer = m_device.GetBuffer(m_indexBuffer);
    if (indexBuffer == nullptr || indexBuffer->usage != BufferUsage::Index)
    {
        LogError("WebGL2: DrawIndexed without a valid index buffer");
        return;
    }
    const WebGLPipeline* pipeline = PrepareDraw();
    if (pipeline == nullptr)
    {
        return;
    }

    // The element array binding is VAO state that buffer uploads may change, so bind per draw.
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer->id);
    const uint64_t byteOffset = m_indexOffset + static_cast<uint64_t>(firstIndex) * IndexSize(m_indexFormat);
    glDrawElementsInstanced(pipeline->topology, static_cast<GLsizei>(indexCount), ToGL(m_indexFormat),
                            ToGLOffset(byteOffset), static_cast<GLsizei>(instanceCount));
}

const WebGLPipeline* WebGLCommandList::PrepareDraw()
{
    if (!m_inRenderPass)
    {
        LogError("WebGL2: draw outside a render pass");
        return nullptr;
    }
    const WebGLPipeline* pipeline = m_device.GetPipeline(m_pipeline);
    if (pipeline == nullptr)
    {
        LogError("WebGL2: draw without a valid pipeline");
        return nullptr;
    }

    if (m_pipelineDirty)
    {
        ApplyPipelineState(*pipeline);
        m_pipelineDirty = false;
    }
    if (m_vertexInputDirty)
    {
        if (!ApplyVertexInput(*pipeline))
        {
            return nullptr;
        }
        m_vertexInputDirty = false;
    }
    if (m_texturesDirty)
    {
        if (!ApplyTextures(*pipeline))
        {
            return nullptr;
        }
        m_texturesDirty = false;
    }
    return pipeline;
}

bool WebGLCommandList::ApplyTextures(const WebGLPipeline& pipeline)
{
    // Texture units and their sampler objects are context state; only the units the
    // pipeline samples are touched.
    for (const WebGLTextureBinding& binding : pipeline.textures)
    {
        const WebGLTexture* texture = m_device.GetTexture(m_textures[binding.slot]);
        if (texture == nullptr)
        {
            LogError("WebGL2: pipeline '{}' samples texture slot {}, which has no valid texture", pipeline.debugName,
                     binding.slot);
            return false;
        }
        glActiveTexture(GL_TEXTURE0 + binding.slot);
        glBindTexture(texture->target, texture->id);
        glBindSampler(binding.slot, m_device.GetSampler(binding.sampler, texture->mipmapped));
    }
    glActiveTexture(GL_TEXTURE0);
    return true;
}

void WebGLCommandList::ApplyPipelineState(const WebGLPipeline& pipeline)
{
    glUseProgram(pipeline.program);

    const RasterizerState& raster = pipeline.rasterizer;
    if (raster.cullMode == CullMode::None)
    {
        glDisable(GL_CULL_FACE);
    }
    else
    {
        glEnable(GL_CULL_FACE);
        glCullFace(raster.cullMode == CullMode::Front ? GL_FRONT : GL_BACK);
    }
    glFrontFace(raster.frontFace == FrontFace::CounterClockwise ? GL_CCW : GL_CW);

    // As in D3D, disabling the depth test also disables depth writes.
    const DepthStencilState& depth = pipeline.depthStencil;
    if (depth.depthTestEnable)
    {
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(ToGL(depth.depthCompare));
    }
    else
    {
        glDisable(GL_DEPTH_TEST);
    }
    glDepthMask(ToGLBool(depth.depthWriteEnable));

    const BlendState& blend = pipeline.blend;
    if (blend.enable)
    {
        glEnable(GL_BLEND);
        glBlendFuncSeparate(ToGL(blend.srcColor), ToGL(blend.dstColor), ToGL(blend.srcAlpha), ToGL(blend.dstAlpha));
        glBlendEquationSeparate(ToGL(blend.colorOp), ToGL(blend.alphaOp));
    }
    else
    {
        glDisable(GL_BLEND);
    }
    glColorMask(ToGLBool(blend.writeMask & ColorWrite::Red), ToGLBool(blend.writeMask & ColorWrite::Green),
                ToGLBool(blend.writeMask & ColorWrite::Blue), ToGLBool(blend.writeMask & ColorWrite::Alpha));
}

bool WebGLCommandList::ApplyVertexInput(const WebGLPipeline& pipeline)
{
    uint32_t enabledAttributes = 0;
    for (const VertexAttribute& attribute : pipeline.attributes)
    {
        const VertexBufferBinding& binding = m_vertexBuffers[attribute.bufferSlot];
        const WebGLBuffer* buffer = m_device.GetBuffer(binding.buffer);
        if (buffer == nullptr || buffer->usage != BufferUsage::Vertex)
        {
            LogError("WebGL2: pipeline '{}' reads vertex buffer slot {}, which has no valid vertex buffer",
                     pipeline.debugName, attribute.bufferSlot);
            return false;
        }

        const VertexBufferLayout& layout = pipeline.vertexBuffers[attribute.bufferSlot];
        const GLVertexFormat format = ToGLVertexFormat(attribute.format);
        glBindBuffer(GL_ARRAY_BUFFER, buffer->id);
        glVertexAttribPointer(attribute.location, format.components, format.type, format.normalized,
                              static_cast<GLsizei>(layout.stride),
                              ToGLOffset(static_cast<uint64_t>(binding.offset) + attribute.offset));
        glVertexAttribDivisor(attribute.location, layout.stepRate == VertexStepRate::PerInstance ? 1 : 0);
        enabledAttributes |= 1u << attribute.location;
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);

    for (uint32_t location = 0; location < kMaxVertexAttributes; ++location)
    {
        const uint32_t bit = 1u << location;
        if ((enabledAttributes & bit) && !(m_enabledAttributes & bit))
        {
            glEnableVertexAttribArray(location);
        }
        else if (!(enabledAttributes & bit) && (m_enabledAttributes & bit))
        {
            glDisableVertexAttribArray(location);
        }
    }
    m_enabledAttributes = enabledAttributes;
    return true;
}

} // namespace particles::rhi
