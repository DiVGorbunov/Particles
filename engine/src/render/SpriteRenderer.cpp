#include "render/SpriteRenderer.h"

#include "particles/core/Image.h"
#include "particles/core/Log.h"
#include "particles/rhi/CommandList.h"
#include "particles/rhi/Device.h"
#include "particles/simulation/ParticleSystemInstance.h"
#include "render/FrameConstants.h"
#include "render/GpuAssetCache.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <string>

namespace particles {

namespace {

// GLSL ES 3.00 for the WebGL2 backend. With DX12 these become HLSL compiled for both backends.
constexpr const char* kVertexShaderSource = "#version 300 es\n" PARTICLES_GLSL_FRAME_CONSTANTS R"(
layout(location = 0) in vec2 aCorner;    // quad corner, -0.5..0.5
layout(location = 1) in vec4 aInstance;  // xyz: world position, w: size
layout(location = 2) in vec4 aColor;
layout(location = 3) in vec4 aVelocity;  // xyz: world velocity (0 = upright), w: stretch (length / width)
layout(location = 4) in vec4 aFrameRect; // xy: top-left UV of the flipbook frame, zw: its UV size
layout(location = 5) in float aRotation; // radians, counter-clockwise on screen

out vec2 vTexCoord;
out vec4 vColor;

void main()
{
    vColor = aColor;
    // Corner +y is the top of the sprite; texture rows go top to bottom.
    vTexCoord = aFrameRect.xy + vec2(aCorner.x + 0.5, 0.5 - aCorner.y) * aFrameRect.zw;

    // Billboard expanded in view space, so it always faces the camera. Its X axis follows the
    // velocity as seen on the view plane, and the quad is stretched along it.
    vec4 viewPosition = uView * vec4(aInstance.xyz, 1.0);
    vec3 viewVelocity = mat3(uView) * aVelocity.xyz;
    float speed = length(viewVelocity);
    float planarSpeed = length(viewVelocity.xy);
    vec2 axisX = planarSpeed > 1e-6 ? viewVelocity.xy / planarSpeed : vec2(1.0, 0.0);
    // Turn the quad on the view plane.
    float c = cos(aRotation);
    float s = sin(aRotation);
    axisX = vec2(c * axisX.x - s * axisX.y, s * axisX.x + c * axisX.y);
    vec2 axisY = vec2(-axisX.y, axisX.x);

    // Flying towards or away from the camera foreshortens the streak.
    float facing = speed > 1e-6 ? planarSpeed / speed : 0.0;
    float stretch = 1.0 + (aVelocity.w - 1.0) * facing;

    viewPosition.xy += (axisX * (aCorner.x * stretch) + axisY * aCorner.y) * aInstance.w;
    gl_Position = uProjection * viewPosition;
}
)";

// After the #version line (see MakePixelShaderSource).
constexpr const char* kPixelShaderBody = R"(
precision mediump float;

uniform sampler2D uSprite;

in vec2 vTexCoord;
in vec4 vColor;

out vec4 outColor;

void main()
{
    vec4 color = texture(uSprite, vTexCoord) * vColor;
#ifdef ALPHA_CUTOUT
    if (color.a < 0.5)
    {
        discard;
    }
    color.a = 1.0;
#endif
    outColor = color;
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
constexpr uint32_t kDefaultTextureSize = 64;

// Sprite for emitters without a texture: white with a soft round alpha falloff,
// 1 at the center and 0 at the inscribed circle.
std::vector<uint8_t> BuildDefaultSprite()
{
    std::vector<uint8_t> pixels(kDefaultTextureSize * kDefaultTextureSize * 4);
    for (uint32_t y = 0; y < kDefaultTextureSize; ++y)
    {
        for (uint32_t x = 0; x < kDefaultTextureSize; ++x)
        {
            const float u = (static_cast<float>(x) + 0.5f) / kDefaultTextureSize - 0.5f;
            const float v = (static_cast<float>(y) + 0.5f) / kDefaultTextureSize - 0.5f;
            const float falloff = std::clamp(1.0f - std::sqrt(u * u + v * v) * 2.0f, 0.0f, 1.0f);
            uint8_t* pixel = &pixels[(y * kDefaultTextureSize + x) * 4];
            pixel[0] = pixel[1] = pixel[2] = 255;
            pixel[3] = static_cast<uint8_t>(falloff * falloff * 255.0f + 0.5f);
        }
    }
    return pixels;
}

// How a sprite texture splits into flipbook frames.
struct FrameLayout
{
    uint32_t columns = 1;
    uint32_t frameCount = 1;
    float frameU = 1.0f; // frame size in UV
    float frameV = 1.0f;
};

FrameLayout GetFrameLayout(const SpriteAnimation& animation, const Image& image)
{
    const uint32_t frameWidth = animation.frameWidth > 0 ? std::min(animation.frameWidth, image.width) : image.width;
    const uint32_t frameHeight =
        animation.frameHeight > 0 ? std::min(animation.frameHeight, image.height) : image.height;

    FrameLayout layout;
    layout.columns = image.width / frameWidth;
    const uint32_t rows = image.height / frameHeight;
    const uint32_t cells = layout.columns * rows;
    layout.frameCount = animation.frameCount > 0 ? std::min(animation.frameCount, cells) : cells;
    layout.frameU = static_cast<float>(frameWidth) / static_cast<float>(image.width);
    layout.frameV = static_cast<float>(frameHeight) / static_cast<float>(image.height);
    return layout;
}

uint32_t GetFrameIndex(const SpriteAnimation& animation, uint32_t frameCount, float age, float lifetime)
{
    if (frameCount <= 1)
    {
        return 0;
    }

    if (animation.timing == SpriteAnimationTiming::OverLifetime)
    {
        const float progress = std::clamp(age / lifetime, 0.0f, 1.0f);
        const float frames = std::max(animation.cycles, 0.0f) * static_cast<float>(frameCount);
        // The last moment of life shows the last frame instead of wrapping to the first.
        const float frame = std::min(progress * frames, std::max(frames - 1.0f, 0.0f));
        return static_cast<uint32_t>(frame) % frameCount;
    }

    const auto frame = static_cast<uint64_t>(std::max(age * animation.framesPerSecond, 0.0f));
    return animation.loop ? static_cast<uint32_t>(frame % frameCount)
                          : static_cast<uint32_t>(std::min<uint64_t>(frame, frameCount - 1));
}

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
        .width = kDefaultTextureSize,
        .height = kDefaultTextureSize,
        .format = rhi::Format::RGBA8Unorm,
        .initialData = defaultSprite.data(),
        .generateMips = true,
        .debugName = "SpriteDefaultTexture",
    });
    m_vertexShader = device.CreateShader({
        .stage = rhi::ShaderStage::Vertex,
        .source = kVertexShaderSource,
        .debugName = "SpriteVS",
    });
    const std::string pixelShader = MakePixelShaderSource(kPixelShaderBody, false);
    m_pixelShader = device.CreateShader({
        .stage = rhi::ShaderStage::Pixel,
        .source = pixelShader,
        .debugName = "SpritePS",
    });
    const std::string cutoutPixelShader = MakePixelShaderSource(kPixelShaderBody, true);
    m_cutoutPixelShader = device.CreateShader({
        .stage = rhi::ShaderStage::Pixel,
        .source = cutoutPixelShader,
        .debugName = "SpriteCutoutPS",
    });

    if (!m_quadVertices || !m_quadIndices || !m_defaultTexture || !m_vertexShader || !m_pixelShader ||
        !m_cutoutPixelShader || !EnsureInstanceCapacity(kInitialInstanceCapacity))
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
    pipeline.textures = textures;
    pipeline.topology = rhi::PrimitiveTopology::TriangleList;
    pipeline.colorFormat = device.GetSwapchainColorFormat();
    pipeline.depthFormat = device.GetSwapchainDepthFormat();

    // One pipeline per blend mode; everything else is shared. Blended sprites test against the
    // scene depth but never write it; opaque ones are cut out by alpha and write it.
    for (const BlendMode mode : kBlendModes)
    {
        const std::string name = "Sprites" + std::string(GetBlendModeName(mode));
        pipeline.pixelShader = IsOpaque(mode) ? m_cutoutPixelShader : m_pixelShader;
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
    m_device->Destroy(m_pixelShader);
    m_device->Destroy(m_cutoutPixelShader);
    m_device->Destroy(m_defaultTexture);
    m_device->Destroy(m_instances);
    m_device->Destroy(m_quadIndices);
    m_device->Destroy(m_quadVertices);

    m_vertexShader = {};
    m_pixelShader = {};
    m_cutoutPixelShader = {};
    m_defaultTexture = {};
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

    // Sprite texture and its flipbook layout; the default dot is a single frame.
    rhi::TextureHandle texture = m_assets->GetTexture(renderer->texture);
    const bool textured = static_cast<bool>(texture);
    if (!textured)
    {
        texture = m_defaultTexture;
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
