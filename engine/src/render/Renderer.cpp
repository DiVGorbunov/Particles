#include "render/Renderer.h"

#include "particles/rhi/CommandList.h"
#include "particles/rhi/Device.h"
#include "particles/scene/CameraComponent.h"
#include "particles/scene/MeshComponent.h"
#include "particles/scene/ParticleSystemComponent.h"
#include "particles/scene/Scene.h"
#include "render/FrameConstants.h"
#include "render/Lighting.h"
#include "render/SceneTargets.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace particles {

namespace {

// Where the scene is viewed from when it has no camera.
constexpr Transform kFallbackCameraPlacement = { .position = { 0.0f, 1.0f, 5.0f } };

// Shadows reach this far behind the shadowed region, towards the sun: casters outside the view
// (a tall column of smoke, a tree) still cast into it.
constexpr float kShadowCasterMargin = 40.0f;

// sRGB-encoded (as colors are picked) to linear.
float SrgbToLinear(float value)
{
    return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
}

void SetLinearColor(float (&out)[4], const Color& color, float scale)
{
    out[0] = SrgbToLinear(color.r) * scale;
    out[1] = SrgbToLinear(color.g) * scale;
    out[2] = SrgbToLinear(color.b) * scale;
    out[3] = 0.0f;
}

// Sets the depth scale of the particle density moments, for the pass that writes them and the
// shaders that read them: -1..1 over the particles' depths `range` (see render/Lighting.h). Only
// precision depends on the range: particles outside it still cast right shadows.
void SetParticleShadowDepth(const DepthRange& range, FrameConstants& shadowConstants, LightingConstants& lighting)
{
    const float middle = (range.nearest + range.farthest) * 0.5f;
    const float oneUnit = lighting.shadowParams[1];
    const float scale = 1.0f / std::max((range.farthest - range.nearest) * 0.5f, oneUnit);
    for (float* depth : { shadowConstants.depthParams, lighting.particleDepth })
    {
        depth[0] = scale;
        depth[1] = -middle * scale;
    }
}

} // namespace

Renderer::Renderer(rhi::IDevice& device)
    : m_device(device)
{
}

Renderer::~Renderer()
{
    Shutdown();
}

bool Renderer::Init()
{
    m_frameConstants = m_device.CreateBuffer({
        .usage = rhi::BufferUsage::Uniform,
        .memory = rhi::BufferMemory::Dynamic,
        .size = sizeof(FrameConstants),
        .debugName = "FrameConstants",
    });
    m_shadowConstants = m_device.CreateBuffer({
        .usage = rhi::BufferUsage::Uniform,
        .memory = rhi::BufferMemory::Dynamic,
        .size = sizeof(FrameConstants),
        .debugName = "ShadowFrameConstants",
    });
    m_lightingConstants = m_device.CreateBuffer({
        .usage = rhi::BufferUsage::Uniform,
        .memory = rhi::BufferMemory::Dynamic,
        .size = sizeof(LightingConstants),
        .debugName = "LightingConstants",
    });
    m_shadowDepth = m_device.CreateTexture({
        .width = kShadowMapSize,
        .height = kShadowMapSize,
        .format = kShadowDepthFormat,
        .renderTarget = true,
        .debugName = "ShadowDepth",
    });
    if (m_device.GetCaps().floatRenderTargets)
    {
        m_shadowDensity = m_device.CreateTexture({
            .width = kShadowDensitySize,
            .height = kShadowDensitySize,
            .format = kShadowDensityFormat,
            .renderTarget = true,
            .debugName = "ShadowDensity",
        });
    }
    constexpr uint8_t black[4] = {};
    m_blackTexture = m_device.CreateTexture({
        .width = 1,
        .height = 1,
        .format = rhi::Format::RGBA8Unorm,
        .initialData = black,
        .debugName = "Black",
    });
    m_assets.Init(m_device);
    return m_frameConstants && m_shadowConstants && m_lightingConstants && m_shadowDepth && m_blackTexture &&
           m_gridRenderer.Init(m_device) &&
           m_sceneMeshes.Init(m_device, m_assets, "SceneMeshes") && m_particleRenderer.Init(m_device, m_assets) &&
           m_postProcess.Init(m_device) && m_gizmoRenderer.Init(m_device);
}

void Renderer::Shutdown()
{
    // The cache goes last: the others draw with its textures and meshes.
    m_gizmoRenderer.Shutdown();
    m_postProcess.Shutdown();
    m_particleRenderer.Shutdown();
    m_sceneMeshes.Shutdown();
    m_gridRenderer.Shutdown();
    m_assets.Shutdown();
    for (rhi::BufferHandle* buffer : { &m_frameConstants, &m_shadowConstants, &m_lightingConstants })
    {
        m_device.Destroy(*buffer);
        *buffer = {};
    }
    for (rhi::TextureHandle* texture : { &m_shadowDepth, &m_shadowDensity, &m_blackTexture })
    {
        m_device.Destroy(*texture);
        *texture = {};
    }
}

RenderStats Renderer::RenderFrame(const Scene& scene, const Color& clearColor)
{
    rhi::ICommandList* commands = m_device.BeginFrame();
    if (commands == nullptr)
    {
        return {};
    }

    if (!m_postProcess.Prepare(m_device.GetSwapchainExtent()))
    {
        m_device.EndFrame();
        return {};
    }
    const FrameConstants constants = ComputeFrameConstants(scene);
    m_device.UpdateBuffer(m_frameConstants, 0, &constants, sizeof(constants));
    m_assets.ReleaseUnused();

    // Static meshes, in creation order, so copies of one mesh next to each other share a draw.
    m_sceneMeshes.BeginFrame();
    for (const auto& object : scene.GetObjects())
    {
        const auto* meshComponent = object->GetComponent<MeshComponent>();
        if (meshComponent == nullptr || !meshComponent->GetMesh())
        {
            continue;
        }
        const Transform placement = object->GetWorldTransform();
        const MeshInstance instance = { placement.position, placement.scale, placement.rotation };
        m_sceneMeshes.Add(meshComponent->GetMesh(), meshComponent->GetTexture(), BlendMode::Opaque, true,
                          { &instance, 1 }, true);
    }

    // Collect every emitter of every particle system. Systems go from the farthest to the
    // nearest (by the view depth of their object), so alpha-blended systems in front cover
    // the ones behind; within a system, emitters keep their order.
    struct SystemToDraw
    {
        float viewDepth = 0.0f;
        const ParticleSystemComponent* component = nullptr;
        Matrix4x4 systemToWorld;
    };
    std::vector<SystemToDraw> systems;
    for (const auto& object : scene.GetObjects())
    {
        if (const auto* particleSystem = object->GetComponent<ParticleSystemComponent>())
        {
            const Matrix4x4 systemToWorld = object->GetWorldMatrix();
            const float viewDepth = constants.view.TransformPoint(systemToWorld.GetColumn(3)).z;
            systems.push_back({ viewDepth, particleSystem, systemToWorld });
        }
    }
    // The camera looks along -Z in view space: the farthest system has the lowest view z.
    std::ranges::stable_sort(systems, {}, &SystemToDraw::viewDepth);

    const CameraComponent* camera = scene.FindCamera();
    const PostProcessSettings postProcess = camera != nullptr ? camera->postProcess : PostProcessSettings{};
    const LightingSettings& lighting = scene.lighting;
    const bool orderIndependent = postProcess.orderIndependentTransparency && m_postProcess.GetOitAccumulation();

    m_particleRenderer.BeginFrame(constants.view, orderIndependent, lighting.particleLights);
    for (const SystemToDraw& system : systems)
    {
        for (const EmitterInstance& emitter : system.component->GetInstance().GetEmitters())
        {
            m_particleRenderer.Submit(emitter, system.systemToWorld);
        }
    }
    // 1. GPU particles move in passes of their own, before anything draws them.
    m_particleRenderer.Simulate(*commands);
    m_sceneMeshes.Upload();
    m_particleRenderer.Upload();

    // Lighting: the sun's view, the CPU particle lights, the GPU ones in their texture.
    FrameConstants shadowConstants;
    LightingConstants lightingConstants;
    ComputeLighting(scene, constants, clearColor, shadowConstants, lightingConstants);
    const bool sunShadows = lighting.shadows && lighting.sunIntensity > 0.0f;
    const bool particleShadows = lighting.particleShadowDensity > 0.0f && m_shadowDensity &&
                                 m_particleRenderer.HasShadowDensity();
    lightingConstants.sunDirection[3] = sunShadows ? 1.0f : 0.0f;
    lightingConstants.shadowParams[2] = particleShadows ? lighting.particleShadowDensity : 0.0f;
    if (particleShadows)
    {
        SetParticleShadowDepth(
            m_particleRenderer.FindShadowDensityDepths(lightingConstants.shadowMatrix).value_or(DepthRange{ 0.0f, 1.0f }),
            shadowConstants, lightingConstants);
    }
    const std::span<const ParticleLight> lights = m_particleRenderer.GetLights();
    for (size_t i = 0; i < lights.size(); ++i)
    {
        const ParticleLight& light = lights[i];
        float(&slot)[2][4] = lightingConstants.lights[i];
        slot[0][0] = light.position.x;
        slot[0][1] = light.position.y;
        slot[0][2] = light.position.z;
        slot[0][3] = light.radius;
        slot[1][0] = light.color.x;
        slot[1][1] = light.color.y;
        slot[1][2] = light.color.z;
    }
    const rhi::TextureHandle gpuLights = m_particleRenderer.GetGpuLightTexture();
    lightingConstants.lightCounts[0] = static_cast<float>(lights.size());
    lightingConstants.lightCounts[1] =
        lighting.particleLights && gpuLights ? static_cast<float>(m_particleRenderer.GetGpuLightCount()) : 0.0f;
    m_device.UpdateBuffer(m_lightingConstants, 0, &lightingConstants, sizeof(lightingConstants));
    if (sunShadows || particleShadows)
    {
        m_device.UpdateBuffer(m_shadowConstants, 0, &shadowConstants, sizeof(shadowConstants));
    }

    // 2. Shadows: what the sun sees.
    uint32_t extraPasses = 0; // shadow and OIT passes
    if (sunShadows)
    {
        commands->BeginRenderPass({
            .colorTargets = {}, // depth only
            .depthTarget = m_shadowDepth,
            .depthLoadOp = rhi::LoadOp::Clear,
            .clearDepth = 1.0f,
            .debugName = "ShadowDepth",
        });
        m_sceneMeshes.DrawAll(*commands, m_shadowConstants, true);
        m_particleRenderer.DrawShadowDepth(*commands, m_shadowConstants);
        commands->EndRenderPass();
        ++extraPasses;
    }
    if (particleShadows)
    {
        const rhi::TextureHandle density[] = { m_shadowDensity };
        commands->BeginRenderPass({
            .colorTargets = density,
            .colorLoadOp = rhi::LoadOp::Clear,
            .clearColor = { 0.0f, 0.0f, 0.0f, 0.0f },
            .debugName = "ShadowDensity",
        });
        m_particleRenderer.DrawShadowDensity(*commands, m_shadowConstants);
        commands->EndRenderPass();
        ++extraPasses;
    }
    // For every lit draw of the frame.
    commands->SetUniformBuffer(kLightingSlot, m_lightingConstants, 0, sizeof(LightingConstants));
    commands->SetTexture(kShadowDepthSlot, m_shadowDepth);
    commands->SetTexture(kShadowDensitySlot, particleShadows ? m_shadowDensity : m_blackTexture);
    commands->SetTexture(kGpuLightsSlot, gpuLights ? gpuLights : m_blackTexture);

    const rhi::TextureHandle sceneColor[] = { m_postProcess.GetSceneColor() };
    const rhi::TextureHandle sceneDepth = m_postProcess.GetSceneDepth();

    // 3. Everything that writes depth first, so translucent particles blend over all of it.
    commands->BeginRenderPass({
        .colorTargets = sceneColor,
        .colorLoadOp = rhi::LoadOp::Clear,
        .clearColor = { SrgbToLinear(clearColor.r), SrgbToLinear(clearColor.g), SrgbToLinear(clearColor.b), 1.0f },
        .depthTarget = sceneDepth,
        .depthLoadOp = rhi::LoadOp::Clear,
        .clearDepth = 1.0f,
        .debugName = "Opaque",
    });
    m_sceneMeshes.DrawAll(*commands, m_frameConstants);
    m_particleRenderer.DrawOpaque(*commands, m_frameConstants);
    commands->EndRenderPass();

    // 4. The opaque scene's depth, for soft particles: a pass cannot read its own depth target.
    commands->CopyTexture(sceneDepth, m_postProcess.GetDepthCopy());
    commands->SetTexture(kSceneDepthSlot, m_postProcess.GetDepthCopy());

    // 5. Translucent: the grid (after the copy, so particles do not fade at its lines), then
    //    the particles.
    commands->BeginRenderPass({
        .colorTargets = sceneColor,
        .colorLoadOp = rhi::LoadOp::Load,
        .depthTarget = sceneDepth,
        .depthLoadOp = rhi::LoadOp::Load,
        .debugName = "Translucent",
    });
    m_gridRenderer.Draw(*commands, m_frameConstants);
    m_particleRenderer.DrawTranslucent(*commands, m_frameConstants);
    commands->EndRenderPass();

    // 6. Order-independent transparency: accumulated in any order, then blended over the scene.
    if (orderIndependent && m_particleRenderer.HasOit())
    {
        const rhi::TextureHandle oitTargets[] = { m_postProcess.GetOitAccumulation(), m_postProcess.GetOitWeights() };
        commands->BeginRenderPass({
            .colorTargets = oitTargets,
            .colorLoadOp = rhi::LoadOp::Clear,
            .clearColor = { 0.0f, 0.0f, 0.0f, 1.0f }, // revealage 1: nothing covers the scene yet
            .depthTarget = sceneDepth,
            .depthLoadOp = rhi::LoadOp::Load,
            .debugName = "Oit",
        });
        m_particleRenderer.DrawOit(*commands, m_frameConstants);
        commands->EndRenderPass();
        m_postProcess.ResolveOit(*commands);
        extraPasses += 2;
    }

    // 7. Distortion: screen offsets, tested against the scene depth.
    const bool distorted =
        postProcess.distortion && m_particleRenderer.HasDistortion() && m_postProcess.GetDistortion();
    if (distorted)
    {
        const rhi::TextureHandle distortion[] = { m_postProcess.GetDistortion() };
        commands->BeginRenderPass({
            .colorTargets = distortion,
            .colorLoadOp = rhi::LoadOp::Clear,
            .clearColor = { 0.0f, 0.0f, 0.0f, 0.0f },
            .depthTarget = sceneDepth,
            .depthLoadOp = rhi::LoadOp::Load,
            .debugName = "Distortion",
        });
        m_particleRenderer.DrawDistortion(*commands, m_frameConstants);
        commands->EndRenderPass();
    }

    // 8. Into the swapchain.
    m_postProcess.Execute(*commands, postProcess, distorted);

    // 9. The editor's gizmo over it all.
    if (const CameraComponent* camera = scene.FindCamera())
    {
        m_gizmoRenderer.Draw(*commands, m_frameConstants, scene.gizmo, GizmoView::FromCamera(*camera));
    }

    m_device.EndFrame();

    return {
        .particleCount = m_particleRenderer.GetParticleCount(),
        .drawCalls = m_gridRenderer.GetDrawCallCount() + m_sceneMeshes.GetBatchCount() +
                     m_particleRenderer.GetDrawCallCount() + m_postProcess.GetPassCount() + m_gizmoRenderer.GetDrawCallCount() + extraPasses,
    };
}

FrameConstants Renderer::ComputeFrameConstants(const Scene& scene) const
{
    const Extent2D extent = m_device.GetSwapchainExtent();
    const float aspectRatio = extent.height > 0 ? static_cast<float>(extent.width) / extent.height : 1.0f;
    const ClipDepthRange depthRange =
        m_device.GetCaps().clipSpaceDepthZeroToOne ? ClipDepthRange::ZeroToOne : ClipDepthRange::NegativeOneToOne;

    FrameConstants constants;
    if (const CameraComponent* camera = scene.FindCamera())
    {
        constants.view = camera->GetViewMatrix();
        constants.projection = camera->GetProjectionMatrix(aspectRatio, depthRange);
    }
    else
    {
        constants.view = CameraComponent::MakeViewMatrix(kFallbackCameraPlacement);
        constants.projection = CameraProjection{}.GetMatrix(aspectRatio, depthRange);
    }

    const float width = static_cast<float>(std::max(extent.width, 1u));
    const float height = static_cast<float>(std::max(extent.height, 1u));
    constants.viewport[0] = width;
    constants.viewport[1] = height;
    constants.viewport[2] = 1.0f / width;
    constants.viewport[3] = 1.0f / height;

    // A perspective projection maps view z (the camera looks along -z) to clip z = A z + B and
    // clip w = -z. The distance d from the camera plane, from the depth buffer value:
    //   depth 0..1 from NDC -1..1: d = B / (2 depth - 1 + A); from NDC 0..1: d = B / (depth + A).
    const float a = constants.projection.columns[2][2];
    const float b = constants.projection.columns[3][2];
    const bool zeroToOne = depthRange == ClipDepthRange::ZeroToOne;
    constants.depthParams[0] = b;
    constants.depthParams[1] = zeroToOne ? 1.0f : 2.0f;
    constants.depthParams[2] = zeroToOne ? a : a - 1.0f;
    constants.depthParams[3] = 0.0f;
    return constants;
}

void Renderer::ComputeLighting(const Scene& scene, const FrameConstants& camera, const Color& background,
                               FrameConstants& shadowConstants, LightingConstants& lighting) const
{
    const LightingSettings& settings = scene.lighting;
    const ClipDepthRange depthRange =
        m_device.GetCaps().clipSpaceDepthZeroToOne ? ClipDepthRange::ZeroToOne : ClipDepthRange::NegativeOneToOne;

    const Float3 toSun = settings.GetSunDirection();
    lighting = {};
    lighting.sunDirection[0] = toSun.x;
    lighting.sunDirection[1] = toSun.y;
    lighting.sunDirection[2] = toSun.z;
    // A sun below the horizon fades out instead of lighting things from below.
    const float aboveHorizon = std::clamp(toSun.y * 10.0f + 1.0f, 0.0f, 1.0f);
    SetLinearColor(lighting.sunColor, settings.sunColor, std::max(settings.sunIntensity, 0.0f) * aboveHorizon);
    SetLinearColor(lighting.skyColor, settings.skyColor, std::max(settings.ambientIntensity, 0.0f));
    SetLinearColor(lighting.groundColor, settings.groundColor, std::max(settings.ambientIntensity, 0.0f));

    // The shadowed region: the sphere around the camera's view out to the shadow distance. Its
    // size does not change as the camera turns, and its center is snapped to whole texels of the
    // particle density map (and so of the finer depth map), so shadow edges do not crawl when the
    // camera moves.
    const CameraComponent* cameraComponent = scene.FindCamera();
    const CameraProjection projection = cameraComponent != nullptr ? cameraComponent->projection : CameraProjection{};
    const float nearDistance = std::max(projection.nearPlane, 0.01f);
    const float farDistance = std::clamp(settings.shadowDistance, nearDistance * 2.0f, projection.farPlane);
    const float tanX = 1.0f / camera.projection.columns[0][0];
    const float tanY = 1.0f / camera.projection.columns[1][1];

    // The camera's placement from its view matrix (a rotation and a translation).
    const Matrix4x4& view = camera.view;
    const Float3 cameraX = { view.columns[0][0], view.columns[1][0], view.columns[2][0] };
    const Float3 cameraY = { view.columns[0][1], view.columns[1][1], view.columns[2][1] };
    const Float3 cameraZ = { view.columns[0][2], view.columns[1][2], view.columns[2][2] };
    const Float3 translation = view.GetColumn(3);
    const Float3 cameraPosition = -(cameraX * translation.x + cameraY * translation.y + cameraZ * translation.z);
    lighting.cameraPosition[0] = cameraPosition.x;
    lighting.cameraPosition[1] = cameraPosition.y;
    lighting.cameraPosition[2] = cameraPosition.z;
    SetLinearColor(lighting.fog, background, 1.0f);
    lighting.fog[3] = std::max(settings.fogDensity, 0.0f);
    const auto viewToWorld = [&](float x, float y, float z) {
        return cameraPosition + cameraX * x + cameraY * y + cameraZ * z;
    };
    const Float3 center = viewToWorld(0.0f, 0.0f, -(nearDistance + farDistance) * 0.5f);
    float radius = 0.0f;
    for (const float distance : { nearDistance, farDistance })
    {
        for (const float sx : { -1.0f, 1.0f })
        {
            for (const float sy : { -1.0f, 1.0f })
            {
                const Float3 corner = viewToWorld(sx * tanX * distance, sy * tanY * distance, -distance);
                radius = std::max(radius, Length(corner - center));
            }
        }
    }
    radius = std::ceil(radius); // steps of a unit, so zooming does not change it continuously

    // The sun's view: looking along -toSun.
    const Float3 up = std::abs(toSun.y) > 0.99f ? Float3{ 0.0f, 0.0f, 1.0f } : Float3{ 0.0f, 1.0f, 0.0f };
    const Float3 side = Cross(up, toSun);
    const Float3 sunX = side * (1.0f / Length(side));
    const Float3 sunY = Cross(toSun, sunX);
    Matrix4x4 sunView;
    for (int c = 0; c < 3; ++c)
    {
        const float axes[3][3] = { { sunX.x, sunX.y, sunX.z }, { sunY.x, sunY.y, sunY.z },
                                   { toSun.x, toSun.y, toSun.z } };
        for (int r = 0; r < 3; ++r)
        {
            sunView.columns[c][r] = axes[r][c];
        }
    }
    const float texel = 2.0f * radius / static_cast<float>(kShadowMapSize);
    const float step = 2.0f * radius / static_cast<float>(kShadowDensitySize);
    const float centerX = std::floor(Dot(sunX, center) / step) * step;
    const float centerY = std::floor(Dot(sunY, center) / step) * step;
    const float centerZ = Dot(toSun, center);
    // Distances along the sun's view direction (-toSun), as for a camera.
    const float nearPlane = -(centerZ + radius + kShadowCasterMargin);
    const float farPlane = -(centerZ - radius);
    const float depthRangeWorld = farPlane - nearPlane;

    Matrix4x4 sunProjection;
    sunProjection.columns[0][0] = 1.0f / radius;
    sunProjection.columns[3][0] = -centerX / radius;
    sunProjection.columns[1][1] = 1.0f / radius;
    sunProjection.columns[3][1] = -centerY / radius;
    const bool zeroToOne = depthRange == ClipDepthRange::ZeroToOne;
    sunProjection.columns[2][2] = (zeroToOne ? -1.0f : -2.0f) / depthRangeWorld;
    sunProjection.columns[3][2] = zeroToOne ? -nearPlane / depthRangeWorld : -(farPlane + nearPlane) / depthRangeWorld;

    shadowConstants = {};
    shadowConstants.view = sunView;
    shadowConstants.projection = sunProjection;
    shadowConstants.viewport[0] = static_cast<float>(kShadowMapSize);
    shadowConstants.viewport[1] = static_cast<float>(kShadowMapSize);
    shadowConstants.viewport[2] = 1.0f / static_cast<float>(kShadowMapSize);
    shadowConstants.viewport[3] = 1.0f / static_cast<float>(kShadowMapSize);

    // Clip space to texture coordinates and window depth. Shadow map row 0 is clip y = -1 on
    // WebGL (as the post-processing UVs assume).
    Matrix4x4 toTexture;
    toTexture.columns[0][0] = 0.5f;
    toTexture.columns[1][1] = 0.5f;
    toTexture.columns[3][0] = 0.5f;
    toTexture.columns[3][1] = 0.5f;
    if (!zeroToOne)
    {
        toTexture.columns[2][2] = 0.5f;
        toTexture.columns[3][2] = 0.5f;
    }
    lighting.shadowMatrix = toTexture * sunProjection * sunView;
    lighting.shadowParams[0] = texel;
    lighting.shadowParams[1] = 1.0f / depthRangeWorld;
    lighting.shadowParams[3] = texel / depthRangeWorld; // a texel's worth of depth bias
}

} // namespace particles
