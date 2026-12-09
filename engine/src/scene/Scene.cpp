#include "particles/scene/Scene.h"

#include "particles/scene/CameraComponent.h"

#include <algorithm>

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

void Scene::DestroyObject(SceneObject& object)
{
    if (object.m_parent != nullptr)
    {
        std::erase(object.m_parent->m_children, &object);
    }

    // The object and its whole subtree.
    std::vector<const SceneObject*> doomed = { &object };
    for (size_t i = 0; i < doomed.size(); ++i)
    {
        doomed.insert(doomed.end(), doomed[i]->m_children.begin(), doomed[i]->m_children.end());
    }
    std::erase_if(m_objects, [&doomed](const auto& item) { return std::ranges::find(doomed, item.get()) != doomed.end(); });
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
