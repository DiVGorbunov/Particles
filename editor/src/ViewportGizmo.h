#pragma once

#include <particles/core/Math.h>
#include <particles/scene/TranslateGizmo.h>

#include <functional>

namespace particles {
class Scene;
}

// Moves the editor's selection with the move gizmo (particles::TranslateGizmo, drawn by the
// engine): pressing on an arrow drags the selection along that world axis, pressing on a
// square between two arrows drags it in their plane. Hovering highlights the handle under the
// cursor. Input comes in viewport pixels (+Y down) with the viewport size; the class has no
// platform dependencies.
class ViewportGizmo
{
public:
    // What the gizmo moves, in world space. The setter does the rest (an emitter turns the point
    // into its offset in the system).
    struct Target
    {
        std::function<particles::Float3()> getPosition;
        std::function<void(const particles::Float3&)> setPosition;
        std::function<void()> dragFinished; // optional
    };

    explicit ViewportGizmo(particles::Scene& scene);

    void SetTarget(Target target);
    void ClearTarget();
    // Puts the gizmo where the target is now (after it was moved some other way).
    void Refresh();

    // True when the press landed on a handle: the drag is the gizmo's, not the camera's.
    bool Press(float x, float y, float viewportWidth, float viewportHeight);
    // Drags, or updates the highlighted handle when not dragging.
    void Move(float x, float y, float viewportWidth, float viewportHeight);
    void Release();

    bool IsDragging() const;
    bool IsHovering() const;

private:
    bool MakeRay(float x, float y, float viewportWidth, float viewportHeight, particles::Ray& ray) const;

    particles::Scene& m_scene;
    Target m_target;
    bool m_hasTarget = false;
    particles::Float3 m_dragStartPosition{}; // the target's position when the drag started
    particles::Float3 m_dragStartPoint{};    // the grabbed point on the handle's line or plane
};
