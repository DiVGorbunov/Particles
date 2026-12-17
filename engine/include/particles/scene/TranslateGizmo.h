#pragma once

#include "particles/core/Math.h"

#include <cstdint>

namespace particles {

class CameraComponent;

// The parts of a move gizmo that can be grabbed: an arrow moves along its world axis, a square
// between two arrows moves in their plane.
enum class GizmoHandle : uint8_t
{
    None,
    AxisX,
    AxisY,
    AxisZ,
    PlaneXY,
    PlaneYZ,
    PlaneZX,
};

// A half-line in world space; `direction` has unit length.
struct Ray
{
    Float3 origin{};
    Float3 direction = { 0.0f, 0.0f, -1.0f };
};

// Where the gizmo is looked at from. Built from the scene camera, so the editor (picking) and
// the renderer (drawing) agree on the gizmo's size and on which handles face the camera.
struct GizmoView
{
    Float3 cameraPosition{};
    Float3 cameraForward = { 0.0f, 0.0f, -1.0f };
    float tanHalfFov = 0.57735f; // tan(30 degrees)

    static GizmoView FromCamera(const CameraComponent& camera);
    // The ray through a point of the viewport, in normalized device coordinates (-1..1, +Y up).
    Ray MakeRay(const CameraComponent& camera, float ndcX, float ndcY, float aspectRatio) const;
};

// The move (translate) gizmo the editor shows at the selected object: three arrows along the
// world axes and three squares between them. It keeps its size on screen, and the arrows and
// squares that the camera sees edge-on fade out and cannot be grabbed. The renderer draws it
// over the finished frame; the editor sets it and does the dragging (PickGizmo, ProjectOnHandle).
struct TranslateGizmo
{
    bool visible = false;
    Float3 position{};
    GizmoHandle hovered = GizmoHandle::None; // drawn highlighted
    GizmoHandle active = GizmoHandle::None;  // being dragged: drawn highlighted, the rest dimmed
    float screenSize = 0.17f;                // arrow length as a share of the viewport height
};

// Shape of the gizmo, in units of the arrow length.
namespace GizmoShape {
inline constexpr float kShaftRadius = 0.018f;
inline constexpr float kConeLength = 0.24f;
inline constexpr float kConeRadius = 0.07f;
inline constexpr float kPlaneStart = 0.22f; // the squares span kPlaneStart..kPlaneEnd on both axes
inline constexpr float kPlaneEnd = 0.48f;
} // namespace GizmoShape

// The world axis of an arrow (AxisX/Y/Z) or the normal of a square (PlaneXY: Z, PlaneYZ: X,
// PlaneZX: Y).
Float3 GetGizmoHandleAxis(GizmoHandle handle);
bool IsGizmoPlane(GizmoHandle handle);

// The arrow length in world units at the gizmo's distance from the camera.
float GetGizmoLength(const TranslateGizmo& gizmo, const GizmoView& view);

// 0 for an arrow pointing at the camera or a square seen edge-on, 1 when it is seen well.
float GetGizmoHandleVisibility(const TranslateGizmo& gizmo, const GizmoView& view, GizmoHandle handle);

// The handle under the ray: a square the ray passes through, else the nearest arrow it passes
// close enough to.
GizmoHandle PickGizmo(const TranslateGizmo& gizmo, const GizmoView& view, const Ray& ray);

// The point that `handle`'s line or plane through `origin` has under the ray: dragging moves the
// object by the difference between two such points. False when the ray misses it (runs parallel
// to it or meets it behind the camera).
bool ProjectOnHandle(GizmoHandle handle, const Float3& origin, const Ray& ray, Float3& point);

} // namespace particles
