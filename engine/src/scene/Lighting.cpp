#include "particles/scene/Lighting.h"

#include "particles/simulation/Parameters.h"

#include <algorithm>
#include <cmath>

namespace particles {

Float3 LightingSettings::GetSunDirection() const
{
    const float azimuth = DegreesToRadians(sunAzimuthDegrees);
    // Straight overhead has no compass direction left; keep a little of it.
    const float elevation = DegreesToRadians(std::clamp(sunElevationDegrees, -89.0f, 89.0f));
    const float horizontal = std::cos(elevation);
    return { std::sin(azimuth) * horizontal, std::sin(elevation), std::cos(azimuth) * horizontal };
}

void LightingSettings::Reflect(ParameterVisitor& visitor)
{
    visitor.Float({ "sunAzimuth", "Sun direction (degrees)" }, sunAzimuthDegrees, { 0.0f, 360.0f, 1.0f });
    visitor.Float({ "sunElevation", "Sun height (degrees)" }, sunElevationDegrees, { -10.0f, 90.0f, 1.0f });
    visitor.ColorValue({ "sunColor", "Sun color" }, sunColor);
    visitor.Float({ "sunIntensity", "Sun intensity" }, sunIntensity, { 0.0f, 10.0f, 0.05f });
    visitor.ColorValue({ "skyColor", "Sky color" }, skyColor);
    visitor.ColorValue({ "groundColor", "Ground color" }, groundColor);
    visitor.Float({ "ambientIntensity", "Ambient intensity" }, ambientIntensity, { 0.0f, 4.0f, 0.05f });
    visitor.Bool({ "shadows", "Shadows" }, shadows);
    visitor.Float({ "shadowDistance", "Shadow distance" }, shadowDistance, { 5.0f, 100.0f, 1.0f });
    visitor.Float({ "particleShadowDensity", "Particle shadow density" }, particleShadowDensity,
                  { 0.0f, 4.0f, 0.05f });
    visitor.Bool({ "particleLights", "Particle lights" }, particleLights);
    visitor.Float({ "fogDensity", "Fog density" }, fogDensity, { 0.0f, 0.2f, 0.005f });
}

} // namespace particles
