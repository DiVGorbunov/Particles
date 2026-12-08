#include "DemoScene.h"

#include <particles/scene/ParticleSystemComponent.h>
#include <particles/scene/Scene.h>
#include <particles/simulation/Modules.h>
#include <particles/simulation/ParticleSystemAsset.h>

#include <memory>

using namespace particles;

namespace {

// A fountain of sparks: continuous spawn from a cone, gravity, color and size over life.
std::shared_ptr<ParticleSystemAsset> CreateFountainAsset()
{
    auto asset = std::make_shared<ParticleSystemAsset>();
    asset->name = "Fountain";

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

} // namespace

void CreateDemoScene(Scene& scene)
{
    SceneObject& fountain = scene.CreateObject("Fountain");
    fountain.SetLocalTransform({ .position = { 0.0f, -0.85f, 0.0f } });
    fountain.AddComponent<ParticleSystemComponent>(CreateFountainAsset(), 1);

    // A child object: its world position follows the fountain.
    SceneObject& burst = scene.CreateObject("Burst", &fountain);
    burst.SetLocalTransform({ .position = { 0.0f, 1.25f, 0.0f } });
    burst.AddComponent<ParticleSystemComponent>(CreateBurstAsset(), 2);
}
