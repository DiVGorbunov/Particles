#pragma once

#include "particles/core/Transform.h"
#include "particles/simulation/EmitterModule.h"
#include "particles/simulation/Parameters.h"
#include "particles/simulation/Renderers.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

namespace particles {

enum class SimulationSpace : uint8_t
{
    Local, // particles move with the system's scene object
    World, // particles stay where they were born when the object moves
};

// Where the particles live and move (see GpuSimulation.h).
enum class SimulationTarget : uint8_t
{
    Cpu, // every renderer type and module
    Gpu, // many more particles; drawn as sprites, not sorted
};

// Description of one emitter: settings, ordered module stacks per stage and the renderer that
// draws its particles. Runtime state lives in EmitterInstance.
class EmitterAsset
{
public:
    std::string name = "Emitter";
    uint32_t maxParticles = 1000;
    SimulationSpace simulationSpace = SimulationSpace::World;
    SimulationTarget simulationTarget = SimulationTarget::Cpu;
    // How the particles are drawn: sprites, ribbons, ... (the emitter's type data). Never null.
    std::unique_ptr<RendererDesc> renderer = std::make_unique<SpriteRendererDesc>();

    // Placement of the emitter inside its particle system, so one system can combine
    // emitters in different spots and directions. Shapes emit around this point along its
    // rotated axes; Local-space particles also stay in this space.
    Float3 offset{};
    Float3 rotationDegrees{}; // Euler angles, applied X, then Y, then Z

    // Emitter space -> particle system space.
    Transform GetLocalTransform() const { return { offset, Quat::FromEulerDegrees(rotationDegrees), 1.0f }; }

    // Each stage runs its modules in list order.
    std::vector<std::unique_ptr<SpawnModule>> spawnModules;
    std::vector<std::unique_ptr<InitializeModule>> initializeModules;
    std::vector<std::unique_ptr<UpdateModule>> updateModules;

    // Emitter settings (name, capacity, simulation space and target, placement). Changing
    // capacity, space or target needs a restart of the instances playing the asset.
    void ReflectSettings(ParameterVisitor& visitor);

    // Gives the emitter a new renderer of type T and returns it for setting parameters.
    template <typename T>
    T& SetRenderer()
    {
        auto created = std::make_unique<T>();
        T& result = *created;
        renderer = std::move(created);
        return result;
    }

    // Switches the renderer to another type, keeping the settings all types share (blend mode,
    // texture). Running instances draw with the new type at once.
    RendererDesc& ChangeRendererType(const RendererType& type);

    // Appends a module to the stack of its stage; returns it, or nullptr for a null module.
    EmitterModule* AddModule(std::unique_ptr<EmitterModule> module);
    // Removes the module from its stack; returns false if it is not in this emitter.
    bool RemoveModule(const EmitterModule* module);

    // Appends a module to the stack of its stage and returns it for setting parameters.
    template <typename T>
    T& AddModule()
    {
        auto module = std::make_unique<T>();
        T& result = *module;
        if constexpr (std::is_base_of_v<SpawnModule, T>)
        {
            spawnModules.push_back(std::move(module));
        }
        else if constexpr (std::is_base_of_v<InitializeModule, T>)
        {
            initializeModules.push_back(std::move(module));
        }
        else
        {
            static_assert(std::is_base_of_v<UpdateModule, T>, "T must be a Spawn, Initialize or Update module");
            updateModules.push_back(std::move(module));
        }
        return result;
    }
};

// Description of a particle effect: a set of emitters simulated and drawn together.
// Shared (read-only) by every ParticleSystemInstance that plays it. Instances must be
// restarted after emitters are added or removed.
class ParticleSystemAsset
{
public:
    std::string name = "Particle System";
    std::vector<std::unique_ptr<EmitterAsset>> emitters;

    EmitterAsset& AddEmitter(std::string emitterName)
    {
        auto& emitter = emitters.emplace_back(std::make_unique<EmitterAsset>());
        emitter->name = std::move(emitterName);
        return *emitter;
    }

    // Instances playing the asset hold references to its emitters: restart them right after.
    bool RemoveEmitter(const EmitterAsset* emitter)
    {
        return std::erase_if(emitters, [emitter](const auto& item) { return item.get() == emitter; }) > 0;
    }
};

} // namespace particles
