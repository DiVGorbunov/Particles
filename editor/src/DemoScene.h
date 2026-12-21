#pragma once

#include "CinematicCamera.h"
#include "EditableParticleSystem.h"

#include <vector>

namespace particles {
class Scene;
}

// Fills the scene with sample effects built from emitter modules, until the editor can
// create and load effects itself. Returns the particle systems for the editor panel.
std::vector<EditableParticleSystem> CreateDemoScene(particles::Scene& scene);

// The cinematic camera's tour of the systems CreateDemoScene returned.
std::vector<CinematicShot> CreateDemoShots(const std::vector<EditableParticleSystem>& systems);
