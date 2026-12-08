#include "particles/scene/ParticleSystemComponent.h"

#include "particles/scene/SceneObject.h"

namespace particles {

ParticleSystemComponent::ParticleSystemComponent(std::shared_ptr<const ParticleSystemAsset> asset, uint64_t seed)
    : m_instance(std::move(asset), seed)
{
}

void ParticleSystemComponent::Update(float deltaTime)
{
    m_instance.Update(deltaTime, GetOwner().GetWorldTransform());
}

} // namespace particles
