#include "ViewportGizmo.h"

#include <particles/scene/CameraComponent.h>
#include <particles/scene/Scene.h>

#include <utility>

using namespace particles;

namespace {

// A drag that would throw the selection further than this (the ray nearly along the plane or
// the axis) is ignored for that mouse move.
constexpr float kMaxDragDistance = 200.0f;

} // namespace

ViewportGizmo::ViewportGizmo(Scene& scene)
    : m_scene(scene)
{
}

void ViewportGizmo::SetTarget(Target target)
{
    m_target = std::move(target);
    m_hasTarget = static_cast<bool>(m_target.getPosition) && static_cast<bool>(m_target.setPosition);
    m_scene.gizmo.hovered = GizmoHandle::None;
    m_scene.gizmo.active = GizmoHandle::None;
    Refresh();
}

void ViewportGizmo::ClearTarget()
{
    m_target = {};
    m_hasTarget = false;
    m_scene.gizmo.visible = false;
    m_scene.gizmo.hovered = GizmoHandle::None;
    m_scene.gizmo.active = GizmoHandle::None;
}

void ViewportGizmo::Refresh()
{
    m_scene.gizmo.visible = m_hasTarget;
    if (m_hasTarget)
    {
        m_scene.gizmo.position = m_target.getPosition();
    }
}

bool ViewportGizmo::Press(float x, float y, float viewportWidth, float viewportHeight)
{
    Ray ray;
    if (!m_hasTarget || !MakeRay(x, y, viewportWidth, viewportHeight, ray))
    {
        return false;
    }
    const CameraComponent* camera = m_scene.FindCamera();
    TranslateGizmo& gizmo = m_scene.gizmo;
    gizmo.position = m_target.getPosition();
    const GizmoHandle handle = PickGizmo(gizmo, GizmoView::FromCamera(*camera), ray);
    if (handle == GizmoHandle::None || !ProjectOnHandle(handle, gizmo.position, ray, m_dragStartPoint))
    {
        return false;
    }
    gizmo.active = handle;
    gizmo.hovered = handle;
    m_dragStartPosition = gizmo.position;
    return true;
}

void ViewportGizmo::Move(float x, float y, float viewportWidth, float viewportHeight)
{
    Ray ray;
    if (!m_hasTarget || !MakeRay(x, y, viewportWidth, viewportHeight, ray))
    {
        return;
    }
    TranslateGizmo& gizmo = m_scene.gizmo;
    if (gizmo.active == GizmoHandle::None)
    {
        gizmo.hovered = PickGizmo(gizmo, GizmoView::FromCamera(*m_scene.FindCamera()), ray);
        return;
    }

    // Measured from where the drag started, not from the last move, so the grabbed point stays
    // under the cursor and nothing drifts.
    Float3 point;
    if (!ProjectOnHandle(gizmo.active, m_dragStartPosition, ray, point))
    {
        return;
    }
    const Float3 offset = point - m_dragStartPoint;
    if (Length(offset) > kMaxDragDistance)
    {
        return;
    }
    m_target.setPosition(m_dragStartPosition + offset);
    gizmo.position = m_target.getPosition();
}

void ViewportGizmo::Release()
{
    TranslateGizmo& gizmo = m_scene.gizmo;
    if (gizmo.active == GizmoHandle::None)
    {
        return;
    }
    gizmo.active = GizmoHandle::None;
    if (m_hasTarget && m_target.dragFinished)
    {
        m_target.dragFinished();
    }
}

bool ViewportGizmo::IsDragging() const
{
    return m_scene.gizmo.active != GizmoHandle::None;
}

bool ViewportGizmo::IsHovering() const
{
    return m_scene.gizmo.visible && m_scene.gizmo.hovered != GizmoHandle::None;
}

bool ViewportGizmo::MakeRay(float x, float y, float viewportWidth, float viewportHeight, Ray& ray) const
{
    const CameraComponent* camera = m_scene.FindCamera();
    if (camera == nullptr || viewportWidth <= 0.0f || viewportHeight <= 0.0f)
    {
        return false;
    }
    const float ndcX = 2.0f * x / viewportWidth - 1.0f;
    const float ndcY = 1.0f - 2.0f * y / viewportHeight;
    ray = GizmoView::FromCamera(*camera).MakeRay(*camera, ndcX, ndcY, viewportWidth / viewportHeight);
    return true;
}
