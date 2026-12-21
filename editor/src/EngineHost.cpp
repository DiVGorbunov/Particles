#include "EngineHost.h"

#if defined(__EMSCRIPTEN__)
#include <emscripten/html5.h>
#endif

EngineHost::EngineHost(QObject* parent)
    : QObject(parent)
{
#if !defined(__EMSCRIPTEN__)
    m_frameTimer.setTimerType(Qt::PreciseTimer);
    m_frameTimer.setInterval(16);
    connect(&m_frameTimer, &QTimer::timeout, this, &EngineHost::TickFrame);
#endif
}

EngineHost::~EngineHost()
{
    Stop();
}

bool EngineHost::Start(const particles::EngineDesc& desc)
{
    if (m_running)
    {
        return true;
    }

    if (!m_engine.Init(desc))
    {
        return false;
    }

    m_running = true;
    ScheduleFrame();
    return true;
}

void EngineHost::Stop()
{
    if (!m_running)
    {
        return;
    }
    m_running = false;

#if defined(__EMSCRIPTEN__)
    if (m_animationFrameId != 0)
    {
        emscripten_cancel_animation_frame(m_animationFrameId);
        m_animationFrameId = 0;
    }
#else
    m_frameTimer.stop();
#endif

    m_engine.Shutdown();
}

void EngineHost::ScheduleFrame()
{
#if defined(__EMSCRIPTEN__)
    m_animationFrameId = emscripten_request_animation_frame(&EngineHost::OnAnimationFrame, this);
#else
    m_frameTimer.start();
#endif
}

void EngineHost::TickFrame()
{
    if (m_running)
    {
        emit FrameStarting();
        m_engine.Tick();
    }
}

#if defined(__EMSCRIPTEN__)
bool EngineHost::OnAnimationFrame(double /*timeMs*/, void* userData)
{
    auto* self = static_cast<EngineHost*>(userData);
    self->m_animationFrameId = 0;
    self->TickFrame();
    if (self->m_running)
    {
        self->ScheduleFrame();
    }
    return false; // one-shot request; the next frame is scheduled explicitly
}
#endif
