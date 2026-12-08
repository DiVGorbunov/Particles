#pragma once

namespace particles {

class SceneObject;

// Behaviour attached to a SceneObject (particle system, later meshes, lights, ...).
class Component
{
public:
    virtual ~Component() = default;

    virtual void Update(float /*deltaTime*/) {}

    SceneObject& GetOwner() const { return *m_owner; }

private:
    friend class SceneObject;
    SceneObject* m_owner = nullptr;
};

} // namespace particles
