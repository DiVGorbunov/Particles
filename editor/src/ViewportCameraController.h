#pragma once

#include <particles/core/Math.h>

#include <functional>

namespace particles {
class SceneObject;
}

// Editor viewport navigation. Drives the transform of a camera scene object that orbits a
// pivot point:
//   right button drag - rotate the camera around the pivot (yaw and pitch);
//   left button drag  - move the camera and the pivot along the camera's X and Y axes;
//   wheel             - move the camera towards or away from the pivot.
// Input comes in viewport pixels; the controller has no platform dependencies.
class ViewportCameraController
{
public:
    // Where the camera looks from. The camera sits `distance` units from `pivot` and looks at it.
    struct View
    {
        particles::Float3 pivot = { 0.0f, 1.0f, 0.0f };
        float yawDegrees = 0.0f;     // rotation around world +Y; 0 looks along -Z
        float pitchDegrees = -12.0f; // rotation around the camera's X; negative looks down
        float distance = 11.0f;      // the demo row of effects along X spans about 12 units
    };

    struct Settings
    {
        float rotationDegreesPerPixel = 0.3f;
        float zoomPerWheelPixel = 0.0015f; // distance scales by exp(pixels * zoomPerWheelPixel)
        float minDistance = 0.1f;
        float maxDistance = 200.0f;
        float maxPitchDegrees = 89.0f;
    };

    // Starts from the default View.
    explicit ViewportCameraController(particles::SceneObject& camera);
    ViewportCameraController(particles::SceneObject& camera, const View& view);

    // Mouse movement in pixels, +X right, +Y down.
    void Rotate(float deltaX, float deltaY);
    // `viewportHeight` (in the same pixels) maps the movement to world units at the pivot's
    // depth, so the scene there follows the cursor.
    void Pan(float deltaX, float deltaY, float viewportHeight);
    // Wheel movement in pixels; positive moves away from the pivot.
    void Zoom(float wheelDelta);
    // Multiplies the distance to the pivot (a pinch: below 1 moves closer).
    void ZoomBy(float distanceScale);

    const View& GetView() const { return m_view; }
    void SetView(const View& view);

    Settings settings;
    // Called before the user's input (Rotate, Pan, Zoom, ZoomBy) moves the camera; not by SetView.
    std::function<void()> onUserInput;

private:
    void ReportUserInput() const;
    void ApplyToCamera();

    particles::SceneObject& m_camera;
    View m_view;
};
