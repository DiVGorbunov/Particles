#pragma once

#include "CinematicCamera.h"
#include "EditableParticleSystem.h"

#include <vector>

namespace particles {
class Scene;
}

// The ground everything stands on. It is the editor's stage, not part of the scene files
// (SceneFile.h).
void CreateStage(particles::Scene& scene);

// Fills the scene with sample effects built from emitter modules in code. The editor starts
// with the scene saved in editor/assets/scene.xml instead, which began as this demo; the page
// shows this one with ?demo in its address. Returns the particle systems for the editor panel.
std::vector<EditableParticleSystem> CreateDemoScene(particles::Scene& scene);

// The cinematic camera's tour of the scene: a shot of each effect it knows, found by name among
// the scene's root objects (one that is not there is left out).
std::vector<CinematicShot> CreateDemoShots(const particles::Scene& scene);
