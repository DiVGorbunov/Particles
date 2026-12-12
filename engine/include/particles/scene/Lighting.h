#pragma once

#include "particles/core/Math.h"

namespace particles {

class ParameterVisitor;

// How a scene is lit: one sun (a directional light, optionally with shadows), a sky / ground
// ambient term, and lights carried by particles (the Light module). Lit things are the scene
// meshes, mesh particles and sprites whose renderer is marked Lit; the rest (fire, sparks,
// glow) shows its own colors as before. Colors are picked as the editor shows them (sRGB).
struct LightingSettings
{
    // Where the sun is: the compass direction it shines from (0: from +Z, 90: from +X) and its
    // height above the horizon.
    float sunAzimuthDegrees = 125.0f;
    float sunElevationDegrees = 30.0f;
    Color sunColor = { 1.0f, 0.8f, 0.62f, 1.0f };
    float sunIntensity = 1.0f;

    // Light from everywhere else: the sky color on surfaces facing up, the ground color on
    // those facing down, blended in between.
    Color skyColor = { 0.42f, 0.5f, 0.68f, 1.0f };
    Color groundColor = { 0.22f, 0.2f, 0.19f, 1.0f };
    float ambientIntensity = 0.3f;

    // Sun shadows of meshes and opaque mesh particles, out to this distance from the camera.
    bool shadows = true;
    float shadowDistance = 25.0f;
    // Lit alpha-blended sprites (smoke, dust) cast soft shadows on everything, themselves
    // included: the sun light is absorbed by their density. 0 turns it off.
    float particleShadowDensity = 0.6f;

    // Particles with a Light module light their surroundings.
    bool particleLights = true;

    // Lit things fade into the background color with distance: 0 none, more is thicker.
    float fogDensity = 0.025f;

    // Unit vector from the scene towards the sun.
    Float3 GetSunDirection() const;

    void Reflect(ParameterVisitor& visitor);
};

} // namespace particles
