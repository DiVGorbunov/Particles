#include "particles/simulation/ParticleSystemInstance.h"

#include "particles/core/Log.h"

#include <algorithm>
#include <atomic>
#include <bit>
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
    text += "; drawn as " + std::string(emitter.renderer->GetTypeName());
    if (emitter.simulationTarget == SimulationTarget::Gpu)
    {
        text += ", simulated on the GPU";
    }
    return text;
}

// Ids of GPU particle storage, unique across all emitter instances.
uint64_t NewGpuStorageId()
{
    static std::atomic<uint64_t> next = 1;
    return next++;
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
    m_random.Seed(m_seed);
    m_time = 0.0;

    m_gpuMode = m_asset->simulationTarget == SimulationTarget::Gpu;
    m_deaths = {};
    m_freeSlots = {};
    m_gpu = {};
    if (m_gpuMode)
    {
        // Only the newborns of a step pass through ParticleData; it grows as needed.
        m_particles.SetCapacity(0);
        m_gpu.id = NewGpuStorageId();
        m_gpu.capacity = m_asset->maxParticles;
    }
    else
    {
        m_particles.SetCapacity(m_asset->maxParticles);
    }
}

uint32_t EmitterInstance::GetSpawnCount(const SpawnContext& context) const
{
    uint32_t spawnCount = 0;
    for (const auto& module : m_asset->spawnModules)
    {
        if (module->IsEnabled())
        {
            spawnCount += module->GetSpawnCount(context);
        }
    }
    return spawnCount;
}

UpdateContext EmitterInstance::MakeUpdateContext(float deltaTime, const Transform& systemToWorld) const
{
    UpdateContext context;
    context.deltaTime = deltaTime;
    context.time = m_time;
    if (m_asset->simulationSpace == SimulationSpace::World)
    {
        context.emitterToSimulation = systemToWorld * m_asset->GetLocalTransform();
    }
    return context;
}

void EmitterInstance::Update(float deltaTime, const Transform& systemToWorld)
{
    const EmitterAsset& asset = *m_asset;
    // The target changed without a restart: start over in the new mode.
    if (m_gpuMode != (asset.simulationTarget == SimulationTarget::Gpu) ||
        (m_gpuMode && m_gpu.capacity != asset.maxParticles))
    {
        Reset();
    }
    if (m_gpuMode)
    {
        UpdateGpu(deltaTime, systemToWorld);
        return;
    }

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

    // Shapes emit in emitter space, placed inside the system by the emitter's own transform.
    SpawnParticles(GetSpawnCount(spawnContext), spawnContext, systemToWorld * asset.GetLocalTransform());

    // 3. Update modules, in stack order.
    const UpdateContext updateContext = MakeUpdateContext(deltaTime, systemToWorld);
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

void EmitterInstance::UpdateGpu(float deltaTime, const Transform& systemToWorld)
{
    const EmitterAsset& asset = *m_asset;
    const SpawnContext spawnContext = { m_time, m_time + deltaTime };
    m_time = spawnContext.time;

    // 1. Particles whose lifetime is over free their slots; the GPU sees them die in this step.
    while (!m_deaths.empty() && m_deaths.top().first <= m_time)
    {
        m_freeSlots.push(m_deaths.top().second);
        m_deaths.pop();
    }

    // 2. Newborns: Initialize modules set them up in ParticleData, then each takes the lowest
    //    free slot, so the used slots stay packed at the start of the storage.
    const uint32_t freeSlots = m_gpu.capacity - m_gpu.usedSlots + static_cast<uint32_t>(m_freeSlots.size());
    const uint32_t spawnCount = std::min(GetSpawnCount(spawnContext), freeSlots);
    if (m_particles.GetCapacity() < spawnCount)
    {
        m_particles.SetCapacity(std::bit_ceil(spawnCount));
    }
    m_particles.Clear();
    SpawnParticles(spawnCount, spawnContext, systemToWorld * asset.GetLocalTransform());

    m_gpu.spawns.clear();
    for (uint32_t i = 0; i < m_particles.count; ++i)
    {
        const float lifetime = m_particles.lifetime[i];
        if (!(lifetime > 0.0f))
        {
            continue; // dead at birth
        }
        uint32_t slot = 0;
        if (!m_freeSlots.empty())
        {
            slot = m_freeSlots.top();
            m_freeSlots.pop();
        }
        else
        {
            slot = m_gpu.usedSlots++;
        }
        m_deaths.push({ m_time + lifetime, slot });
        m_gpu.spawns.push_back({
            .slot = static_cast<float>(slot),
            .position = m_particles.position[i],
            .velocity = m_particles.velocity[i],
            .rotation = m_particles.rotation[i],
            .lifetime = lifetime,
            .size = m_particles.startSize[i],
            .seed = static_cast<float>(m_particles.seed[i] & 0xFFFFFFu),
            .color = m_particles.startColor[i],
        });
    }

    // 3. The update program for this step.
    const UpdateContext updateContext = MakeUpdateContext(deltaTime, systemToWorld);
    GpuSimulationDesc& simulation = m_gpu.simulation;
    simulation = {};
    for (const auto& module : asset.updateModules)
    {
        if (module->IsEnabled() && !module->AppendToGpuSimulation(simulation, updateContext))
        {
            simulation.unsupportedModules.push_back(module->GetTypeName());
        }
    }

    m_gpu.deltaTime = deltaTime;
    m_gpu.aliveCount = static_cast<uint32_t>(m_deaths.size());
    ++m_gpu.step;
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
        count += emitter.GetParticleCount();
    }
    return count;
}

} // namespace particles
