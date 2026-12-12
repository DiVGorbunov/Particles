#include "render/MeshDrawer.h"

#include "particles/core/Mesh.h"
#include "particles/rhi/CommandList.h"
#include "particles/rhi/Device.h"
#include "render/FrameConstants.h"
#include "render/Lighting.h"
#include "render/SceneTargets.h"

#include <algorithm>
#include <cstddef>

namespace particles {

namespace {

// GLSL ES 3.00 for the WebGL2 backend. With DX12 these become HLSL compiled for both backends.
constexpr const char* kVertexShaderSource =
    "#version 300 es\n" PARTICLES_GLSL_FRAME_CONSTANTS PARTICLES_GLSL_COLOR R"(
layout(location = 0) in vec3 aPosition;  // mesh space
layout(location = 1) in vec2 aTexCoord;
layout(location = 2) in vec4 aPlacement; // xyz: world position, w: uniform scale
layout(location = 3) in vec4 aRotation;  // unit quaternion (x, y, z, w): mesh -> world
layout(location = 4) in vec4 aColor;     // sRGB
layout(location = 5) in float aIntensity;
layout(location = 6) in vec3 aNormal;    // mesh space

out vec2 vTexCoord;
out vec4 vColor;
out vec3 vWorldPosition;
out vec3 vWorldNormal;

vec3 Rotate(vec4 q, vec3 v)
{
    vec3 t = 2.0 * cross(q.xyz, v);
    return v + q.w * t + cross(q.xyz, t);
}

void main()
{
    vec3 worldPosition = aPlacement.xyz + Rotate(aRotation, aPosition * aPlacement.w);
    gl_Position = uProjection * (uView * vec4(worldPosition, 1.0));
    vWorldPosition = worldPosition;
    vWorldNormal = Rotate(aRotation, aNormal); // the scale is uniform
    vTexCoord = aTexCoord;
    vColor = vec4(SrgbToLinear(aColor.rgb) * aIntensity, aColor.a);
}
)";

// See MakePixelShaderSource. Meshes are not faded near the scene (their pipelines do not bind
// the scene depth). Lit ones are lit as solid surfaces (SurfaceLight).
constexpr const char* kPixelShaderBody = R"(
uniform sampler2D uAlbedo;

in vec2 vTexCoord;
in vec4 vColor;
#ifdef LIT
in highp vec3 vWorldPosition;
in vec3 vWorldNormal;
#endif

out vec4 outColor;

void main()
{
    vec4 color = texture(uAlbedo, vTexCoord) * vColor;
#ifdef LIT
    // Faces seen from behind (open meshes) are lit from their visible side.
    vec3 normal = normalize(vWorldNormal) * (gl_FrontFacing ? 1.0 : -1.0);
    color.rgb = ApplyFog(color.rgb * SurfaceLight(vWorldPosition, normal), vWorldPosition);
#endif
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

constexpr uint32_t kAlbedoTextureSlot = 0;
constexpr uint32_t kInitialInstanceCapacity = 256;

// A unit cube centred on the origin, for meshless emitters: four vertices per face, so every
// face shows the whole texture.
std::shared_ptr<const Mesh> BuildCube()
{
    struct Face
    {
        Float3 normal;
        Float3 right; // texture u
        Float3 up;    // against texture v; Cross(right, up) == normal keeps the face counter-clockwise
    };
    constexpr Face faces[] = {
        { { 1, 0, 0 }, { 0, 0, -1 }, { 0, 1, 0 } },  { { -1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } },
        { { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, -1 } },  { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } },
        { { 0, 0, 1 }, { 1, 0, 0 }, { 0, 1, 0 } },   { { 0, 0, -1 }, { -1, 0, 0 }, { 0, 1, 0 } },
    };

    auto cube = std::make_shared<Mesh>();
    cube->name = "Cube";
    for (const Face& face : faces)
    {
        const auto first = static_cast<uint32_t>(cube->vertices.size());
        const Float3 center = face.normal * 0.5f;
        const Float3 right = face.right * 0.5f;
        const Float3 up = face.up * 0.5f;
        cube->vertices.push_back({ center - right - up, 0.0f, 1.0f, face.normal });
        cube->vertices.push_back({ center + right - up, 1.0f, 1.0f, face.normal });
        cube->vertices.push_back({ center + right + up, 1.0f, 0.0f, face.normal });
        cube->vertices.push_back({ center - right + up, 0.0f, 0.0f, face.normal });
        for (const uint32_t corner : { 0u, 1u, 2u, 0u, 2u, 3u })
        {
            cube->indices.push_back(first + corner);
        }
    }
    return cube;
}

} // namespace

MeshDrawer::~MeshDrawer()
{
    Shutdown();
}

bool MeshDrawer::Init(rhi::IDevice& device, GpuAssetCache& assets, std::string_view debugName)
{
    m_device = &device;
    m_assets = &assets;
    m_debugName = debugName;
    m_defaultMesh = BuildCube();

    constexpr uint8_t white[] = { 255, 255, 255, 255 };
    m_whiteTexture = device.CreateTexture({
        .width = 1,
        .height = 1,
        .format = rhi::Format::RGBA8Unorm,
        .initialData = white,
        .debugName = m_debugName + "White",
    });
    m_vertexShader = device.CreateShader({
        .stage = rhi::ShaderStage::Vertex,
        .source = kVertexShaderSource,
        .debugName = m_debugName + "VS",
    });
    bool shadersCreated = true;
    for (const bool lit : { false, true })
    {
        const std::string pixelShader = MakePixelShaderSource(kPixelShaderBody, PixelShaderVariant::Translucent, lit);
        m_pixelShaders[lit] = device.CreateShader({
            .stage = rhi::ShaderStage::Pixel,
            .source = pixelShader,
            .debugName = m_debugName + (lit ? "LitPS" : "PS"),
        });
        const std::string cutoutPixelShader = MakePixelShaderSource(kPixelShaderBody, PixelShaderVariant::Opaque, lit);
        m_cutoutPixelShaders[lit] = device.CreateShader({
            .stage = rhi::ShaderStage::Pixel,
            .source = cutoutPixelShader,
            .debugName = m_debugName + (lit ? "LitCutoutPS" : "CutoutPS"),
        });
        shadersCreated = shadersCreated && m_pixelShaders[lit] && m_cutoutPixelShaders[lit];
    }

    if (!m_whiteTexture || !m_vertexShader || !shadersCreated || !EnsureInstanceCapacity(kInitialInstanceCapacity))
    {
        Shutdown();
        return false;
    }

    constexpr rhi::VertexBufferLayout vertexBuffers[] = {
        { .slot = 0, .stride = sizeof(MeshVertex), .stepRate = rhi::VertexStepRate::PerVertex },
        { .slot = 1, .stride = sizeof(MeshInstance), .stepRate = rhi::VertexStepRate::PerInstance },
    };
    constexpr rhi::VertexAttribute vertexAttributes[] = {
        { .location = 0, .format = rhi::Format::RGB32Float, .bufferSlot = 0, .offset = offsetof(MeshVertex, position) },
        { .location = 1, .format = rhi::Format::RG32Float, .bufferSlot = 0, .offset = offsetof(MeshVertex, u) },
        { .location = 2, .format = rhi::Format::RGBA32Float, .bufferSlot = 1, .offset = offsetof(MeshInstance, position) },
        { .location = 3, .format = rhi::Format::RGBA32Float, .bufferSlot = 1, .offset = offsetof(MeshInstance, rotation) },
        { .location = 4, .format = rhi::Format::RGBA8Unorm, .bufferSlot = 1, .offset = offsetof(MeshInstance, color) },
        { .location = 5, .format = rhi::Format::R32Float, .bufferSlot = 1, .offset = offsetof(MeshInstance, intensity) },
        { .location = 6, .format = rhi::Format::RGB32Float, .bufferSlot = 0, .offset = offsetof(MeshVertex, normal) },
    };
    constexpr rhi::UniformBufferBinding uniformBuffers[] = {
        { .name = "FrameConstants", .slot = kFrameConstantsSlot },
    };
    // Repeat: model textures may tile.
    constexpr rhi::TextureBinding textures[] = {
        { .name = "uAlbedo", .slot = kAlbedoTextureSlot,
          .sampler = { .filter = rhi::Filter::Linear, .address = rhi::AddressMode::Repeat } },
    };

    rhi::PipelineDesc pipeline;
    pipeline.vertexShader = m_vertexShader;
    pipeline.vertexBuffers = vertexBuffers;
    pipeline.vertexAttributes = vertexAttributes;
    pipeline.topology = rhi::PrimitiveTopology::TriangleList;
    // Closed meshes: their back faces are hidden, also when blended.
    pipeline.rasterizer = { .cullMode = rhi::CullMode::Back, .frontFace = rhi::FrontFace::CounterClockwise };
    pipeline.colorFormat = GetSceneColorFormat(device.GetCaps());
    pipeline.depthFormat = kSceneDepthFormat;

    for (const BlendMode mode : kBlendModes)
    {
        if (mode == BlendMode::Distortion)
        {
            continue; // not supported
        }
        for (const bool lit : { false, true })
        {
            const PixelShaderVariant variant = IsOpaque(mode) ? PixelShaderVariant::Opaque : PixelShaderVariant::Translucent;
            // The pixel shader is never faded, so translucent meshes do not read the scene depth.
            const auto pipelineTextures = MakePipelineTextures(textures, PixelShaderVariant::Opaque, lit);
            const auto pipelineBuffers = MakePipelineUniformBuffers(uniformBuffers, variant, lit);
            const std::string name = m_debugName + (lit ? "Lit" : "") + std::string(GetBlendModeName(mode));
            pipeline.pixelShader = IsOpaque(mode) ? m_cutoutPixelShaders[lit] : m_pixelShaders[lit];
            pipeline.textures = pipelineTextures.Get();
            pipeline.uniformBuffers = pipelineBuffers.Get();
            pipeline.blend = ToBlendState(mode);
            pipeline.depthStencil = ToDepthState(mode);
            pipeline.debugName = name;
            rhi::PipelineHandle& handle = m_pipelines[static_cast<size_t>(mode)][lit];
            handle = device.CreatePipeline(pipeline);
            if (!handle)
            {
                Shutdown();
                return false;
            }
        }
    }

    // Shadow map: depth only, seen from the sun; both sides, so thin and open meshes cast too
    // (receivers offset their lookup along the normal against acne).
    pipeline.pixelShader = m_cutoutPixelShaders[0];
    pipeline.textures = textures;
    pipeline.uniformBuffers = uniformBuffers;
    pipeline.rasterizer = { .cullMode = rhi::CullMode::None };
    pipeline.colorFormat = rhi::Format::Unknown;
    pipeline.depthFormat = kShadowDepthFormat;
    pipeline.blend = rhi::BlendState::Opaque();
    pipeline.depthStencil = { .depthTestEnable = true, .depthWriteEnable = true, .depthCompare = rhi::CompareOp::Less };
    const std::string shadowName = m_debugName + "ShadowDepth";
    pipeline.debugName = shadowName;
    m_shadowPipeline = device.CreatePipeline(pipeline);
    if (!m_shadowPipeline)
    {
        Shutdown();
        return false;
    }
    return true;
}

void MeshDrawer::Shutdown()
{
    if (m_device == nullptr)
    {
        return;
    }

    for (auto& pipelines : m_pipelines)
    {
        for (rhi::PipelineHandle& pipeline : pipelines)
        {
            m_device->Destroy(pipeline);
            pipeline = {};
        }
    }
    m_device->Destroy(m_shadowPipeline);
    m_shadowPipeline = {};
    m_device->Destroy(m_vertexShader);
    for (const bool lit : { false, true })
    {
        m_device->Destroy(m_pixelShaders[lit]);
        m_device->Destroy(m_cutoutPixelShaders[lit]);
        m_pixelShaders[lit] = {};
        m_cutoutPixelShaders[lit] = {};
    }
    m_device->Destroy(m_whiteTexture);
    m_device->Destroy(m_instances);

    m_vertexShader = {};
    m_whiteTexture = {};
    m_instances = {};
    m_instanceCapacity = 0;
    m_instanceData.clear();
    m_batches.clear();
    m_defaultMesh.reset(); // the cache frees its buffers
    m_device = nullptr;
    m_assets = nullptr;
}

void MeshDrawer::BeginFrame()
{
    m_instanceData.clear();
    m_batches.clear();
}

uint32_t MeshDrawer::Add(const std::shared_ptr<const Mesh>& mesh, const std::shared_ptr<const Image>& texture,
                         BlendMode blendMode, bool lit, std::span<const MeshInstance> instances,
                         bool canExtendLastBatch)
{
    if (instances.empty() || m_device == nullptr || blendMode == BlendMode::Distortion)
    {
        return kNoBatch;
    }

    GpuMesh buffers = m_assets->GetMesh(mesh);
    const bool drawsGivenMesh = static_cast<bool>(buffers);
    if (!drawsGivenMesh)
    {
        buffers = m_assets->GetMesh(m_defaultMesh);
        if (!buffers)
        {
            return kNoBatch;
        }
    }
    // The texture given, else the albedo of the mesh drawn (the cube has none), else white.
    rhi::TextureHandle textureHandle = m_assets->GetTexture(texture);
    if (!textureHandle && drawsGivenMesh)
    {
        textureHandle = m_assets->GetTexture(mesh->albedo);
    }
    if (!textureHandle)
    {
        textureHandle = m_whiteTexture;
    }

    const auto firstInstance = static_cast<uint32_t>(m_instanceData.size());
    const auto count = static_cast<uint32_t>(instances.size());
    m_instanceData.insert(m_instanceData.end(), instances.begin(), instances.end());

    if (canExtendLastBatch && !m_batches.empty())
    {
        Batch& last = m_batches.back();
        if (last.blendMode == blendMode && last.lit == lit && last.mesh.vertices == buffers.vertices &&
            last.texture == textureHandle)
        {
            last.instanceCount += count;
            return static_cast<uint32_t>(m_batches.size() - 1);
        }
    }
    m_batches.push_back({ blendMode, lit, buffers, textureHandle, firstInstance, count });
    return static_cast<uint32_t>(m_batches.size() - 1);
}

void MeshDrawer::Upload()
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
    m_device->UpdateBuffer(m_instances, 0, m_instanceData.data(), instanceCount * sizeof(MeshInstance));
}

void MeshDrawer::DrawBatch(rhi::ICommandList& commands, rhi::BufferHandle frameConstants, uint32_t batchIndex,
                           bool shadowDepth)
{
    if (batchIndex >= m_batches.size())
    {
        return;
    }
    const Batch& batch = m_batches[batchIndex];
    if (shadowDepth && !IsOpaque(batch.blendMode))
    {
        return; // only solid meshes cast shadows
    }
    commands.SetPipeline(shadowDepth ? m_shadowPipeline : m_pipelines[static_cast<size_t>(batch.blendMode)][batch.lit]);
    commands.SetUniformBuffer(kFrameConstantsSlot, frameConstants, 0, sizeof(FrameConstants));
    commands.SetTexture(kAlbedoTextureSlot, batch.texture);
    commands.SetVertexBuffer(0, batch.mesh.vertices);
    commands.SetIndexBuffer(batch.mesh.indices, rhi::IndexFormat::UInt32);
    // No first-instance parameter in the RHI: offset the instance buffer instead.
    commands.SetVertexBuffer(1, m_instances, batch.firstInstance * static_cast<uint32_t>(sizeof(MeshInstance)));
    commands.DrawIndexed(batch.mesh.indexCount, batch.instanceCount);
}

void MeshDrawer::DrawAll(rhi::ICommandList& commands, rhi::BufferHandle frameConstants, bool shadowDepth)
{
    for (uint32_t batch = 0; batch < m_batches.size(); ++batch)
    {
        DrawBatch(commands, frameConstants, batch, shadowDepth);
    }
}

bool MeshDrawer::EnsureInstanceCapacity(uint32_t count)
{
    if (count <= m_instanceCapacity && m_instances)
    {
        return true;
    }

    const uint32_t capacity = std::max({ count, m_instanceCapacity * 2, kInitialInstanceCapacity });
    const rhi::BufferHandle instances = m_device->CreateBuffer({
        .usage = rhi::BufferUsage::Vertex,
        .memory = rhi::BufferMemory::Dynamic,
        .size = capacity * static_cast<uint32_t>(sizeof(MeshInstance)),
        .debugName = m_debugName + "Instances",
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

} // namespace particles
