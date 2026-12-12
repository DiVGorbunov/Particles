#include "particles/scene/CameraComponent.h"

#include "particles/scene/SceneObject.h"
#include "particles/simulation/Parameters.h"

#include <algorithm>

namespace particles {

namespace {

constexpr float kMinFovDegrees = 1.0f;
constexpr float kMaxFovDegrees = 179.0f;
constexpr float kMinNearPlane = 1e-4f;

constexpr ChoiceOption kTonemapperNames[] = { { "None", "None (clamp)" },
                                              { "Aces", "ACES filmic" },
                                              { "AgX", "AgX" },
                                              { "Neutral", "Khronos PBR Neutral" } };

} // namespace

void PostProcessSettings::Reflect(ParameterVisitor& visitor)
{
    visitor.Float({ "exposure", "Exposure (stops)" }, exposure, { -5.0f, 5.0f, 0.1f });
    visitor.Enum({ "tonemapper", "Tonemapper" }, tonemapper, kTonemapperNames);
    visitor.Bool({ "bloom", "Bloom" }, bloom);
    visitor.Float({ "bloomIntensity", "Bloom intensity" }, bloomIntensity, { 0.0f, 4.0f, 0.05f });
    visitor.Float({ "bloomThreshold", "Bloom threshold" }, bloomThreshold, { 0.0f, 10.0f, 0.05f });
    visitor.Float({ "bloomSoftKnee", "Bloom soft knee" }, bloomSoftKnee, { 0.0f, 1.0f, 0.05f });
    visitor.Float({ "bloomScatter", "Bloom scatter" }, bloomScatter, { 0.0f, 1.0f, 0.05f });
    visitor.Bool({ "distortion", "Distortion" }, distortion);
    visitor.Float({ "vignette", "Vignette" }, vignette, { 0.0f, 1.0f, 0.05f });
    visitor.Bool({ "orderIndependentTransparency", "Order-independent transparency" }, orderIndependentTransparency);
}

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
