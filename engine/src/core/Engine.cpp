#include "particles/core/Engine.h"

#include "particles/core/Log.h"
#include "particles/rhi/Device.h"
#include "render/Renderer.h"
#include "rhi/DeviceFactory.h"

#include <algorithm>

namespace particles {

namespace {

// Longer gaps (e.g. a background tab resuming) are simulated as one short step.
constexpr float kMaxDeltaSeconds = 0.1f;

} // namespace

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

    LogInfo("Particles engine {} starting, render backend: {}", GetVersion(), rhi::ToString(desc.backend));

    m_device = rhi::CreateDevice(desc.backend);
    if (!m_device || !m_device->Init({ .surface = desc.surface }))
    {
        LogError("Failed to initialize the {} device", rhi::ToString(desc.backend));
        m_device.reset();
        return false;
    }

    m_renderer = std::make_unique<Renderer>(*m_device);
    if (!m_renderer->Init())
    {
        LogError("Failed to initialize the renderer");
        Shutdown();
        return false;
    }

    m_clearColor = desc.clearColor;
    m_stats = {};
    m_lastTickTime = Clock::now();
    m_initialized = true;

    LogInfo("Engine initialized: {}", m_device->GetDescription());
    return true;
}

void Engine::Shutdown()
{
    // The renderer releases its GPU resources through the device, so it goes first.
    if (m_renderer)
    {
        m_renderer->Shutdown();
        m_renderer.reset();
    }
    if (m_device)
    {
        m_device->Shutdown();
        m_device.reset();
    }

    if (m_initialized)
    {
        LogInfo("Engine shut down after {} frames", m_stats.frameIndex);
        m_initialized = false;
    }
}

void Engine::Tick()
{
    if (!m_initialized)
    {
        return;
    }

    const Clock::time_point now = Clock::now();
    const float elapsed = std::chrono::duration<float>(now - m_lastTickTime).count();

    Step(std::clamp(elapsed, 0.0f, kMaxDeltaSeconds));

    const float frameTimeMs = elapsed * 1000.0f;
    m_stats.frameTimeMs =
        m_stats.frameIndex == 1 ? frameTimeMs : Lerp(m_stats.frameTimeMs, frameTimeMs, 0.05f);
}

void Engine::Step(float deltaTime)
{
    if (!m_initialized)
    {
        return;
    }
    // Time spent stepping is not made up for by the next Tick.
    m_lastTickTime = Clock::now();

    m_scene.Update(deltaTime);
    const RenderStats renderStats = m_renderer->RenderFrame(m_scene, m_clearColor);

    ++m_stats.frameIndex;
    m_stats.particleCount = renderStats.particleCount;
    m_stats.drawCalls = renderStats.drawCalls;
}

} // namespace particles
