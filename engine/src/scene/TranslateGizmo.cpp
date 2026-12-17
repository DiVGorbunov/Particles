#include "particles/scene/TranslateGizmo.h"

#include "particles/scene/CameraComponent.h"
#include "particles/scene/SceneObject.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace particles {

namespace {

constexpr GizmoHandle kAxes[] = { GizmoHandle::AxisX, GizmoHandle::AxisY, GizmoHandle::AxisZ };
constexpr GizmoHandle kPlanes[] = { GizmoHandle::PlaneXY, GizmoHandle::PlaneYZ, GizmoHandle::PlaneZX };

// Handles less visible than this cannot be grabbed: near edge-on, a small mouse move would
// throw the object far away.
constexpr float kMinPickVisibility = 0.35f;
// How close the ray must pass to an arrow, in arrow lengths (about 9 pixels at the default size).
constexpr float kArrowPickRadius = 0.075f;

Float3 Normalized(const Float3& v)
{
    const float length = Length(v);
    return length > 1e-12f ? v * (1.0f / length) : Float3{};
}

float SmoothStep(float edge0, float edge1, float x)
{
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// The two axes that span a square.
void GetPlaneAxes(GizmoHandle plane, Float3& first, Float3& second)
{
    switch (plane)
    {
    case GizmoHandle::PlaneXY: first = { 1.0f, 0.0f, 0.0f }; second = { 0.0f, 1.0f, 0.0f }; break;
    case GizmoHandle::PlaneYZ: first = { 0.0f, 1.0f, 0.0f }; second = { 0.0f, 0.0f, 1.0f }; break;
    default: first = { 0.0f, 0.0f, 1.0f }; second = { 1.0f, 0.0f, 0.0f }; break;
    }
}

// Where the ray crosses the plane through `origin` with `normal`; false behind the camera or
// when the ray runs along the plane.
bool IntersectPlane(const Ray& ray, const Float3& origin, const Float3& normal, Float3& point, float& distance)
{
    const float denominator = Dot(ray.direction, normal);
    if (std::abs(denominator) < 1e-4f)
    {
        return false;
    }
    distance = Dot(origin - ray.origin, normal) / denominator;
    if (distance <= 0.0f)
    {
        return false;
    }
    point = ray.origin + ray.direction * distance;
    return true;
}

// Closest approach of the ray and the line origin + axis * s (both directions unit length):
// `s` on the line and `t` on the ray. False when they are parallel.
bool ClosestOnLine(const Ray& ray, const Float3& origin, const Float3& axis, float& s, float& t)
{
    const Float3 w = origin - ray.origin;
    const float b = Dot(axis, ray.direction);
    const float denominator = 1.0f - b * b;
    if (denominator < 1e-5f)
    {
        return false;
    }
    const float d = Dot(axis, w);
    const float e = Dot(ray.direction, w);
    s = (b * e - d) / denominator;
    t = (e - b * d) / denominator;
    return true;
}

} // namespace

GizmoView GizmoView::FromCamera(const CameraComponent& camera)
{
    const Transform transform = camera.GetOwner().GetWorldTransform();
    GizmoView view;
    view.cameraPosition = transform.position;
    view.cameraForward = Normalized(transform.rotation.Rotate({ 0.0f, 0.0f, -1.0f }));
    view.tanHalfFov = std::tan(DegreesToRadians(camera.projection.verticalFovDegrees) * 0.5f);
    return view;
}

Ray GizmoView::MakeRay(const CameraComponent& camera, float ndcX, float ndcY, float aspectRatio) const
{
    // The camera looks along its local -Z with +Y up (CameraComponent).
    const Quat rotation = camera.GetOwner().GetWorldTransform().rotation;
    const Float3 local = { ndcX * tanHalfFov * aspectRatio, ndcY * tanHalfFov, -1.0f };
    return { cameraPosition, Normalized(rotation.Rotate(local)) };
}

Float3 GetGizmoHandleAxis(GizmoHandle handle)
{
    switch (handle)
    {
    case GizmoHandle::AxisX:
    case GizmoHandle::PlaneYZ: return { 1.0f, 0.0f, 0.0f };
    case GizmoHandle::AxisY:
    case GizmoHandle::PlaneZX: return { 0.0f, 1.0f, 0.0f };
    case GizmoHandle::AxisZ:
    case GizmoHandle::PlaneXY: return { 0.0f, 0.0f, 1.0f };
    default: return {};
    }
}

bool IsGizmoPlane(GizmoHandle handle)
{
    return handle == GizmoHandle::PlaneXY || handle == GizmoHandle::PlaneYZ || handle == GizmoHandle::PlaneZX;
}

float GetGizmoLength(const TranslateGizmo& gizmo, const GizmoView& view)
{
    // The depth along the view direction, not the distance: the size stays the same on screen
    // wherever the gizmo is in the viewport.
    const float depth = std::max(Dot(gizmo.position - view.cameraPosition, view.cameraForward), 0.01f);
    return 2.0f * depth * view.tanHalfFov * gizmo.screenSize;
}

float GetGizmoHandleVisibility(const TranslateGizmo& gizmo, const GizmoView& view, GizmoHandle handle)
{
    if (handle == GizmoHandle::None)
    {
        return 0.0f;
    }
    const Float3 toGizmo = Normalized(gizmo.position - view.cameraPosition);
    const float facing = std::abs(Dot(GetGizmoHandleAxis(handle), toGizmo));
    // An arrow vanishes when it points at the camera; a square when its normal is across the view.
    return IsGizmoPlane(handle) ? SmoothStep(0.1f, 0.25f, facing) : 1.0f - SmoothStep(0.93f, 0.985f, facing);
}

GizmoHandle PickGizmo(const TranslateGizmo& gizmo, const GizmoView& view, const Ray& ray)
{
    if (!gizmo.visible)
    {
        return GizmoHandle::None;
    }
    const float length = GetGizmoLength(gizmo, view);

    GizmoHandle best = GizmoHandle::None;
    float bestDistance = std::numeric_limits<float>::max();
    for (GizmoHandle plane : kPlanes)
    {
        if (GetGizmoHandleVisibility(gizmo, view, plane) < kMinPickVisibility)
        {
            continue;
        }
        Float3 first;
        Float3 second;
        GetPlaneAxes(plane, first, second);
        Float3 point;
        float distance = 0.0f;
        if (!IntersectPlane(ray, gizmo.position, GetGizmoHandleAxis(plane), point, distance))
        {
            continue;
        }
        const float u = Dot(point - gizmo.position, first) / length;
        const float v = Dot(point - gizmo.position, second) / length;
        const bool inside = u >= GizmoShape::kPlaneStart && u <= GizmoShape::kPlaneEnd &&
                            v >= GizmoShape::kPlaneStart && v <= GizmoShape::kPlaneEnd;
        if (inside && distance < bestDistance)
        {
            best = plane;
            bestDistance = distance;
        }
    }
    if (best != GizmoHandle::None)
    {
        return best;
    }

    float bestMiss = kArrowPickRadius * length;
    for (GizmoHandle axis : kAxes)
    {
        if (GetGizmoHandleVisibility(gizmo, view, axis) < kMinPickVisibility)
        {
            continue;
        }
        const Float3 direction = GetGizmoHandleAxis(axis);
        float s = 0.0f;
        float t = 0.0f;
        if (!ClosestOnLine(ray, gizmo.position, direction, s, t))
        {
            continue;
        }
        // The nearest point of the arrow (from its root to the tip of the cone) and how far the
        // ray passes from it.
        const Float3 onArrow = gizmo.position + direction * std::clamp(s, 0.0f, length);
        const float along = std::max(Dot(onArrow - ray.origin, ray.direction), 0.0f);
        const float miss = Length(ray.origin + ray.direction * along - onArrow);
        if (miss < bestMiss)
        {
            best = axis;
            bestMiss = miss;
        }
    }
    return best;
}

bool ProjectOnHandle(GizmoHandle handle, const Float3& origin, const Ray& ray, Float3& point)
{
    if (handle == GizmoHandle::None)
    {
        return false;
    }
    if (IsGizmoPlane(handle))
    {
        float distance = 0.0f;
        return IntersectPlane(ray, origin, GetGizmoHandleAxis(handle), point, distance);
    }
    const Float3 axis = GetGizmoHandleAxis(handle);
    float s = 0.0f;
    float t = 0.0f;
    if (!ClosestOnLine(ray, origin, axis, s, t) || t <= 0.0f)
    {
        return false;
    }
    point = origin + axis * s;
    return true;
}

} // namespace particles
