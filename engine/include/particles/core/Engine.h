#pragma once

#include "particles/core/Math.h"
#include "particles/rhi/Types.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string_view>

namespace particles {

class ParticleEmitter;
class Renderer;

namespace rhi {
class IDevice;
}

struct EngineDesc
{
    rhi::RenderBackend backend = rhi::DefaultRenderBackend();
    rhi::SurfaceDesc surface;
    Color clearColor = { 0.11f, 0.13f, 0.18f, 1.0f };
};

struct EngineStats
{
    uint64_t frameIndex = 0;
    uint32_t particleCount = 0;
    float frameTimeMs = 0.0f; // smoothed time between ticks
};

class Engine
{
public:
    Engine();
    ~Engine();

    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    static std::string_view GetVersion();

    bool Init(const EngineDesc& desc);
    void Shutdown();

    // Advances the simulation by the time since the previous tick and renders a frame.
    void Tick();

    bool IsInitialized() const { return m_initialized; }
    const EngineStats& GetStats() const { return m_stats; }

    void SetClearColor(const Color& color) { m_clearColor = color; }
    const Color& GetClearColor() const { return m_clearColor; }

    rhi::IDevice* GetDevice() const { return m_device.get(); }

private:
    using Clock = std::chrono::steady_clock;

    std::unique_ptr<rhi::IDevice> m_device;
    std::unique_ptr<Renderer> m_renderer;
    std::unique_ptr<ParticleEmitter> m_emitter;

    Color m_clearColor;
    EngineStats m_stats;
    Clock::time_point m_lastTickTime;
    bool m_initialized = false;
};

} // namespace particles
