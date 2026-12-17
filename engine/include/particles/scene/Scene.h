#pragma once

#include "particles/scene/Lighting.h"
#include "particles/scene/SceneObject.h"
#include "particles/scene/TranslateGizmo.h"

#include <memory>
#include <span>
#include <string>
#include <vector>

namespace particles {

class CameraComponent;

// Owns all scene objects. Objects are kept in creation order, so a parent is always
// updated before its children.
class Scene
{
public:
    Scene();
    ~Scene();

    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    // `parent` must belong to this scene; nullptr creates a root object.
    SceneObject& CreateObject(std::string name, SceneObject* parent = nullptr);
    // Destroys the object and all its descendants. `object` must belong to this scene; not
    // allowed while the scene updates.
    void DestroyObject(SceneObject& object);
    void Clear();

    void Update(float deltaTime);

    std::span<const std::unique_ptr<SceneObject>> GetObjects() const { return m_objects; }

    // The camera the scene is rendered from: the first CameraComponent in creation order,
    // or nullptr when the scene has none.
    CameraComponent* FindCamera() const;

    LightingSettings lighting;
    // The editor's move gizmo, drawn over the frame when visible.
    TranslateGizmo gizmo;

private:
    std::vector<std::unique_ptr<SceneObject>> m_objects;
};

} // namespace particles
