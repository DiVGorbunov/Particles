#pragma once

namespace particles {
class Scene;
}

// Fills the scene with a sample effect built from emitter modules, until the editor can
// create and load effects itself.
void CreateDemoScene(particles::Scene& scene);
