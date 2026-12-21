#pragma once

#include "ViewportCameraController.h"

#include <particles/core/Math.h>

#include <QElapsedTimer>
#include <QObject>

#include <cstddef>
#include <vector>

namespace particles {
class Scene;
class SceneObject;
} // namespace particles

// How the cinematic camera shows one thing: the view it takes, which slowly turns around it.
struct CinematicShot
{
    // What is shown: the view's pivot is relative to it, so the shot follows an object that was
    // moved, and is left out once the object is gone. Null: the pivot is a world position.
    const particles::SceneObject* target = nullptr;
    ViewportCameraController::View view;  // in the middle of the shot
    float turnDegreesPerSecond = 2.5f;
};

// Flies the viewport camera from shot to shot in a loop. It never stops: within a shot the
// camera turns around the target, and between two shots it blends from one moving view to the
// other, so the speed has no jumps either. It drives the ViewportCameraController, so when the
// user moves the camera the flight ends and they go on from the very view they saw.
class CinematicCamera final : public QObject
{
    Q_OBJECT

public:
    CinematicCamera(const particles::Scene& scene, ViewportCameraController& controller,
                    std::vector<CinematicShot> shots, QObject* parent = nullptr);
    ~CinematicCamera() override;

    // Starts with a flight from the current view to the first shot.
    void SetActive(bool active);
    bool IsActive() const { return m_active; }
    // For a scene with other objects (one that was opened).
    void SetShots(std::vector<CinematicShot> shots);

    // Once per frame, before the scene is drawn.
    void Update();

signals:
    void ActiveChanged(bool active);

private:
    bool IsAvailable(const CinematicShot& shot) const;
    // The view of a shot `time` seconds from its middle.
    static ViewportCameraController::View GetView(const CinematicShot& shot, float time);
    // Makes the next available shot after `index` the destination; false if there is none.
    bool FlyToNext(size_t index);

    const particles::Scene& m_scene;
    ViewportCameraController& m_controller;
    std::vector<CinematicShot> m_shots;

    bool m_active = false;
    QElapsedTimer m_clock;     // since the last Update
    float m_time = 0.0f;       // since the flight to the current shot began
    float m_travelTime = 0.0f; // how long that flight takes
    size_t m_current = 0;
    ViewportCameraController::View m_fromView; // where the flight began, in the middle of its shot
    float m_fromTurn = 0.0f;                   // how that view turns, degrees per second
};
