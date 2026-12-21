#pragma once

#include <particles/core/Engine.h>

#include <QObject>

#if !defined(__EMSCRIPTEN__)
#include <QTimer>
#endif

// Owns the engine instance and drives its frame loop: requestAnimationFrame on
// the web, a timer on desktop.
class EngineHost final : public QObject
{
    Q_OBJECT

public:
    explicit EngineHost(QObject* parent = nullptr);
    ~EngineHost() override;

    bool Start(const particles::EngineDesc& desc);
    void Stop();

    bool IsRunning() const { return m_running; }

    particles::Engine& GetEngine() { return m_engine; }
    const particles::Engine& GetEngine() const { return m_engine; }

signals:
    // Before each frame of the engine: the moment to move what the frame shows.
    void FrameStarting();

private:
    void ScheduleFrame();
    void TickFrame();

#if defined(__EMSCRIPTEN__)
    static bool OnAnimationFrame(double timeMs, void* userData);
    int m_animationFrameId = 0;
#else
    QTimer m_frameTimer;
#endif

    particles::Engine m_engine;
    bool m_running = false;
};
