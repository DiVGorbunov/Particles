#include "particles/scene/Scene.h"

#include "particles/scene/CameraComponent.h"

namespace particles {

// ---------------------------------------------------------------------------------------------
// SceneObject
// ---------------------------------------------------------------------------------------------

SceneObject::SceneObject(std::string name)
    : m_name(std::move(name))
{
}

SceneObject::~SceneObject() = default;

Transform SceneObject::GetWorldTransform() const
{
    return m_parent != nullptr ? m_parent->GetWorldTransform() * m_localTransform : m_localTransform;
}

void SceneObject::Update(float deltaTime)
{
    for (const auto& component : m_components)
    {
        component->Update(deltaTime);
    }
}

// ---------------------------------------------------------------------------------------------
// Scene
// ---------------------------------------------------------------------------------------------

Scene::Scene() = default;

Scene::~Scene() = default;

SceneObject& Scene::CreateObject(std::string name, SceneObject* parent)
{
    auto& object = m_objects.emplace_back(std::make_unique<SceneObject>(std::move(name)));
    if (parent != nullptr)
    {
        object->m_parent = parent;
        parent->m_children.push_back(object.get());
    }
    return *object;
}

void Scene::Clear()
{
    m_objects.clear();
}

void Scene::Update(float deltaTime)
{
    for (const auto& object : m_objects)
    {
        object->Update(deltaTime);
    }
}

CameraComponent* Scene::FindCamera() const
{
    for (const auto& object : m_objects)
    {
        if (auto* camera = object->GetComponent<CameraComponent>())
        {
            return camera;
        }
    }
    return nullptr;
}

} // namespace particles
