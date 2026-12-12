#include "render/RibbonRenderer.h"

#include "particles/rhi/CommandList.h"
#include "particles/rhi/Device.h"
#include "particles/simulation/ParticleSystemInstance.h"
#include "render/FrameConstants.h"
#include "render/GpuAssetCache.h"
#include "render/SceneTargets.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>

namespace particles {

namespace {

// GLSL ES 3.00 for the WebGL2 backend. With DX12 these become HLSL compiled for both backends.
constexpr const char* kVertexShaderSource =
    "#version 300 es\n" PARTICLES_GLSL_FRAME_CONSTANTS PARTICLES_GLSL_COLOR R"(
layout(location = 0) in vec4 aPosition; // xyz: world position on the center line, w: half width
layout(location = 1) in vec4 aTangent;  // xyz: world direction of the center line, w: texture U
layout(location = 2) in vec3 aSide;     // x: -1 or +1, the edge of the strip; y: soft fade distance, z: intensity
layout(location = 3) in vec4 aColor;    // as the editor shows it (sRGB)

out vec2 vTexCoord;
out vec4 vColor;
out vec4 vParams;

void main()
{
    vColor = vec4(SrgbToLinear(aColor.rgb) * aSide.z, aColor.a);
    vParams = vec4(aSide.y, 0.0, 0.0, 0.0);
    vTexCoord = vec2(aTangent.w, 0.5 - 0.5 * aSide.x);

    // Move the vertex across the ribbon in view space, perpendicular to the center line and to
    // the line of sight (the camera is at the view-space origin), so the strip faces the camera
    // as much as it can. Seen exactly along the line, the strip has no width.
    vec3 viewPosition = (uView * vec4(aPosition.xyz, 1.0)).xyz;
    vec3 viewTangent = mat3(uView) * aTangent.xyz;
    vec3 across = cross(viewTangent, viewPosition);
    float acrossLength = length(across);
    across = acrossLength > 1e-6 ? across / acrossLength : vec3(0.0);
    viewPosition += across * (aSide.x * aPosition.w);
    gl_Position = uProjection * vec4(viewPosition, 1.0);
}
)";

// See MakePixelShaderSource. Like sprites, without distortion.
constexpr const char* kPixelShaderBody = R"(
uniform sampler2D uRibbon;

in vec2 vTexCoord;
in vec4 vColor;
in vec4 vParams; // x: soft fade distance

out vec4 outColor;

void main()
{
    vec4 color = texture(uRibbon, vTexCoord) * vColor;
#ifdef ALPHA_CUTOUT
    if (color.a < 0.5)
    {
        discard;
    }
    color.a = 1.0;
#else
    color.a *= SoftFade(vParams.x);
#endif
    outColor = color;
}
)";

constexpr uint32_t kInitialVertexCapacity = 4096;
constexpr uint32_t kRibbonTextureSlot = 0;
constexpr uint32_t kDefaultTextureWidth = 16;
constexpr uint32_t kDefaultTextureHeight = 64;
// Particles closer than this to the previous point of the line add nothing to it.
constexpr float kMinPointDistance = 1e-4f;

// Texture for ribbons without one: white, opaque along the middle of the strip and fading to
// transparent at both edges (V = 0 and V = 1); the same all along the ribbon.
std::vector<uint8_t> BuildDefaultTexture()
{
    std::vector<uint8_t> pixels(kDefaultTextureWidth * kDefaultTextureHeight * 4);
    for (uint32_t y = 0; y < kDefaultTextureHeight; ++y)
    {
        const float v = (static_cast<float>(y) + 0.5f) / kDefaultTextureHeight;
        const float a = 1.0f - std::abs(2.0f * v - 1.0f); // 1 in the middle, 0 at the edges
        const float alpha = a * a * (3.0f - 2.0f * a);    // smoothstep
        for (uint32_t x = 0; x < kDefaultTextureWidth; ++x)
        {
            uint8_t* pixel = &pixels[(y * kDefaultTextureWidth + x) * 4];
            pixel[0] = pixel[1] = pixel[2] = 255;
            pixel[3] = static_cast<uint8_t>(alpha * 255.0f + 0.5f);
        }
    }
    return pixels;
}

// Uniform Catmull-Rom spline: the point at `t` (0..1) between p1 and p2, with p0 and p3 their
// neighbours.
Float3 CatmullRom(const Float3& p0, const Float3& p1, const Float3& p2, const Float3& p3, float t)
{
    const float t2 = t * t;
    const float t3 = t2 * t;
    return 0.5f * (2.0f * p1 + (p2 - p0) * t + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                   (3.0f * p1 - p0 - 3.0f * p2 + p3) * t3);
}

} // namespace

RibbonRenderer::~RibbonRenderer()
{
    Shutdown();
}

bool RibbonRenderer::Init(rhi::IDevice& device, GpuAssetCache& assets)
{
    m_device = &device;
    m_assets = &assets;

    const std::vector<uint8_t> defaultTexture = BuildDefaultTexture();
    m_defaultTexture = device.CreateTexture({
        .width = kDefaultTextureWidth,
        .height = kDefaultTextureHeight,
        .format = rhi::Format::RGBA8Unorm,
        .initialData = defaultTexture.data(),
        .generateMips = true,
        .debugName = "RibbonDefaultTexture",
    });
    m_vertexShader = device.CreateShader({
        .stage = rhi::ShaderStage::Vertex,
        .source = kVertexShaderSource,
        .debugName = "RibbonVS",
    });
    const std::string pixelShader = MakePixelShaderSource(kPixelShaderBody, PixelShaderVariant::Translucent);
    m_pixelShader = device.CreateShader({
        .stage = rhi::ShaderStage::Pixel,
        .source = pixelShader,
        .debugName = "RibbonPS",
    });
    const std::string cutoutPixelShader = MakePixelShaderSource(kPixelShaderBody, PixelShaderVariant::Opaque);
    m_cutoutPixelShader = device.CreateShader({
        .stage = rhi::ShaderStage::Pixel,
        .source = cutoutPixelShader,
        .debugName = "RibbonCutoutPS",
    });
    if (!m_defaultTexture || !m_vertexShader || !m_pixelShader || !m_cutoutPixelShader ||
        !EnsureVertexCapacity(kInitialVertexCapacity))
    {
        Shutdown();
        return false;
    }

    constexpr rhi::VertexBufferLayout vertexBuffers[] = {
        { .slot = 0, .stride = sizeof(Vertex), .stepRate = rhi::VertexStepRate::PerVertex },
    };
    constexpr rhi::VertexAttribute vertexAttributes[] = {
        { .location = 0, .format = rhi::Format::RGBA32Float, .bufferSlot = 0, .offset = offsetof(Vertex, x) },
        { .location = 1, .format = rhi::Format::RGBA32Float, .bufferSlot = 0, .offset = offsetof(Vertex, tx) },
        { .location = 2, .format = rhi::Format::RGB32Float, .bufferSlot = 0, .offset = offsetof(Vertex, side) },
        { .location = 3, .format = rhi::Format::RGBA8Unorm, .bufferSlot = 0, .offset = offsetof(Vertex, color) },
    };
    constexpr rhi::UniformBufferBinding uniformBuffers[] = {
        { .name = "FrameConstants", .slot = kFrameConstantsSlot },
    };
    // Repeat lets a tiled texture wrap along the ribbon.
    constexpr rhi::TextureBinding textureBindings[] = {
        { .name = "uRibbon", .slot = kRibbonTextureSlot,
          .sampler = { .filter = rhi::Filter::Linear, .address = rhi::AddressMode::Repeat } },
    };

    rhi::PipelineDesc pipeline;
    pipeline.vertexShader = m_vertexShader;
    pipeline.vertexBuffers = vertexBuffers;
    pipeline.vertexAttributes = vertexAttributes;
    pipeline.uniformBuffers = uniformBuffers;
    pipeline.topology = rhi::PrimitiveTopology::TriangleList;
    // Both faces: which side of the strip faces the camera changes as it bends.
    pipeline.rasterizer.cullMode = rhi::CullMode::None;
    pipeline.depthFormat = kSceneDepthFormat;

    // Like sprites: blended ribbons test against the scene depth but never write it, and fade
    // near it; opaque ones are cut out by alpha and write it. No distortion.
    for (const BlendMode mode : kBlendModes)
    {
        if (mode == BlendMode::Distortion)
        {
            continue;
        }
        const std::string name = "Ribbons" + std::string(GetBlendModeName(mode));
        const auto pipelineTextures = MakePipelineTextures(textureBindings, GetPixelShaderVariant(mode));
        pipeline.pixelShader = IsOpaque(mode) ? m_cutoutPixelShader : m_pixelShader;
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

void RibbonRenderer::Shutdown()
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
    m_device->Destroy(m_vertices);

    m_vertexShader = {};
    m_pixelShader = {};
    m_cutoutPixelShader = {};
    m_defaultTexture = {};
    m_vertices = {};
    m_vertexCapacity = 0;
    m_vertexData.clear();
    m_batches.clear();
    m_particleCount = 0;
    m_device = nullptr;
    m_assets = nullptr;
}

void RibbonRenderer::BeginFrame(const Matrix4x4& /*view*/)
{
    m_vertexData.clear();
    m_batches.clear();
    m_particleCount = 0;
}

uint32_t RibbonRenderer::Submit(const EmitterInstance& emitter, const Matrix4x4& systemToWorld,
                                bool canExtendLastBatch)
{
    const ParticleData& particles = emitter.GetParticles();
    const EmitterAsset& asset = emitter.GetAsset();
    const auto* renderer = dynamic_cast<const RibbonRendererDesc*>(asset.renderer.get());
    if (particles.count < 2 || renderer == nullptr || m_device == nullptr ||
        renderer->blendMode == BlendMode::Distortion) // not supported
    {
        return kNoBatch;
    }

    // 1. The particles as points of the center line in world space, newest first (particles
    //    are stored oldest first). Points on top of the previous one would have no direction.
    const ParticleSpace space = GetParticleSpace(asset, systemToWorld);
    m_particlePoints.clear();
    for (uint32_t i = particles.count; i-- > 0;)
    {
        Point point{ particles.position[i], particles.size[i], particles.color[i] };
        if (space.local)
        {
            point.position = space.toWorld.TransformPoint(point.position);
            point.size *= space.scale;
        }
        if (!m_particlePoints.empty() &&
            Length(point.position - m_particlePoints.back().position) < kMinPointDistance)
        {
            continue;
        }
        m_particlePoints.push_back(point);
    }
    if (m_particlePoints.size() < 2)
    {
        return kNoBatch;
    }

    // 2. A smooth curve through them: `subdivisions` points between two particles on a
    //    Catmull-Rom spline (the end points stand in for their missing neighbours); size and
    //    color in between change linearly.
    const std::vector<Point>& points = m_particlePoints;
    const size_t last = points.size() - 1;
    const uint32_t subdivisions = std::min(renderer->subdivisions, 16u);
    m_curve.clear();
    for (size_t i = 0; i < last; ++i)
    {
        const Point& p1 = points[i];
        const Point& p2 = points[i + 1];
        const Float3& p0 = points[i > 0 ? i - 1 : i].position;
        const Float3& p3 = points[std::min(i + 2, last)].position;
        m_curve.push_back(p1);
        for (uint32_t k = 1; k <= subdivisions; ++k)
        {
            const float t = static_cast<float>(k) / static_cast<float>(subdivisions + 1);
            m_curve.push_back({ CatmullRom(p0, p1.position, p2.position, p3, t), Lerp(p1.size, p2.size, t),
                                Lerp(p1.color, p2.color, t) });
        }
    }
    m_curve.push_back(points[last]);

    // 3. Triangles.
    const auto firstVertex = static_cast<uint32_t>(m_vertexData.size());
    AppendStrip(*renderer);
    const auto vertexCount = static_cast<uint32_t>(m_vertexData.size()) - firstVertex;
    m_particleCount += particles.count;

    rhi::TextureHandle texture = m_assets->GetTexture(renderer->texture);
    if (!texture)
    {
        texture = m_defaultTexture;
    }
    if (canExtendLastBatch && !m_batches.empty() && m_batches.back().blendMode == renderer->blendMode &&
        m_batches.back().texture == texture)
    {
        m_batches.back().vertexCount += vertexCount;
    }
    else
    {
        m_batches.push_back({ renderer->blendMode, texture, firstVertex, vertexCount });
    }
    return static_cast<uint32_t>(m_batches.size() - 1);
}

void RibbonRenderer::AppendStrip(const RibbonRendererDesc& renderer)
{
    const std::vector<Point>& curve = m_curve;
    const size_t count = curve.size();

    // Distance along the line from its newest end, for the texture's U.
    float totalLength = 0.0f;
    for (size_t i = 1; i < count; ++i)
    {
        totalLength += Length(curve[i].position - curve[i - 1].position);
    }
    const bool tiled = renderer.textureMode == RibbonTextureMode::Tile;
    const float uScale = tiled ? 1.0f / std::max(renderer.tileLength, 0.01f) : 1.0f / std::max(totalLength, 1e-6f);

    // Two vertices per point: one on each edge of the strip.
    const float softFade = IsOpaque(renderer.blendMode) ? 0.0f : renderer.softFadeDistance;
    const auto makeVertex = [&](const Point& point, const Float3& tangent, float u, float side) {
        return Vertex{
            .x = point.position.x, .y = point.position.y, .z = point.position.z,
            .halfWidth = 0.5f * point.size,
            .tx = tangent.x, .ty = tangent.y, .tz = tangent.z,
            .u = u,
            .side = side,
            .softFade = softFade,
            .intensity = renderer.intensity,
            .color = PackRGBA8(point.color),
        };
    };

    Vertex previousLeft;
    Vertex previousRight;
    Float3 tangent = { 1.0f, 0.0f, 0.0f };
    float distance = 0.0f;
    for (size_t i = 0; i < count; ++i)
    {
        if (i > 0)
        {
            distance += Length(curve[i].position - curve[i - 1].position);
        }
        // Direction of the line here: towards the next point from the previous one.
        const Float3 chord = curve[std::min(i + 1, count - 1)].position - curve[i > 0 ? i - 1 : 0].position;
        const float chordLength = Length(chord);
        if (chordLength > 1e-6f)
        {
            tangent = chord * (1.0f / chordLength); // otherwise keep the previous direction
        }

        const float u = distance * uScale;
        const Vertex left = makeVertex(curve[i], tangent, u, -1.0f);
        const Vertex right = makeVertex(curve[i], tangent, u, 1.0f);
        if (i > 0)
        {
            // Two triangles between this pair of vertices and the previous one.
            m_vertexData.insert(m_vertexData.end(), { previousLeft, previousRight, left, left, previousRight, right });
        }
        previousLeft = left;
        previousRight = right;
    }
}

void RibbonRenderer::Upload()
{
    if (m_vertexData.empty() || m_device == nullptr)
    {
        return;
    }
    const auto vertexCount = static_cast<uint32_t>(m_vertexData.size());
    if (!EnsureVertexCapacity(vertexCount))
    {
        m_batches.clear(); // nothing can be drawn this frame
        return;
    }
    m_device->UpdateBuffer(m_vertices, 0, m_vertexData.data(), vertexCount * sizeof(Vertex));
}

void RibbonRenderer::DrawBatch(rhi::ICommandList& commands, rhi::BufferHandle frameConstants, uint32_t batchIndex,
                               ParticlePass pass)
{
    if (batchIndex >= m_batches.size() || pass != ParticlePass::Scene)
    {
        return;
    }
    const Batch& batch = m_batches[batchIndex];
    commands.SetPipeline(m_pipelines[static_cast<size_t>(batch.blendMode)]);
    commands.SetUniformBuffer(kFrameConstantsSlot, frameConstants, 0, sizeof(FrameConstants));
    commands.SetTexture(kRibbonTextureSlot, batch.texture);
    commands.SetVertexBuffer(0, m_vertices);
    commands.Draw(batch.vertexCount, 1, batch.firstVertex);
}

bool RibbonRenderer::EnsureVertexCapacity(uint32_t count)
{
    if (count <= m_vertexCapacity && m_vertices)
    {
        return true;
    }

    const uint32_t capacity = std::max({ count, m_vertexCapacity * 2, kInitialVertexCapacity });
    const rhi::BufferHandle vertices = m_device->CreateBuffer({
        .usage = rhi::BufferUsage::Vertex,
        .memory = rhi::BufferMemory::Dynamic,
        .size = capacity * static_cast<uint32_t>(sizeof(Vertex)),
        .debugName = "RibbonVertices",
    });
    if (!vertices)
    {
        return false;
    }

    m_device->Destroy(m_vertices);
    m_vertices = vertices;
    m_vertexCapacity = capacity;
    return true;
}

} // namespace particles
