#pragma once

#include "particles/core/Math.h"
#include "particles/rhi/Types.h"
#include "particles/scene/Scene.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string_view>

namespace particles {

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
    uint32_t drawCalls = 0;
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

    // Advances the scene by the time since the previous tick and renders a frame.
    void Tick();
    // The same with a given time step, whatever the clock says: renders an effect's next moments
    // as fast as the device can (the editor's previews).
    void Step(float deltaTime);

    bool IsInitialized() const { return m_initialized; }
    const EngineStats& GetStats() const { return m_stats; }

    // The scene exists independently of the device and can be filled before Init.
    Scene& GetScene() { return m_scene; }
    const Scene& GetScene() const { return m_scene; }

    void SetClearColor(const Color& color) { m_clearColor = color; }
    const Color& GetClearColor() const { return m_clearColor; }

    rhi::IDevice* GetDevice() const { return m_device.get(); }

private:
    using Clock = std::chrono::steady_clock;

    Scene m_scene;
    std::unique_ptr<rhi::IDevice> m_device;
    std::unique_ptr<Renderer> m_renderer;

    Color m_clearColor;
    EngineStats m_stats;
    Clock::time_point m_lastTickTime;
    bool m_initialized = false;
};

} // namespace particles
