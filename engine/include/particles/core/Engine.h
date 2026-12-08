#pragma once

#include "particles/render/RenderTypes.h"

#include <cstdint>
#include <memory>
#include <string_view>

namespace particles {

class IRenderer;

struct EngineDesc
{
    RenderBackend backend = DefaultRenderBackend();
    SurfaceDesc surface;
    Color clearColor = { 0.11f, 0.13f, 0.18f, 1.0f };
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

    // Advances the simulation by one frame and renders it.
    void Tick();

    bool IsInitialized() const { return m_initialized; }
    uint64_t GetFrameIndex() const { return m_frameIndex; }

    void SetClearColor(const Color& color) { m_clearColor = color; }
    const Color& GetClearColor() const { return m_clearColor; }

    IRenderer* GetRenderer() const { return m_renderer.get(); }

private:
    std::unique_ptr<IRenderer> m_renderer;
    Color m_clearColor;
    uint64_t m_frameIndex = 0;
    bool m_initialized = false;
};

} // namespace particles
