#pragma once

#include "particles/core/Matrix.h"
#include "particles/core/Transform.h"
#include "particles/scene/Component.h"

namespace particles {

// Projection settings of a camera. The aspect ratio is not stored: it comes from the
// viewport the camera renders into.
struct CameraProjection
{
    float verticalFovDegrees = 60.0f;
    float nearPlane = 0.05f;
    float farPlane = 500.0f;

    Matrix4x4 GetMatrix(float aspectRatio, ClipDepthRange depthRange) const;
};

// A camera placed by its scene object: it sits at the object's world position and looks
// along the object's local -Z, with local +Y up. The object's scale is ignored.
class CameraComponent final : public Component
{
public:
    CameraProjection projection;

    // World -> view space: the inverse of the camera's world placement.
    Matrix4x4 GetViewMatrix() const;

    // View -> clip space.
    Matrix4x4 GetProjectionMatrix(float aspectRatio, ClipDepthRange depthRange) const
    {
        return projection.GetMatrix(aspectRatio, depthRange);
    }

    // World -> view space for a camera at `cameraToWorld` (scale ignored); used when a
    // view is needed without a camera object.
    static Matrix4x4 MakeViewMatrix(Transform cameraToWorld);
};

} // namespace particles
