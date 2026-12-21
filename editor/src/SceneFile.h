#pragma once

#include "EditableParticleSystem.h"

#include <list>
#include <string>
#include <string_view>
#include <vector>

namespace particles {
class Scene;
}

// The editor's scene files (particles/scene/SceneXml.h). A file that is one of the editor's
// built-in assets (editor/assets/textures and models, ":/textures/..." in the application) is
// referred to by its path there; all others are embedded, so a saved scene opens anywhere.

// The systems with the meshes under them.
std::string SaveSceneFile(const std::list<EditableParticleSystem>& systems);

struct SceneFileLoadResult
{
    bool ok = false;
    std::string error; // why nothing was loaded, when !ok
    std::vector<std::string> warnings;
    std::vector<EditableParticleSystem> systems; // the scene's particle systems, for the panel
};

// Adds the scene's particle systems to `scene`.
SceneFileLoadResult LoadSceneFile(particles::Scene& scene, std::string_view xml);

// The scene the editor starts with: the one saved in editor/assets/scene.xml, or the demo built
// in code (DemoScene.cpp) when `builtInDemo` is set or that file is missing or broken.
std::vector<EditableParticleSystem> CreateStartupScene(particles::Scene& scene, bool builtInDemo);
