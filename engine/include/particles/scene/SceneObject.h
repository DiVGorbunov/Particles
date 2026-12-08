#pragma once

#include "particles/core/Transform.h"
#include "particles/scene/Component.h"

#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace particles {

// Named node of the scene hierarchy with a local transform and a set of components.
// Created and owned by Scene.
class SceneObject
{
public:
    explicit SceneObject(std::string name);
    ~SceneObject();

    SceneObject(const SceneObject&) = delete;
    SceneObject& operator=(const SceneObject&) = delete;

    const std::string& GetName() const { return m_name; }
    void SetName(std::string name) { m_name = std::move(name); }

    // Placement relative to the parent (or to the world for a root object).
    const Transform& GetLocalTransform() const { return m_localTransform; }
    void SetLocalTransform(const Transform& transform) { m_localTransform = transform; }

    // Placement in the world: the parent chain applied to the local transform.
    Transform GetWorldTransform() const;

    // The same placements as matrices (object space -> parent / world space).
    Matrix4x4 GetLocalMatrix() const { return m_localTransform.ToMatrix(); }
    Matrix4x4 GetWorldMatrix() const { return GetWorldTransform().ToMatrix(); }

    SceneObject* GetParent() const { return m_parent; }
    std::span<SceneObject* const> GetChildren() const { return m_children; }

    template <typename T, typename... Args>
    T& AddComponent(Args&&... args)
    {
        auto component = std::make_unique<T>(std::forward<Args>(args)...);
        T& result = *component;
        component->m_owner = this;
        m_components.push_back(std::move(component));
        return result;
    }

    // First component of type T, or nullptr.
    template <typename T>
    T* GetComponent() const
    {
        for (const auto& component : m_components)
        {
            if (auto* typed = dynamic_cast<T*>(component.get()))
            {
                return typed;
            }
        }
        return nullptr;
    }

    std::span<const std::unique_ptr<Component>> GetComponents() const { return m_components; }

    void Update(float deltaTime);

private:
    friend class Scene;

    std::string m_name;
    Transform m_localTransform;
    SceneObject* m_parent = nullptr;
    std::vector<SceneObject*> m_children;
    std::vector<std::unique_ptr<Component>> m_components;
};

} // namespace particles
