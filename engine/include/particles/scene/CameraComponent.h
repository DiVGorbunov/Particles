#pragma once

#include "particles/core/Matrix.h"
#include "particles/core/Transform.h"
#include "particles/scene/Component.h"

#include <cstdint>

namespace particles {

class ParameterVisitor;

// How HDR scene colors become the colors on screen.
enum class Tonemapper : uint8_t
{
    None,    // clamped at 1: bright colors clip
    Aces,    // the ACES filmic curve (Stephen Hill's fit): contrasty, highlights roll off to white
    AgX,     // AgX (Blender): softer, keeps saturated highlights from skewing in hue
    Neutral, // Khronos PBR Neutral: colors up to ~0.8 as they are, only highlights compressed
};

// What the Renderer does to the HDR image after the scene is drawn, in this order: distortion
// (by distortion particles), exposure, bloom, tonemapping, vignette, sRGB encoding.
struct PostProcessSettings
{
    float exposure = 0.0f; // stops: each +1 doubles the brightness
    Tonemapper tonemapper = Tonemapper::AgX;
    // Bloom: light bleeding around what is brighter than the threshold (after exposure). Above
    // 1 only HDR colors glow, such as particles with an intensity above 1.
    bool bloom = true;
    float bloomIntensity = 0.5f;
    float bloomThreshold = 1.0f;
    float bloomSoftKnee = 0.5f; // 0: a hard threshold, 1: a gradual one
    float bloomScatter = 0.7f;  // 0: a tight glow, 1: a wide haze
    bool distortion = true;     // distortion particles bend the image
    float vignette = 0.25f;     // darkening towards the corners, 0..1
    // Not a post effect, but a choice of how the camera's image is made: alpha-blended sprites
    // blend by a weighted average (weighted blended OIT) instead of in drawing order, so they
    // need no sorting and overlapping effects (and GPU particles) blend correctly.
    bool orderIndependentTransparency = true;

    void Reflect(ParameterVisitor& visitor);
};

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
    PostProcessSettings postProcess;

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
