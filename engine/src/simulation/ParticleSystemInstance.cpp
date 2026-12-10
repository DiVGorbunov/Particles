#include "particles/simulation/ParticleSystemInstance.h"

#include "particles/core/Log.h"

#include <string>

namespace particles {

namespace {

std::string DescribeModules(const EmitterAsset& emitter)
{
    std::string text;
    const auto append = [&text](const auto& modules) {
        for (const auto& module : modules)
        {
            if (!text.empty())
            {
                text += ", ";
            }
            text += module->GetTypeName();
        }
    };
    append(emitter.spawnModules);
    append(emitter.initializeModules);
    append(emitter.updateModules);
    return text + "; drawn as " + std::string(emitter.renderer->GetTypeName());
}

} // namespace

// ---------------------------------------------------------------------------------------------
// EmitterInstance
// ---------------------------------------------------------------------------------------------

EmitterInstance::EmitterInstance(const EmitterAsset& asset, uint64_t seed)
    : m_asset(&asset)
    , m_seed(seed)
{
    Reset();
}

void EmitterInstance::Reset()
{
    m_particles.SetCapacity(m_asset->maxParticles);
    m_random.Seed(m_seed);
    m_time = 0.0;
}

void EmitterInstance::Update(float deltaTime, const Transform& systemToWorld)
{
    const EmitterAsset& asset = *m_asset;
    ParticleData& particles = m_particles;

    // 1. Age; remove particles whose lifetime is over (the others stay in spawn order).
    for (uint32_t i = 0; i < particles.count; ++i)
    {
        particles.age[i] += deltaTime;
    }
    particles.RemoveExpired();

    // 2. Spawn and initialize.
    const SpawnContext spawnContext = { m_time, m_time + deltaTime };
    m_time = spawnContext.time;

    uint32_t spawnCount = 0;
    for (const auto& module : asset.spawnModules)
    {
        if (module->IsEnabled())
        {
            spawnCount += module->GetSpawnCount(spawnContext);
        }
    }
    // Shapes emit in emitter space, placed inside the system by the emitter's own transform.
    SpawnParticles(spawnCount, spawnContext, systemToWorld * asset.GetLocalTransform());

    // 3. Update modules, in stack order.
    const UpdateContext updateContext = { deltaTime };
    for (const auto& module : asset.updateModules)
    {
        if (module->IsEnabled())
        {
            module->Update(particles, updateContext);
        }
    }

    // 4. Integrate positions once, after all modules have adjusted velocities.
    for (uint32_t i = 0; i < particles.count; ++i)
    {
        particles.position[i] += particles.velocity[i] * deltaTime;
    }
}

void EmitterInstance::SpawnParticles(uint32_t requested, const SpawnContext& context, const Transform& emitterToWorld)
{
    ParticleData& particles = m_particles;
    const uint32_t first = particles.count;
    const uint32_t added = particles.Add(requested);
    if (added == 0)
    {
        return;
    }

    for (uint32_t i = first; i < first + added; ++i)
    {
        particles.seed[i] = m_random.NextUInt();
    }

    for (const auto& module : m_asset->initializeModules)
    {
        if (module->IsEnabled())
        {
            module->Initialize(particles, first, added, context, m_random);
        }
    }

    const bool worldSpace = m_asset->simulationSpace == SimulationSpace::World;
    for (uint32_t i = first; i < first + added; ++i)
    {
        particles.size[i] = particles.startSize[i];
        particles.color[i] = particles.startColor[i];
        // Shapes produce emitter-space values; World-space emitters keep them in world space.
        if (worldSpace)
        {
            particles.position[i] = emitterToWorld.TransformPoint(particles.position[i]);
            particles.velocity[i] = emitterToWorld.TransformVector(particles.velocity[i]);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// ParticleSystemInstance
// ---------------------------------------------------------------------------------------------

ParticleSystemInstance::ParticleSystemInstance(std::shared_ptr<const ParticleSystemAsset> asset, uint64_t seed)
    : m_asset(std::move(asset))
    , m_seed(seed)
{
    Restart();

    for (const auto& emitter : m_asset->emitters)
    {
        LogInfo("Particle system '{}', emitter '{}' (max {} particles): {}", m_asset->name, emitter->name,
                emitter->maxParticles, DescribeModules(*emitter));
    }
}

void ParticleSystemInstance::Restart()
{
    m_emitters.clear();
    m_emitters.reserve(m_asset->emitters.size());
    for (size_t i = 0; i < m_asset->emitters.size(); ++i)
    {
        // Distinct, reproducible sequence per emitter.
        m_emitters.emplace_back(*m_asset->emitters[i], m_seed * 0x9E3779B97F4A7C15ULL + i);
    }
}

void ParticleSystemInstance::Update(float deltaTime, const Transform& systemToWorld)
{
    for (EmitterInstance& emitter : m_emitters)
    {
        emitter.Update(deltaTime, systemToWorld);
    }
}

uint32_t ParticleSystemInstance::GetParticleCount() const
{
    uint32_t count = 0;
    for (const EmitterInstance& emitter : m_emitters)
    {
        count += emitter.GetParticles().count;
    }
    return count;
}

} // namespace particles
