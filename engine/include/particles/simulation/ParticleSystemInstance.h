#pragma once

#include "particles/core/Random.h"
#include "particles/core/Transform.h"
#include "particles/simulation/ParticleData.h"
#include "particles/simulation/ParticleSystemAsset.h"

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace particles {

// Runtime state of one emitter: its particles, time and random sequence.
class EmitterInstance
{
public:
    EmitterInstance(const EmitterAsset& asset, uint64_t seed);

    // One simulation step. `systemToWorld` places World-space spawns.
    void Update(float deltaTime, const Transform& systemToWorld);

    // Back to time 0 with the original seed: replays exactly the same particles.
    void Reset();

    const EmitterAsset& GetAsset() const { return *m_asset; }
    const ParticleData& GetParticles() const { return m_particles; }
    double GetTime() const { return m_time; }

private:
    void SpawnParticles(uint32_t requested, const SpawnContext& context, const Transform& emitterToWorld);

    const EmitterAsset* m_asset = nullptr; // owned by the ParticleSystemAsset
    ParticleData m_particles;
    Random m_random;
    uint64_t m_seed = 0;
    double m_time = 0.0;
};

// A playing particle effect: one EmitterInstance per emitter of the asset.
class ParticleSystemInstance
{
public:
    explicit ParticleSystemInstance(std::shared_ptr<const ParticleSystemAsset> asset, uint64_t seed = 1);

    void Update(float deltaTime, const Transform& systemToWorld);

    // Rebuilds the emitters from the asset and starts from time 0.
    void Restart();

    const ParticleSystemAsset& GetAsset() const { return *m_asset; }
    std::span<const EmitterInstance> GetEmitters() const { return m_emitters; }
    uint32_t GetParticleCount() const;

private:
    std::shared_ptr<const ParticleSystemAsset> m_asset;
    std::vector<EmitterInstance> m_emitters;
    uint64_t m_seed = 0;
};

} // namespace particles
