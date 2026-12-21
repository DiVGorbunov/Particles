#include "particles/scene/ParticleSystemComponent.h"

#include "particles/scene/SceneObject.h"

namespace particles {

ParticleSystemComponent::ParticleSystemComponent(std::shared_ptr<const ParticleSystemAsset> asset, uint64_t seed)
    : m_instance(std::move(asset), seed)
{
}

void ParticleSystemComponent::SetAsset(std::shared_ptr<const ParticleSystemAsset> asset)
{
    m_instance = ParticleSystemInstance(std::move(asset), m_instance.GetSeed());
}

void ParticleSystemComponent::Update(float deltaTime)
{
    m_instance.Update(deltaTime, GetOwner().GetWorldTransform());
}

} // namespace particles
