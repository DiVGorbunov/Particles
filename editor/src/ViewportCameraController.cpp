#include "ViewportCameraController.h"

#include <particles/scene/CameraComponent.h>
#include <particles/scene/SceneObject.h>

#include <algorithm>
#include <cmath>

using namespace particles;

namespace {

constexpr Float3 kWorldUp = { 0.0f, 1.0f, 0.0f };
constexpr Float3 kRight = { 1.0f, 0.0f, 0.0f };
constexpr Float3 kUp = { 0.0f, 1.0f, 0.0f };

Quat Orientation(const ViewportCameraController::View& view)
{
    return Quat::FromAxisAngle(kWorldUp, DegreesToRadians(view.yawDegrees)) *
           Quat::FromAxisAngle(kRight, DegreesToRadians(view.pitchDegrees));
}

} // namespace

ViewportCameraController::ViewportCameraController(SceneObject& camera)
    : ViewportCameraController(camera, View{})
{
}

ViewportCameraController::ViewportCameraController(SceneObject& camera, const View& view)
    : m_camera(camera)
{
    SetView(view);
}

void ViewportCameraController::SetView(const View& view)
{
    m_view = view;
    m_view.yawDegrees = std::remainder(m_view.yawDegrees, 360.0f);
    m_view.pitchDegrees = std::clamp(m_view.pitchDegrees, -settings.maxPitchDegrees, settings.maxPitchDegrees);
    m_view.distance = std::clamp(m_view.distance, settings.minDistance, settings.maxDistance);
    ApplyToCamera();
}

void ViewportCameraController::Rotate(float deltaX, float deltaY)
{
    ReportUserInput();
    // Dragging right turns the scene to the right (the camera goes left around the pivot);
    // dragging down tilts it towards the viewer (the camera goes up).
    View view = m_view;
    view.yawDegrees -= deltaX * settings.rotationDegreesPerPixel;
    view.pitchDegrees -= deltaY * settings.rotationDegreesPerPixel;
    SetView(view);
}

void ViewportCameraController::Pan(float deltaX, float deltaY, float viewportHeight)
{
    if (viewportHeight <= 0.0f)
    {
        return;
    }

    ReportUserInput();
    // Height of the visible area at the pivot's depth, in world units.
    const auto* camera = m_camera.GetComponent<CameraComponent>();
    const float fovDegrees = camera != nullptr ? camera->projection.verticalFovDegrees
                                               : CameraProjection{}.verticalFovDegrees;
    const float visibleHeight = 2.0f * m_view.distance * std::tan(DegreesToRadians(fovDegrees) * 0.5f);
    const float worldPerPixel = visibleHeight / viewportHeight;

    // The scene follows the cursor, so the camera moves the opposite way along its own axes.
    const Quat orientation = Orientation(m_view);
    const Float3 right = orientation.Rotate(kRight);
    const Float3 up = orientation.Rotate(kUp);

    View view = m_view;
    view.pivot += right * (-deltaX * worldPerPixel) + up * (deltaY * worldPerPixel);
    SetView(view);
}

void ViewportCameraController::Zoom(float wheelDelta)
{
    ReportUserInput();
    View view = m_view;
    view.distance *= std::exp(wheelDelta * settings.zoomPerWheelPixel);
    SetView(view);
}

void ViewportCameraController::ZoomBy(float distanceScale)
{
    if (distanceScale <= 0.0f)
    {
        return;
    }
    ReportUserInput();
    View view = m_view;
    view.distance *= distanceScale;
    SetView(view);
}

void ViewportCameraController::ReportUserInput() const
{
    if (onUserInput)
    {
        onUserInput();
    }
}

void ViewportCameraController::ApplyToCamera()
{
    // The camera looks along its local -Z, so it sits on the +Z side of the pivot.
    // The camera object is expected to be a root object: its local transform is its world one.
    const Quat orientation = Orientation(m_view);
    Transform transform = m_camera.GetLocalTransform();
    transform.rotation = orientation;
    transform.position = m_view.pivot + orientation.Rotate({ 0.0f, 0.0f, m_view.distance });
    m_camera.SetLocalTransform(transform);
}
