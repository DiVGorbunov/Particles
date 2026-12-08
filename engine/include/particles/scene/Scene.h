#pragma once

#include "particles/scene/SceneObject.h"

#include <memory>
#include <span>
#include <string>
#include <vector>

namespace particles {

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
    void Clear();

    void Update(float deltaTime);

    std::span<const std::unique_ptr<SceneObject>> GetObjects() const { return m_objects; }

private:
    std::vector<std::unique_ptr<SceneObject>> m_objects;
};

} // namespace particles
