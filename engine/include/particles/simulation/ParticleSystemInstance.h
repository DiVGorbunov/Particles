#pragma once

#include "particles/core/Random.h"
#include "particles/core/Transform.h"
#include "particles/simulation/GpuSimulation.h"
#include "particles/simulation/ParticleData.h"
#include "particles/simulation/ParticleSystemAsset.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <queue>
#include <span>
#include <utility>
#include <vector>

namespace particles {

// Runtime state of one emitter: its particles, time and random sequence.
//
// A CPU emitter keeps its particles in ParticleData. A GPU emitter's particles live on the GPU
// (see GpuSimulation.h): it keeps the slots and death times of its particles, and each step
// leaves the newborns and the update program in GetGpuState() for the renderer.
class EmitterInstance
{
public:
    EmitterInstance(const EmitterAsset& asset, uint64_t seed);

    // One simulation step. `systemToWorld` places World-space spawns.
    void Update(float deltaTime, const Transform& systemToWorld);

    // Back to time 0 with the original seed: replays exactly the same particles.
    void Reset();

    const EmitterAsset& GetAsset() const { return *m_asset; }
    // CPU emitters: the live particles. GPU emitters: the particles born in the last step.
    const ParticleData& GetParticles() const { return m_particles; }
    double GetTime() const { return m_time; }

    bool IsGpu() const { return m_gpuMode; }
    // GPU emitters only; null for CPU emitters.
    const GpuEmitterState* GetGpuState() const { return m_gpuMode ? &m_gpu : nullptr; }
    uint32_t GetParticleCount() const { return m_gpuMode ? m_gpu.aliveCount : m_particles.count; }

private:
    using DeathTime = std::pair<double, uint32_t>; // emitter time, slot

    void UpdateGpu(float deltaTime, const Transform& systemToWorld);
    void SpawnParticles(uint32_t requested, const SpawnContext& context, const Transform& emitterToWorld);
    uint32_t GetSpawnCount(const SpawnContext& context) const;
    UpdateContext MakeUpdateContext(float deltaTime, const Transform& systemToWorld) const;

    const EmitterAsset* m_asset = nullptr; // owned by the ParticleSystemAsset
    ParticleData m_particles;
    Random m_random;
    uint64_t m_seed = 0;
    double m_time = 0.0;

    // GPU emitters.
    bool m_gpuMode = false;
    GpuEmitterState m_gpu;
    std::priority_queue<DeathTime, std::vector<DeathTime>, std::greater<>> m_deaths; // live particles
    std::priority_queue<uint32_t, std::vector<uint32_t>, std::greater<>> m_freeSlots; // below usedSlots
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
    uint64_t GetSeed() const { return m_seed; }

private:
    std::shared_ptr<const ParticleSystemAsset> m_asset;
    std::vector<EmitterInstance> m_emitters;
    uint64_t m_seed = 0;
};

} // namespace particles
