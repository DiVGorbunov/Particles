#include "render/ParticleRenderer.h"

#include "particles/core/Log.h"
#include "particles/simulation/Modules.h"
#include "particles/simulation/ParticleSystemInstance.h"
#include "render/GpuParticleRenderer.h"
#include "render/Lighting.h"
#include "render/MeshParticleRenderer.h"
#include "render/RibbonRenderer.h"
#include "render/SpriteRenderer.h"

#include <algorithm>
#include <cmath>

namespace particles {

namespace {

// As SrgbToLinear in the shaders.
float ToLinear(float value)
{
    return std::pow(std::max(value, 0.0f), 2.2f);
}

} // namespace

ParticleRenderer::ParticleRenderer()
{
    // One type renderer per RendererDesc type of Renderers.h.
    m_typeRenderers.push_back(std::make_unique<SpriteRenderer>());
    m_typeRenderers.push_back(std::make_unique<RibbonRenderer>());
    m_typeRenderers.push_back(std::make_unique<MeshParticleRenderer>());
    // Not a renderer type: draws every emitter simulated on the GPU.
    auto gpuRenderer = std::make_unique<GpuParticleRenderer>();
    m_gpuRenderer = gpuRenderer.get();
    m_typeRenderers.push_back(std::move(gpuRenderer));
}

ParticleRenderer::~ParticleRenderer()
{
    Shutdown();
}

bool ParticleRenderer::Init(rhi::IDevice& device, GpuAssetCache& assets)
{
    m_device = &device;
    for (const auto& typeRenderer : m_typeRenderers)
    {
        if (!typeRenderer->Init(device, assets))
        {
            if (typeRenderer.get() == m_gpuRenderer)
            {
                // CPU emitters can still be drawn.
                LogError("Could not create the GPU particle renderer; GPU emitters are not drawn");
                continue;
            }
            LogError("Could not create the '{}' particle renderer", typeRenderer->GetTypeId());
            Shutdown();
            return false;
        }
    }
    return true;
}

void ParticleRenderer::Shutdown()
{
    for (const auto& typeRenderer : m_typeRenderers)
    {
        typeRenderer->Shutdown();
    }
    m_opaqueDraws.clear();
    m_translucentDraws.clear();
    m_distortionDraws.clear();
    m_oitDraws.clear();
    m_shadowDepthDraws.clear();
    m_shadowDensityDraws.clear();
    m_shadowDensityEmitters.clear();
    m_lights.clear();
    m_device = nullptr;
}

void ParticleRenderer::BeginFrame(const Matrix4x4& view, bool orderIndependent, bool collectLights)
{
    m_orderIndependent = orderIndependent;
    m_collectLights = collectLights;
    m_opaqueDraws.clear();
    m_translucentDraws.clear();
    m_distortionDraws.clear();
    m_oitDraws.clear();
    m_shadowDepthDraws.clear();
    m_shadowDensityDraws.clear();
    m_shadowDensityEmitters.clear();
    m_lights.clear();
    for (const auto& typeRenderer : m_typeRenderers)
    {
        typeRenderer->BeginFrame(view);
    }
}

void ParticleRenderer::Submit(const EmitterInstance& emitter, const Matrix4x4& systemToWorld)
{
    if (m_device == nullptr)
    {
        return;
    }
    // A GPU emitter is submitted even with no particles: its renderer keeps its storage while
    // it is submitted.
    if (!emitter.IsGpu() && emitter.GetParticleCount() == 0)
    {
        return;
    }

    const std::string_view typeId = emitter.GetAsset().renderer->GetTypeId();
    ParticleTypeRenderer* typeRenderer = emitter.IsGpu() ? m_gpuRenderer : FindTypeRenderer(typeId);
    if (typeRenderer == nullptr)
    {
        if (std::ranges::find(m_reportedTypes, typeId) == m_reportedTypes.end())
        {
            LogError("No renderer draws particles of type '{}'; their emitters are not drawn", typeId);
            m_reportedTypes.emplace_back(typeId);
        }
        return;
    }

    // The emitter may join the previous draw of its phase only if that draw is the last one so
    // far. Type renderers merge only batches of one blend mode, so a draw of the other phase
    // made by the same type renderer in between is never extended.
    const RendererDesc& desc = *emitter.GetAsset().renderer;
    const BlendMode blendMode = desc.blendMode;
    const bool alphaBlended = blendMode == BlendMode::AlphaBlend;
    const bool orderIndependent =
        m_orderIndependent && alphaBlended && typeRenderer->SupportsPass(ParticlePass::Oit);
    std::vector<DrawItem>& draws = IsOpaque(blendMode)                  ? m_opaqueDraws
                                   : blendMode == BlendMode::Distortion ? m_distortionDraws
                                   : orderIndependent                   ? m_oitDraws
                                                                        : m_translucentDraws;
    const bool canExtendLastBatch = !draws.empty() && draws.back().renderer == typeRenderer;
    const uint32_t batch = typeRenderer->Submit(emitter, systemToWorld, canExtendLastBatch);
    if (batch != ParticleTypeRenderer::kNoBatch)
    {
        AddDraw(draws, typeRenderer, batch);
        // Batches merge only emitters of the same blend mode and lighting, so a batch casts
        // shadows for all its emitters or for none.
        if (IsOpaque(blendMode) && typeRenderer->SupportsPass(ParticlePass::ShadowDepth))
        {
            AddDraw(m_shadowDepthDraws, typeRenderer, batch);
        }
        if (desc.lit && alphaBlended && typeRenderer->SupportsPass(ParticlePass::ShadowDensity))
        {
            AddDraw(m_shadowDensityDraws, typeRenderer, batch);
            m_shadowDensityEmitters.push_back({ &emitter, systemToWorld });
        }
    }

    if (m_collectLights && !emitter.IsGpu())
    {
        for (const auto& module : emitter.GetAsset().updateModules)
        {
            const auto* light = dynamic_cast<const LightModule*>(module.get());
            if (light != nullptr && light->IsEnabled())
            {
                CollectLights(emitter, *light, systemToWorld);
            }
        }
    }
}

void ParticleRenderer::AddDraw(std::vector<DrawItem>& draws, ParticleTypeRenderer* renderer, uint32_t batch)
{
    if (draws.empty() || draws.back().renderer != renderer || draws.back().batch != batch)
    {
        draws.push_back({ renderer, batch });
    }
}

void ParticleRenderer::CollectLights(const EmitterInstance& emitter, const LightModule& light,
                                     const Matrix4x4& systemToWorld)
{
    const ParticleData& particles = emitter.GetParticles();
    const uint32_t count = std::min(light.maxLights, particles.count);
    if (count == 0)
    {
        return;
    }
    const ParticleSpace space = GetParticleSpace(emitter.GetAsset(), systemToWorld);
    const Float3 tint = Float3{ ToLinear(light.color.r), ToLinear(light.color.g), ToLinear(light.color.b) } *
                        light.intensity;
    // Spread over the particles, which are in spawn order: old and young ones both light.
    const float step = static_cast<float>(particles.count) / static_cast<float>(count);
    for (uint32_t k = 0; k < count; ++k)
    {
        const auto i = static_cast<uint32_t>(static_cast<float>(k) * step);
        Float3 position = particles.position[i];
        float size = particles.size[i];
        if (space.local)
        {
            position = space.toWorld.TransformPoint(position);
            size *= space.scale;
        }
        Float3 color = tint;
        if (light.useParticleColor)
        {
            const Color& particle = particles.color[i];
            color = Float3{ ToLinear(particle.r) * color.x, ToLinear(particle.g) * color.y,
                            ToLinear(particle.b) * color.z } *
                    std::clamp(particle.a, 0.0f, 1.0f);
        }
        const float radius = size * light.radiusScale;
        if (radius > 0.0f && std::max({ color.x, color.y, color.z }) > 0.0f)
        {
            m_lights.push_back({ position, radius, color });
        }
    }
}

void ParticleRenderer::Simulate(rhi::ICommandList& commands)
{
    if (m_device != nullptr)
    {
        m_gpuRenderer->Simulate(commands);
    }

    // The strongest lights: brightest color over the largest area.
    if (m_lights.size() > kMaxCpuParticleLights)
    {
        const auto strength = [](const ParticleLight& light) {
            return std::max({ light.color.x, light.color.y, light.color.z }) * light.radius * light.radius;
        };
        std::ranges::nth_element(m_lights, m_lights.begin() + kMaxCpuParticleLights, std::greater{}, strength);
        m_lights.resize(kMaxCpuParticleLights);
    }
}

std::optional<DepthRange> ParticleRenderer::FindShadowDensityDepths(const Matrix4x4& worldToShadow) const
{
    std::optional<DepthRange> range;
    const auto include = [&range](float depth) {
        range = range ? DepthRange{ std::min(range->nearest, depth), std::max(range->farthest, depth) }
                      : DepthRange{ depth, depth };
    };
    for (const SubmittedEmitter& submitted : m_shadowDensityEmitters)
    {
        const EmitterAsset& asset = submitted.emitter->GetAsset();
        if (submitted.emitter->IsGpu())
        {
            const Matrix4x4 emitterToWorld = submitted.systemToWorld * asset.GetLocalTransform().ToMatrix();
            include(worldToShadow.TransformPoint(emitterToWorld.GetColumn(3)).z);
            continue;
        }
        const ParticleData& particles = submitted.emitter->GetParticles();
        const ParticleSpace space = GetParticleSpace(asset, submitted.systemToWorld);
        for (uint32_t i = 0; i < particles.count; ++i)
        {
            const Float3 position =
                space.local ? space.toWorld.TransformPoint(particles.position[i]) : particles.position[i];
            // Sprites face the sun in this pass, so a particle is all at the depth of its center.
            const Float3 p = worldToShadow.TransformPoint(position);
            if (std::min({ p.x, p.y, p.z }) >= 0.0f && std::max({ p.x, p.y, p.z }) <= 1.0f)
            {
                include(p.z);
            }
        }
    }
    return range;
}

rhi::TextureHandle ParticleRenderer::GetGpuLightTexture() const
{
    return m_gpuRenderer->GetLightTexture();
}

uint32_t ParticleRenderer::GetGpuLightCount() const
{
    return m_gpuRenderer->GetLightCount();
}

void ParticleRenderer::Upload()
{
    if (m_device == nullptr || (m_opaqueDraws.empty() && m_translucentDraws.empty() && m_distortionDraws.empty()))
    {
        return;
    }
    for (const auto& typeRenderer : m_typeRenderers)
    {
        typeRenderer->Upload();
    }
}

void ParticleRenderer::DrawShadowDepth(rhi::ICommandList& commands, rhi::BufferHandle shadowConstants)
{
    DrawList(m_shadowDepthDraws, commands, shadowConstants, ParticlePass::ShadowDepth);
}

void ParticleRenderer::DrawShadowDensity(rhi::ICommandList& commands, rhi::BufferHandle shadowConstants)
{
    DrawList(m_shadowDensityDraws, commands, shadowConstants, ParticlePass::ShadowDensity);
}

void ParticleRenderer::DrawOpaque(rhi::ICommandList& commands, rhi::BufferHandle frameConstants)
{
    DrawList(m_opaqueDraws, commands, frameConstants, ParticlePass::Scene);
}

void ParticleRenderer::DrawTranslucent(rhi::ICommandList& commands, rhi::BufferHandle frameConstants)
{
    DrawList(m_translucentDraws, commands, frameConstants, ParticlePass::Scene);
}

void ParticleRenderer::DrawOit(rhi::ICommandList& commands, rhi::BufferHandle frameConstants)
{
    DrawList(m_oitDraws, commands, frameConstants, ParticlePass::Oit);
}

void ParticleRenderer::DrawDistortion(rhi::ICommandList& commands, rhi::BufferHandle frameConstants)
{
    DrawList(m_distortionDraws, commands, frameConstants, ParticlePass::Scene);
}

void ParticleRenderer::DrawList(const std::vector<DrawItem>& draws, rhi::ICommandList& commands,
                                rhi::BufferHandle frameConstants, ParticlePass pass)
{
    if (m_device == nullptr)
    {
        return;
    }
    for (const DrawItem& item : draws)
    {
        item.renderer->DrawBatch(commands, frameConstants, item.batch, pass);
    }
}

uint32_t ParticleRenderer::GetDrawCallCount() const
{
    return static_cast<uint32_t>(m_opaqueDraws.size() + m_translucentDraws.size() + m_distortionDraws.size() +
                                 m_oitDraws.size() + m_shadowDepthDraws.size() + m_shadowDensityDraws.size()) +
           m_gpuRenderer->GetPassCount();
}

uint32_t ParticleRenderer::GetParticleCount() const
{
    uint32_t count = 0;
    for (const auto& typeRenderer : m_typeRenderers)
    {
        count += typeRenderer->GetParticleCount();
    }
    return count;
}

ParticleTypeRenderer* ParticleRenderer::FindTypeRenderer(std::string_view typeId) const
{
    for (const auto& typeRenderer : m_typeRenderers)
    {
        if (typeRenderer->GetTypeId() == typeId)
        {
            return typeRenderer.get();
        }
    }
    return nullptr;
}

} // namespace particles
