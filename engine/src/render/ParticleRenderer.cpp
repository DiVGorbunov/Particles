#include "render/ParticleRenderer.h"

#include "particles/core/Log.h"
#include "particles/simulation/ParticleSystemInstance.h"
#include "render/GpuParticleRenderer.h"
#include "render/MeshParticleRenderer.h"
#include "render/RibbonRenderer.h"
#include "render/SpriteRenderer.h"

#include <algorithm>

namespace particles {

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
    m_device = nullptr;
}

void ParticleRenderer::BeginFrame(const Matrix4x4& view)
{
    m_opaqueDraws.clear();
    m_translucentDraws.clear();
    m_distortionDraws.clear();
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
    const BlendMode blendMode = emitter.GetAsset().renderer->blendMode;
    std::vector<DrawItem>& draws = IsOpaque(blendMode)                  ? m_opaqueDraws
                                   : blendMode == BlendMode::Distortion ? m_distortionDraws
                                                                        : m_translucentDraws;
    const bool canExtendLastBatch = !draws.empty() && draws.back().renderer == typeRenderer;
    const uint32_t batch = typeRenderer->Submit(emitter, systemToWorld, canExtendLastBatch);
    if (batch == ParticleTypeRenderer::kNoBatch)
    {
        return;
    }
    if (!canExtendLastBatch || draws.back().batch != batch)
    {
        draws.push_back({ typeRenderer, batch });
    }
}

void ParticleRenderer::Simulate(rhi::ICommandList& commands)
{
    if (m_device != nullptr)
    {
        m_gpuRenderer->Simulate(commands);
    }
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

void ParticleRenderer::DrawOpaque(rhi::ICommandList& commands, rhi::BufferHandle frameConstants)
{
    DrawList(m_opaqueDraws, commands, frameConstants);
}

void ParticleRenderer::DrawTranslucent(rhi::ICommandList& commands, rhi::BufferHandle frameConstants)
{
    DrawList(m_translucentDraws, commands, frameConstants);
}

void ParticleRenderer::DrawDistortion(rhi::ICommandList& commands, rhi::BufferHandle frameConstants)
{
    DrawList(m_distortionDraws, commands, frameConstants);
}

void ParticleRenderer::DrawList(const std::vector<DrawItem>& draws, rhi::ICommandList& commands,
                                rhi::BufferHandle frameConstants)
{
    if (m_device == nullptr)
    {
        return;
    }
    for (const DrawItem& item : draws)
    {
        item.renderer->DrawBatch(commands, frameConstants, item.batch);
    }
}

uint32_t ParticleRenderer::GetDrawCallCount() const
{
    return static_cast<uint32_t>(m_opaqueDraws.size() + m_translucentDraws.size() + m_distortionDraws.size()) +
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
