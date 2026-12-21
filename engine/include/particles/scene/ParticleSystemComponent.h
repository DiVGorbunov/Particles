#pragma once

#include "particles/scene/Component.h"
#include "particles/simulation/ParticleSystemInstance.h"

#include <cstdint>
#include <memory>

namespace particles {

// Plays a ParticleSystemAsset at its scene object's transform.
class ParticleSystemComponent final : public Component
{
public:
    explicit ParticleSystemComponent(std::shared_ptr<const ParticleSystemAsset> asset, uint64_t seed = 1);

    void Update(float deltaTime) override;
    void Restart() { m_instance.Restart(); }
    // Plays another asset from its start, with the same seed.
    void SetAsset(std::shared_ptr<const ParticleSystemAsset> asset);

    const ParticleSystemInstance& GetInstance() const { return m_instance; }

private:
    ParticleSystemInstance m_instance;
};

} // namespace particles
