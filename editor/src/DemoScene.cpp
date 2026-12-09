#include "DemoScene.h"

#include "ImageLoader.h"

#include <particles/scene/ParticleSystemComponent.h>
#include <particles/scene/Scene.h>
#include <particles/simulation/Modules.h>
#include <particles/simulation/ParticleSystemAsset.h>

#include <memory>

using namespace particles;

namespace {

// A fountain of round sparks: continuous spawn from a cone, gravity, color and size over life.
std::shared_ptr<ParticleSystemAsset> CreateSparksAsset()
{
    auto asset = std::make_shared<ParticleSystemAsset>();
    asset->name = "Sparks";

    EmitterAsset& sparks = asset->AddEmitter("Sparks");
    sparks.maxParticles = 2000;
    sparks.simulationSpace = SimulationSpace::World;
    sparks.renderer.blendMode = BlendMode::Additive;

    sparks.AddModule<SpawnRateModule>().rate = 450.0f;

    auto& cone = sparks.AddModule<ConeShapeModule>();
    cone.angleDegrees = 30.0f;
    cone.radius = 0.02f;
    cone.speed = { 1.3f, 2.0f };

    sparks.AddModule<InitLifetimeModule>().lifetime = { 1.6f, 2.4f };
    sparks.AddModule<InitSizeModule>().size = { 0.06f, 0.08f };

    sparks.AddModule<GravityModule>().acceleration = { 0.0f, -1.6f, 0.0f };
    sparks.AddModule<SizeOverLifeModule>().curve = { { 0.0f, 1.0f }, { 1.0f, 0.3f } };
    sparks.AddModule<ColorOverLifeModule>().gradient = {
        { 0.0f, { 1.0f, 0.62f, 0.22f, 1.0f } },
        { 0.5f, { 1.0f, 0.4f, 0.35f, 0.8f } },
        { 1.0f, { 0.35f, 0.3f, 1.0f, 0.0f } },
    };
    return asset;
}

// Fast, thin streaks stretched along their flight: hot sparks shooting out of a cone.
std::shared_ptr<ParticleSystemAsset> CreateStreaksAsset()
{
    auto asset = std::make_shared<ParticleSystemAsset>();
    asset->name = "Streaks";

    EmitterAsset& streaks = asset->AddEmitter("Streaks");
    streaks.maxParticles = 1000;
    streaks.simulationSpace = SimulationSpace::World;
    streaks.renderer.blendMode = BlendMode::Additive;
    streaks.renderer.alignment = SpriteAlignment::Velocity; // the streaks follow their flight

    streaks.AddModule<SpawnRateModule>().rate = 120.0f;

    auto& streakCone = streaks.AddModule<ConeShapeModule>();
    streakCone.angleDegrees = 35.0f;
    streakCone.radius = 0.02f;
    streakCone.speed = { 2.5f, 4.0f };

    streaks.AddModule<InitLifetimeModule>().lifetime = { 0.6f, 1.1f };
    streaks.AddModule<InitSizeModule>().size = { 0.012f, 0.02f };

    streaks.AddModule<GravityModule>().acceleration = { 0.0f, -4.0f, 0.0f };
    streaks.AddModule<DragModule>().drag = 0.8f;
    streaks.AddModule<SizeOverLifeModule>().curve = { { 0.0f, 1.0f }, { 1.0f, 0.6f } };
    streaks.AddModule<ColorOverLifeModule>().gradient = {
        { 0.0f, { 1.0f, 0.95f, 0.7f, 1.0f } },
        { 0.6f, { 1.0f, 0.6f, 0.2f, 1.0f } },
        { 1.0f, { 1.0f, 0.3f, 0.1f, 0.0f } },
    };
    // Last: it reads the size and velocity the modules above produce.
    auto& stretch = streaks.AddModule<SizeOverVelocityModule>();
    stretch.lengthPerSpeed = 0.06f;
    stretch.maxStretch = 12.0f;
    return asset;
}

// Periodic bursts from a sphere surface, slowed down by drag.
std::shared_ptr<ParticleSystemAsset> CreateBurstAsset()
{
    auto asset = std::make_shared<ParticleSystemAsset>();
    asset->name = "Burst";

    EmitterAsset& pop = asset->AddEmitter("Pop");
    pop.maxParticles = 600;
    pop.simulationSpace = SimulationSpace::World;
    pop.renderer.blendMode = BlendMode::AlphaBlend;

    auto& burst = pop.AddModule<SpawnBurstModule>();
    burst.time = 0.5f;
    burst.count = 150;
    burst.interval = 1.5f;

    auto& sphere = pop.AddModule<SphereShapeModule>();
    sphere.radius = 0.02f;
    sphere.surfaceOnly = true;
    sphere.speed = { 0.4f, 0.9f };

    pop.AddModule<InitLifetimeModule>().lifetime = { 0.9f, 1.3f };
    pop.AddModule<InitSizeModule>().size = { 0.03f, 0.05f };
    auto& color = pop.AddModule<InitColorModule>();
    color.colorA = { 0.55f, 0.85f, 1.0f, 1.0f };
    color.colorB = { 0.9f, 0.6f, 1.0f, 1.0f };

    pop.AddModule<DragModule>().drag = 2.0f;
    pop.AddModule<GravityModule>().acceleration = { 0.0f, -0.3f, 0.0f };
    pop.AddModule<SizeOverLifeModule>().curve = { { 0.0f, 1.0f }, { 1.0f, 0.5f } };
    pop.AddModule<ColorOverLifeModule>().gradient = {
        { 0.0f, { 1.0f, 1.0f, 1.0f, 1.0f } },
        { 0.7f, { 1.0f, 1.0f, 1.0f, 0.8f } },
        { 1.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
    };
    return asset;
}

// Slowly drifting bursts drawn with an 8x8 flipbook texture (128 px frames), each played
// once at 32 frames per second: the 64 frames last exactly the particle's 2 s lifetime.
std::shared_ptr<ParticleSystemAsset> CreateFlipbookAsset()
{
    auto asset = std::make_shared<ParticleSystemAsset>();
    asset->name = "Flipbook";

    EmitterAsset& bursts = asset->AddEmitter("Teal Bursts");
    bursts.maxParticles = 16;
    bursts.simulationSpace = SimulationSpace::World;
    bursts.renderer.blendMode = BlendMode::Additive; // the texture's black background adds nothing
    bursts.renderer.texture = LoadImage(QStringLiteral(":/textures/teal_burst_8x8.jpg"));

    SpriteAnimation& animation = bursts.renderer.animation;
    animation.frameWidth = 128;
    animation.frameHeight = 128;
    animation.timing = SpriteAnimationTiming::FramesPerSecond;
    animation.framesPerSecond = 32.0f;
    animation.loop = false;

    bursts.AddModule<SpawnRateModule>().rate = 2.5f;

    auto& sphere = bursts.AddModule<SphereShapeModule>();
    sphere.radius = 0.4f;
    sphere.speed = { 0.05f, 0.15f };

    bursts.AddModule<InitLifetimeModule>().lifetime = 2.0f;
    bursts.AddModule<InitSizeModule>().size = { 0.7f, 1.0f };
    return asset;
}

} // namespace

std::vector<EditableParticleSystem> CreateDemoScene(Scene& scene)
{
    std::vector<EditableParticleSystem> systems;
    // Objects are created without rotation, so the editor's Euler angles start at zero.
    const auto add = [&](SceneObject& object, std::shared_ptr<ParticleSystemAsset> asset, uint64_t seed) {
        EditableParticleSystem& system = systems.emplace_back();
        system.object = &object;
        system.component = &object.AddComponent<ParticleSystemComponent>(asset, seed);
        system.asset = std::move(asset);
        system.name = object.GetName();
        system.position = object.GetLocalTransform().position;
    };

    // One effect per system, in a row along X on the reference grid, so each can be looked at
    // and edited on its own.
    const auto place = [&](const char* name, const Float3& position, std::shared_ptr<ParticleSystemAsset> asset,
                           uint64_t seed) {
        SceneObject& object = scene.CreateObject(name);
        object.SetLocalTransform({ .position = position });
        add(object, std::move(asset), seed);
    };
    place("Sparks", { -3.75f, 0.0f, 0.0f }, CreateSparksAsset(), 1);
    place("Streaks", { -1.25f, 0.0f, 0.0f }, CreateStreaksAsset(), 2);
    place("Burst", { 1.25f, 1.25f, 0.0f }, CreateBurstAsset(), 3);
    place("Flipbook", { 3.75f, 1.0f, 0.0f }, CreateFlipbookAsset(), 4);
    return systems;
}
