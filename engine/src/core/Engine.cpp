#include "particles/core/Engine.h"

#include "particles/core/Log.h"
#include "particles/render/Renderer.h"
#include "render/RendererFactory.h"

namespace particles {

Engine::Engine() = default;

Engine::~Engine()
{
    Shutdown();
}

std::string_view Engine::GetVersion()
{
    return PARTICLES_VERSION_STRING;
}

bool Engine::Init(const EngineDesc& desc)
{
    if (m_initialized)
    {
        LogWarning("Engine::Init called on an already initialized engine");
        return true;
    }

    LogInfo("Particles engine {} starting, render backend: {}", GetVersion(), ToString(desc.backend));

    m_renderer = CreateRenderer(desc.backend);
    if (!m_renderer)
    {
        return false;
    }

    if (!m_renderer->Init(desc.surface))
    {
        LogError("Failed to initialize the {} renderer", ToString(desc.backend));
        m_renderer.reset();
        return false;
    }

    m_clearColor = desc.clearColor;
    m_frameIndex = 0;
    m_initialized = true;

    LogInfo("Engine initialized: {}", m_renderer->GetDeviceDescription());
    return true;
}

void Engine::Shutdown()
{
    if (m_renderer)
    {
        m_renderer->Shutdown();
        m_renderer.reset();
    }

    if (m_initialized)
    {
        LogInfo("Engine shut down after {} frames", m_frameIndex);
        m_initialized = false;
    }
}

void Engine::Tick()
{
    if (!m_initialized)
    {
        return;
    }

    m_renderer->BeginFrame();
    m_renderer->Clear(m_clearColor);
    m_renderer->EndFrame();

    ++m_frameIndex;
}

} // namespace particles
