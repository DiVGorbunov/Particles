#pragma once

#include "particles/core/Image.h"
#include "particles/core/Transform.h"
#include "particles/simulation/EmitterModule.h"
#include "particles/simulation/Parameters.h"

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

enum class BlendMode : uint8_t
{
    Additive,   // order-independent, for fire, sparks, glow
    AlphaBlend, // for smoke and dust; drawn in emitter order, not sorted yet
};

enum class SpriteAnimationTiming : uint8_t
{
    FramesPerSecond, // `framesPerSecond` frames per second of particle age
    OverLifetime,    // the whole sequence `cycles` times over each particle's lifetime
};

// Flipbook: the sprite texture is a grid of equally sized frames, read left to right,
// top to bottom, and each particle plays them as it ages.
struct SpriteAnimation
{
    // Frame size in texture pixels; 0 uses the whole texture width / height (a single frame).
    uint32_t frameWidth = 0;
    uint32_t frameHeight = 0;
    // Number of frames to play; 0 = every frame of the grid. Lets a sheet end with empty cells.
    uint32_t frameCount = 0;

    SpriteAnimationTiming timing = SpriteAnimationTiming::FramesPerSecond;
    float framesPerSecond = 30.0f; // FramesPerSecond: playback speed
    bool loop = true;              // FramesPerSecond: wrap around, or hold the last frame
    float cycles = 1.0f;           // OverLifetime: how many times the sequence plays
};

enum class SpriteAlignment : uint8_t
{
    Camera,   // upright on screen
    Velocity, // the sprite's X axis follows the velocity; needed for SizeOverVelocity streaks
};

// Render stage of an emitter: how its particles are drawn.
struct SpriteRendererDesc
{
    BlendMode blendMode = BlendMode::Additive;
    SpriteAlignment alignment = SpriteAlignment::Camera;
    // Sprite texture, multiplied by the particle color; nullptr draws a soft round dot.
    std::shared_ptr<const Image> texture;
    SpriteAnimation animation;

    void Reflect(ParameterVisitor& visitor);
};

// Description of one emitter: settings plus ordered module stacks per stage.
// Runtime state lives in EmitterInstance.
class EmitterAsset
{
public:
    std::string name = "Emitter";
    uint32_t maxParticles = 1000;
    SimulationSpace simulationSpace = SimulationSpace::World;
    SpriteRendererDesc renderer;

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

    // Emitter settings (name, capacity, simulation space, placement). Changing capacity or
    // space needs a restart of the instances playing the asset.
    void ReflectSettings(ParameterVisitor& visitor);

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
