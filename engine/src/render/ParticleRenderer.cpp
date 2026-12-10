#include "render/ParticleRenderer.h"

#include "particles/core/Log.h"
#include "particles/simulation/ParticleSystemInstance.h"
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
    m_device = nullptr;
}

void ParticleRenderer::BeginFrame(const Matrix4x4& view)
{
    m_opaqueDraws.clear();
    m_translucentDraws.clear();
    for (const auto& typeRenderer : m_typeRenderers)
    {
        typeRenderer->BeginFrame(view);
    }
}

void ParticleRenderer::Submit(const EmitterInstance& emitter, const Matrix4x4& systemToWorld)
{
    if (m_device == nullptr || emitter.GetParticles().count == 0)
    {
        return;
    }

    const std::string_view typeId = emitter.GetAsset().renderer->GetTypeId();
    ParticleTypeRenderer* typeRenderer = FindTypeRenderer(typeId);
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
    std::vector<DrawItem>& draws = IsOpaque(emitter.GetAsset().renderer->blendMode) ? m_opaqueDraws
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

void ParticleRenderer::Upload()
{
    if (m_device == nullptr || (m_opaqueDraws.empty() && m_translucentDraws.empty()))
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
