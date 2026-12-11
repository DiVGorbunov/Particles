#include "render/Renderer.h"

#include "particles/rhi/CommandList.h"
#include "particles/rhi/Device.h"
#include "particles/scene/CameraComponent.h"
#include "particles/scene/MeshComponent.h"
#include "particles/scene/ParticleSystemComponent.h"
#include "particles/scene/Scene.h"
#include "render/FrameConstants.h"
#include "render/SceneTargets.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace particles {

namespace {

// Where the scene is viewed from when it has no camera.
constexpr Transform kFallbackCameraPlacement = { .position = { 0.0f, 1.0f, 5.0f } };

// sRGB-encoded (as colors are picked) to linear.
float SrgbToLinear(float value)
{
    return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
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
    m_assets.Init(m_device);
    return m_frameConstants && m_gridRenderer.Init(m_device) &&
           m_sceneMeshes.Init(m_device, m_assets, "SceneMeshes") && m_particleRenderer.Init(m_device, m_assets) &&
           m_postProcess.Init(m_device);
}

void Renderer::Shutdown()
{
    // The cache goes last: the others draw with its textures and meshes.
    m_postProcess.Shutdown();
    m_particleRenderer.Shutdown();
    m_sceneMeshes.Shutdown();
    m_gridRenderer.Shutdown();
    m_assets.Shutdown();
    m_device.Destroy(m_frameConstants);
    m_frameConstants = {};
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
        m_sceneMeshes.Add(meshComponent->GetMesh(), meshComponent->GetTexture(), BlendMode::Opaque, { &instance, 1 },
                          true);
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

    m_particleRenderer.BeginFrame(constants.view);
    for (const SystemToDraw& system : systems)
    {
        for (const EmitterInstance& emitter : system.component->GetInstance().GetEmitters())
        {
            m_particleRenderer.Submit(emitter, system.systemToWorld);
        }
    }
    // GPU particles move in passes of their own, before the main pass draws them.
    m_particleRenderer.Simulate(*commands);

    const CameraComponent* camera = scene.FindCamera();
    const PostProcessSettings postProcess = camera != nullptr ? camera->postProcess : PostProcessSettings{};
    const rhi::TextureHandle sceneColor[] = { m_postProcess.GetSceneColor() };
    const rhi::TextureHandle sceneDepth = m_postProcess.GetSceneDepth();

    // 1. Everything that writes depth first, so translucent particles blend over all of it.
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
    m_particleRenderer.Upload();
    m_particleRenderer.DrawOpaque(*commands, m_frameConstants);
    commands->EndRenderPass();

    // 2. The opaque scene's depth, for soft particles: a pass cannot read its own depth target.
    commands->CopyTexture(sceneDepth, m_postProcess.GetDepthCopy());
    commands->SetTexture(kSceneDepthSlot, m_postProcess.GetDepthCopy());

    // 3. Translucent: the grid (after the copy, so particles do not fade at its lines), then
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

    // 4. Distortion: screen offsets, tested against the scene depth.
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

    // 5. Into the swapchain.
    m_postProcess.Execute(*commands, postProcess, distorted);

    m_device.EndFrame();

    return {
        .particleCount = m_particleRenderer.GetParticleCount(),
        .drawCalls = m_gridRenderer.GetDrawCallCount() + m_sceneMeshes.GetBatchCount() +
                     m_particleRenderer.GetDrawCallCount() + m_postProcess.GetPassCount(),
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

} // namespace particles
