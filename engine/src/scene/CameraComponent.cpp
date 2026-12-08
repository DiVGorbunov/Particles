#include "particles/scene/CameraComponent.h"

#include "particles/scene/SceneObject.h"

#include <algorithm>

namespace particles {

namespace {

constexpr float kMinFovDegrees = 1.0f;
constexpr float kMaxFovDegrees = 179.0f;
constexpr float kMinNearPlane = 1e-4f;

} // namespace

Matrix4x4 CameraProjection::GetMatrix(float aspectRatio, ClipDepthRange depthRange) const
{
    // Keep the matrix finite whatever the settings are.
    const float fov = DegreesToRadians(std::clamp(verticalFovDegrees, kMinFovDegrees, kMaxFovDegrees));
    const float nearZ = std::max(nearPlane, kMinNearPlane);
    const float farZ = std::max(farPlane, nearZ * 2.0f);
    const float aspect = aspectRatio > 0.0f ? aspectRatio : 1.0f;
    return Matrix4x4::Perspective(fov, aspect, nearZ, farZ, depthRange);
}

Matrix4x4 CameraComponent::GetViewMatrix() const
{
    return MakeViewMatrix(GetOwner().GetWorldTransform());
}

Matrix4x4 CameraComponent::MakeViewMatrix(Transform cameraToWorld)
{
    cameraToWorld.scale = 1.0f;
    return cameraToWorld.Inverse().ToMatrix();
}

} // namespace particles
