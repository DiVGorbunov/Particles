#pragma once

#include "particles/core/Transform.h"

#include <cstdint>
#include <string_view>

namespace particles {

class ParameterVisitor;
class Random;
struct GpuSimulationDesc;
struct ParticleData;

// The stage of the emitter a module runs in.
enum class ModuleStage : uint8_t
{
    Spawn,
    Initialize,
    Update,
};

// Emitter time before and after the current simulation step, in seconds. Particles spawned in
// the step are born during [previousTime, time).
struct SpawnContext
{
    double previousTime = 0.0;
    double time = 0.0;
};

struct UpdateContext
{
    float deltaTime = 0.0f;
    double time = 0.0; // emitter time at the end of the step
    // Emitter space -> the space particles live in: the emitter's world placement for World
    // simulation space, identity for Local. Modules that place something in the emitter
    // (a vector field) use it.
    Transform emitterToSimulation;
};

// Base of all emitter modules. A module holds parameters only (public fields, edited by
// the editor) and no per-instance state, so one asset can drive many running instances.
// Modules work on whole particle ranges, not on single particles.
class EmitterModule
{
public:
    virtual ~EmitterModule() = default;

    virtual std::string_view GetTypeName() const = 0;
    virtual ModuleStage GetStage() const = 0;

    // Reports every editable parameter to `visitor` (see ParameterVisitor).
    virtual void Reflect(ParameterVisitor& visitor) = 0;

    bool IsEnabled() const { return m_enabled; }
    void SetEnabled(bool enabled) { m_enabled = enabled; }

protected:
    // Concrete modules are plain parameter sets and may be copied as their own type; through
    // the base it would slice, so the base allows it only to derived classes.
    EmitterModule() = default;
    EmitterModule(const EmitterModule&) = default;
    EmitterModule& operator=(const EmitterModule&) = default;

private:
    bool m_enabled = true;
};

// Spawn stage: how many particles are born during a step.
class SpawnModule : public EmitterModule
{
public:
    ModuleStage GetStage() const final { return ModuleStage::Spawn; }

    // Number of particles to spawn during [previousTime, time).
    virtual uint32_t GetSpawnCount(const SpawnContext& context) const = 0;
};

// Initialize stage: initial attributes of newly spawned particles, in emitter space.
class InitializeModule : public EmitterModule
{
public:
    ModuleStage GetStage() const final { return ModuleStage::Initialize; }

    // Sets attributes of particles [first, first + count), born during the step in `context`.
    virtual void Initialize(ParticleData& particles, uint32_t first, uint32_t count, const SpawnContext& context,
                            Random& random) const = 0;
};

// Update stage: runs every step for all alive particles. Modules change velocity and the
// current attributes; the emitter integrates positions once after all of them.
class UpdateModule : public EmitterModule
{
public:
    ModuleStage GetStage() const final { return ModuleStage::Update; }

    virtual void Update(ParticleData& particles, const UpdateContext& context) const = 0;

    // GPU emitters: adds what this module does to the GPU simulation of the step and returns
    // true, or returns false if the GPU cannot run it (then it has no effect there).
    virtual bool AppendToGpuSimulation(GpuSimulationDesc& /*desc*/, const UpdateContext& /*context*/) const
    {
        return false;
    }
};

} // namespace particles
