#include "render/ParticleRenderer.h"

#include "particles/core/Log.h"
#include "particles/simulation/ParticleSystemInstance.h"
#include "render/RibbonRenderer.h"
#include "render/SpriteRenderer.h"

#include <algorithm>

namespace particles {

ParticleRenderer::ParticleRenderer()
{
    // One type renderer per RendererDesc type of Renderers.h.
    m_typeRenderers.push_back(std::make_unique<SpriteRenderer>());
    m_typeRenderers.push_back(std::make_unique<RibbonRenderer>());
}

ParticleRenderer::~ParticleRenderer()
{
    Shutdown();
}

bool ParticleRenderer::Init(rhi::IDevice& device)
{
    m_device = &device;
    m_textures.Init(device);
    for (const auto& typeRenderer : m_typeRenderers)
    {
        if (!typeRenderer->Init(device, m_textures))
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
    // The type renderers draw with the cached textures: they go first.
    for (const auto& typeRenderer : m_typeRenderers)
    {
        typeRenderer->Shutdown();
    }
    m_textures.Shutdown();
    m_drawList.clear();
    m_device = nullptr;
}

void ParticleRenderer::BeginFrame(const Matrix4x4& view)
{
    m_drawList.clear();
    m_textures.ReleaseUnused();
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

    // The emitter may join the previous draw only if that draw is the last one so far.
    const bool canExtendLastBatch = !m_drawList.empty() && m_drawList.back().renderer == typeRenderer;
    const uint32_t batch = typeRenderer->Submit(emitter, systemToWorld, canExtendLastBatch);
    if (batch == ParticleTypeRenderer::kNoBatch)
    {
        return;
    }
    if (!canExtendLastBatch || m_drawList.back().batch != batch)
    {
        m_drawList.push_back({ typeRenderer, batch });
    }
}

void ParticleRenderer::Draw(rhi::ICommandList& commands, rhi::BufferHandle frameConstants)
{
    if (m_drawList.empty() || m_device == nullptr)
    {
        return;
    }
    for (const auto& typeRenderer : m_typeRenderers)
    {
        typeRenderer->Upload();
    }
    for (const DrawItem& item : m_drawList)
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
