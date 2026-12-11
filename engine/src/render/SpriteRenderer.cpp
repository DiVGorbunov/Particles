#include "render/SpriteRenderer.h"

#include "particles/core/Image.h"
#include "particles/core/Log.h"
#include "particles/rhi/CommandList.h"
#include "particles/rhi/Device.h"
#include "particles/simulation/ParticleSystemInstance.h"
#include "render/FrameConstants.h"
#include "render/GpuAssetCache.h"
#include "render/SceneTargets.h"
#include "render/SpriteCommon.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <string>

namespace particles {

namespace {

// GLSL ES 3.00 for the WebGL2 backend. With DX12 these become HLSL compiled for both backends.
// After the #version line, the FrameConstants block, the color conversion and the billboard
// functions.
constexpr const char* kVertexShaderBody = R"(
layout(location = 0) in vec2 aCorner;    // quad corner, -0.5..0.5
layout(location = 1) in vec4 aInstance;  // xyz: world position, w: size
layout(location = 2) in vec4 aColor;     // as the editor shows it (sRGB)
layout(location = 3) in vec4 aVelocity;  // xyz: world velocity (0 = upright), w: stretch (length / width)
layout(location = 4) in vec4 aFrameRect; // xy: top-left UV of the flipbook frame, zw: its UV size
layout(location = 5) in float aRotation; // radians, counter-clockwise on screen
layout(location = 6) in vec3 aParams;    // x: soft fade distance, y: intensity, z: distortion strength

out vec2 vTexCoord;
out vec4 vColor;
out vec4 vParams;
out vec4 vDistortion;

void main()
{
    vColor = vec4(SrgbToLinear(aColor.rgb) * aParams.y, aColor.a);
    vParams = vec4(aParams, 0.0);
    // Corner +y is the top of the sprite; texture rows go top to bottom.
    vTexCoord = aFrameRect.xy + vec2(aCorner.x + 0.5, 0.5 - aCorner.y) * aFrameRect.zw;
    vec2 axisX;
    gl_Position = BillboardCorner(aInstance.xyz, aVelocity.xyz, aVelocity.w, aRotation, aInstance.w, aCorner, axisX);
    vDistortion = DistortionFrame(aInstance.xyz, axisX, aInstance.w, aParams.z);
}
)";

constexpr float kQuadCorners[] = {
    -0.5f, -0.5f,
     0.5f, -0.5f,
     0.5f,  0.5f,
    -0.5f,  0.5f,
};
constexpr uint16_t kQuadIndices[] = { 0, 1, 2, 0, 2, 3 };

constexpr uint32_t kInitialInstanceCapacity = 1024;
constexpr uint32_t kSpriteTextureSlot = 0;

} // namespace

SpriteRenderer::~SpriteRenderer()
{
    Shutdown();
}

bool SpriteRenderer::Init(rhi::IDevice& device, GpuAssetCache& assets)
{
    m_device = &device;
    m_assets = &assets;

    m_quadVertices = device.CreateBuffer({
        .usage = rhi::BufferUsage::Vertex,
        .memory = rhi::BufferMemory::Static,
        .size = sizeof(kQuadCorners),
        .initialData = kQuadCorners,
        .debugName = "SpriteQuadVertices",
    });
    m_quadIndices = device.CreateBuffer({
        .usage = rhi::BufferUsage::Index,
        .memory = rhi::BufferMemory::Static,
        .size = sizeof(kQuadIndices),
        .initialData = kQuadIndices,
        .debugName = "SpriteQuadIndices",
    });
    const std::vector<uint8_t> defaultSprite = BuildDefaultSprite();
    m_defaultTexture = device.CreateTexture({
        .width = kDefaultSpriteSize,
        .height = kDefaultSpriteSize,
        .format = rhi::Format::RGBA8Unorm,
        .initialData = defaultSprite.data(),
        .generateMips = true,
        .debugName = "SpriteDefaultTexture",
    });
    const std::vector<uint8_t> defaultDistortion = BuildDefaultDistortionSprite();
    m_defaultDistortionTexture = device.CreateTexture({
        .width = kDefaultDistortionSize,
        .height = kDefaultDistortionSize,
        .format = rhi::Format::RGBA8Unorm,
        .initialData = defaultDistortion.data(),
        .generateMips = true,
        .debugName = "SpriteDefaultDistortionTexture",
    });
    const std::string vertexShader =
        JoinGlsl({ PARTICLES_GLSL_FRAME_CONSTANTS, PARTICLES_GLSL_COLOR, kBillboardGlsl, kVertexShaderBody });
    m_vertexShader = device.CreateShader({
        .stage = rhi::ShaderStage::Vertex,
        .source = vertexShader,
        .debugName = "SpriteVS",
    });
    bool shadersCreated = static_cast<bool>(m_vertexShader);
    for (size_t i = 0; i < m_pixelShaders.size(); ++i)
    {
        const auto variant = static_cast<PixelShaderVariant>(i);
        const std::string pixelShader = MakePixelShaderSource(kSpritePixelShaderBody, variant);
        m_pixelShaders[i] = device.CreateShader({
            .stage = rhi::ShaderStage::Pixel,
            .source = pixelShader,
            .debugName = "SpritePS",
        });
        shadersCreated = shadersCreated && static_cast<bool>(m_pixelShaders[i]);
    }

    if (!m_quadVertices || !m_quadIndices || !m_defaultTexture || !m_defaultDistortionTexture || !shadersCreated ||
        !EnsureInstanceCapacity(kInitialInstanceCapacity))
    {
        Shutdown();
        return false;
    }

    constexpr rhi::VertexBufferLayout vertexBuffers[] = {
        { .slot = 0, .stride = 2 * sizeof(float), .stepRate = rhi::VertexStepRate::PerVertex },
        { .slot = 1, .stride = sizeof(InstanceData), .stepRate = rhi::VertexStepRate::PerInstance },
    };
    constexpr rhi::VertexAttribute vertexAttributes[] = {
        { .location = 0, .format = rhi::Format::RG32Float, .bufferSlot = 0, .offset = 0 },
        { .location = 1, .format = rhi::Format::RGBA32Float, .bufferSlot = 1, .offset = offsetof(InstanceData, x) },
        { .location = 2, .format = rhi::Format::RGBA8Unorm, .bufferSlot = 1, .offset = offsetof(InstanceData, color) },
        { .location = 3, .format = rhi::Format::RGBA32Float, .bufferSlot = 1, .offset = offsetof(InstanceData, vx) },
        { .location = 4, .format = rhi::Format::RGBA32Float, .bufferSlot = 1, .offset = offsetof(InstanceData, u0) },
        { .location = 5, .format = rhi::Format::R32Float, .bufferSlot = 1, .offset = offsetof(InstanceData, rotation) },
        { .location = 6, .format = rhi::Format::RGB32Float, .bufferSlot = 1, .offset = offsetof(InstanceData, softFade) },
    };
    constexpr rhi::UniformBufferBinding uniformBuffers[] = {
        { .name = "FrameConstants", .slot = kFrameConstantsSlot },
    };
    // Clamp keeps a flipbook frame from sampling across the texture edge.
    constexpr rhi::TextureBinding textures[] = {
        { .name = "uSprite", .slot = kSpriteTextureSlot,
          .sampler = { .filter = rhi::Filter::Linear, .address = rhi::AddressMode::Clamp } },
    };

    rhi::PipelineDesc pipeline;
    pipeline.vertexShader = m_vertexShader;
    pipeline.vertexBuffers = vertexBuffers;
    pipeline.vertexAttributes = vertexAttributes;
    pipeline.uniformBuffers = uniformBuffers;
    pipeline.topology = rhi::PrimitiveTopology::TriangleList;
    pipeline.depthFormat = kSceneDepthFormat;

    // One pipeline per blend mode; everything else is shared. Blended sprites test against the
    // scene depth but never write it, and fade near it; opaque ones are cut out by alpha and
    // write it.
    for (const BlendMode mode : kBlendModes)
    {
        const std::string name = "Sprites" + std::string(GetBlendModeName(mode));
        const auto pipelineTextures = MakePipelineTextures(textures, mode);
        pipeline.pixelShader = m_pixelShaders[static_cast<size_t>(GetPixelShaderVariant(mode))];
        pipeline.textures = pipelineTextures.Get();
        pipeline.colorFormat = GetSceneTargetFormat(device.GetCaps(), mode);
        pipeline.blend = ToBlendState(mode);
        pipeline.depthStencil = ToDepthState(mode);
        pipeline.debugName = name;
        rhi::PipelineHandle& handle = m_pipelines[static_cast<size_t>(mode)];
        handle = device.CreatePipeline(pipeline);
        if (!handle)
        {
            Shutdown();
            return false;
        }
    }
    return true;
}

void SpriteRenderer::Shutdown()
{
    if (m_device == nullptr)
    {
        return;
    }

    for (rhi::PipelineHandle& pipeline : m_pipelines)
    {
        m_device->Destroy(pipeline);
        pipeline = {};
    }
    m_device->Destroy(m_vertexShader);
    for (rhi::ShaderHandle& shader : m_pixelShaders)
    {
        m_device->Destroy(shader);
        shader = {};
    }
    m_device->Destroy(m_defaultTexture);
    m_device->Destroy(m_defaultDistortionTexture);
    m_device->Destroy(m_instances);
    m_device->Destroy(m_quadIndices);
    m_device->Destroy(m_quadVertices);

    m_vertexShader = {};
    m_defaultTexture = {};
    m_defaultDistortionTexture = {};
    m_instances = {};
    m_quadIndices = {};
    m_quadVertices = {};
    m_instanceCapacity = 0;
    m_instanceData.clear();
    m_batches.clear();
    m_device = nullptr;
    m_assets = nullptr;
}

void SpriteRenderer::BeginFrame(const Matrix4x4& view)
{
    m_view = view;
    m_instanceData.clear();
    m_batches.clear();
}

uint32_t SpriteRenderer::Submit(const EmitterInstance& emitter, const Matrix4x4& systemToWorld,
                                bool canExtendLastBatch)
{
    const ParticleData& particles = emitter.GetParticles();
    const EmitterAsset& asset = emitter.GetAsset();
    const auto* renderer = dynamic_cast<const SpriteRendererDesc*>(asset.renderer.get());
    if (particles.count == 0 || renderer == nullptr || m_device == nullptr)
    {
        return kNoBatch;
    }

    // Sprite texture and its flipbook layout; the default dot (or ring lens) is a single frame.
    const bool distortion = renderer->blendMode == BlendMode::Distortion;
    rhi::TextureHandle texture =
        m_assets->GetTexture(renderer->texture, distortion ? ImageColorSpace::Linear : ImageColorSpace::Srgb);
    const bool textured = static_cast<bool>(texture);
    if (!textured)
    {
        texture = distortion ? m_defaultDistortionTexture : m_defaultTexture;
    }
    const FrameLayout layout = textured ? GetFrameLayout(renderer->animation, *renderer->texture) : FrameLayout{};

    const ParticleSpace space = GetParticleSpace(asset, systemToWorld);
    const bool alignToVelocity = renderer->alignment == SpriteAlignment::Velocity;

    const auto firstInstance = static_cast<uint32_t>(m_instanceData.size());
    for (uint32_t i = 0; i < particles.count; ++i)
    {
        Float3 position = particles.position[i];
        Float3 velocity = alignToVelocity ? particles.velocity[i] : Float3{};
        float size = particles.size[i];
        if (space.local)
        {
            position = space.toWorld.TransformPoint(position);
            velocity = space.toWorld.TransformVector(velocity);
            size *= space.scale;
        }

        const uint32_t frame =
            GetFrameIndex(renderer->animation, layout.frameCount, particles.age[i], particles.lifetime[i]);
        m_instanceData.push_back({
            .x = position.x, .y = position.y, .z = position.z, .size = size,
            .vx = velocity.x, .vy = velocity.y, .vz = velocity.z,
            .stretch = alignToVelocity ? particles.stretch[i] : 1.0f,
            .u0 = static_cast<float>(frame % layout.columns) * layout.frameU,
            .v0 = static_cast<float>(frame / layout.columns) * layout.frameV,
            .du = layout.frameU,
            .dv = layout.frameV,
            .rotation = alignToVelocity ? 0.0f : particles.rotation[i],
            .color = PackRGBA8(particles.color[i]),
            .softFade = IsOpaque(renderer->blendMode) ? 0.0f : renderer->softFadeDistance,
            .intensity = renderer->intensity,
            .distortion = renderer->distortionStrength,
        });
    }
    if (renderer->blendMode == BlendMode::AlphaBlend)
    {
        SortBackToFront(firstInstance);
    }

    if (canExtendLastBatch && !m_batches.empty() && m_batches.back().blendMode == renderer->blendMode &&
        m_batches.back().texture == texture)
    {
        m_batches.back().instanceCount += particles.count;
    }
    else
    {
        m_batches.push_back({ renderer->blendMode, texture, firstInstance, particles.count });
    }
    return static_cast<uint32_t>(m_batches.size() - 1);
}

void SpriteRenderer::Upload()
{
    if (m_instanceData.empty() || m_device == nullptr)
    {
        return;
    }
    const auto instanceCount = static_cast<uint32_t>(m_instanceData.size());
    if (!EnsureInstanceCapacity(instanceCount))
    {
        m_batches.clear(); // nothing can be drawn this frame
        return;
    }
    m_device->UpdateBuffer(m_instances, 0, m_instanceData.data(), instanceCount * sizeof(InstanceData));
}

void SpriteRenderer::DrawBatch(rhi::ICommandList& commands, rhi::BufferHandle frameConstants, uint32_t batchIndex)
{
    if (batchIndex >= m_batches.size())
    {
        return;
    }
    const Batch& batch = m_batches[batchIndex];
    commands.SetPipeline(m_pipelines[static_cast<size_t>(batch.blendMode)]);
    commands.SetUniformBuffer(kFrameConstantsSlot, frameConstants, 0, sizeof(FrameConstants));
    commands.SetTexture(kSpriteTextureSlot, batch.texture);
    commands.SetVertexBuffer(0, m_quadVertices);
    commands.SetIndexBuffer(m_quadIndices, rhi::IndexFormat::UInt16);
    // No first-instance parameter in the RHI: offset the instance buffer instead.
    commands.SetVertexBuffer(1, m_instances, batch.firstInstance * static_cast<uint32_t>(sizeof(InstanceData)));
    commands.DrawIndexed(6, batch.instanceCount);
}

bool SpriteRenderer::EnsureInstanceCapacity(uint32_t count)
{
    if (count <= m_instanceCapacity && m_instances)
    {
        return true;
    }

    const uint32_t capacity = std::max({ count, m_instanceCapacity * 2, kInitialInstanceCapacity });
    const rhi::BufferHandle instances = m_device->CreateBuffer({
        .usage = rhi::BufferUsage::Vertex,
        .memory = rhi::BufferMemory::Dynamic,
        .size = capacity * static_cast<uint32_t>(sizeof(InstanceData)),
        .debugName = "SpriteInstances",
    });
    if (!instances)
    {
        return false;
    }

    m_device->Destroy(m_instances);
    m_instances = instances;
    m_instanceCapacity = capacity;
    return true;
}

void SpriteRenderer::SortBackToFront(uint32_t firstInstance)
{
    // The camera looks along -Z in view space: the farthest instance has the lowest view z.
    const auto viewDepth = [this](const InstanceData& instance) {
        return m_view.TransformPoint({ instance.x, instance.y, instance.z }).z;
    };
    std::ranges::sort(m_instanceData.begin() + firstInstance, m_instanceData.end(), std::less{}, viewDepth);
}

} // namespace particles
