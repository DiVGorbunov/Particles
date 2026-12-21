#include "DemoScene.h"

#include "ImageLoader.h"
#include "MeshLoader.h"

#include <particles/scene/MeshComponent.h>
#include <particles/scene/ParticleSystemComponent.h>
#include <particles/scene/Scene.h>
#include <particles/simulation/Modules.h>
#include <particles/simulation/ParticleSystemAsset.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <memory>
#include <string>

using namespace particles;

namespace {

// A distortion map for heat haze (see BlendMode::Distortion): smooth, wavy offsets made of a few
// interfering sine waves, fading out towards the edge of the inscribed circle. Made in memory,
// so it is saved into exported systems as raw pixels.
std::shared_ptr<const Image> CreateHeatHazeImage()
{
    constexpr uint32_t kSize = 128;
    constexpr float kTau = 2.0f * kPi;
    auto image = std::make_shared<Image>();
    image->name = "Heat haze (generated)";
    image->width = kSize;
    image->height = kSize;
    image->pixels.resize(kSize * kSize * 4);
    for (uint32_t y = 0; y < kSize; ++y)
    {
        for (uint32_t x = 0; x < kSize; ++x)
        {
            const float u = (static_cast<float>(x) + 0.5f) / kSize;
            const float v = (static_cast<float>(y) + 0.5f) / kSize;
            const float r = std::sqrt((u * 2.0f - 1.0f) * (u * 2.0f - 1.0f) + (v * 2.0f - 1.0f) * (v * 2.0f - 1.0f));
            const float edge = std::clamp((1.0f - r) / 0.6f, 0.0f, 1.0f);
            const float fade = edge * edge * (3.0f - 2.0f * edge);
            const float dx = 0.6f * std::sin(u * kTau * 3.0f + 1.5f * std::sin(v * kTau * 2.0f)) +
                             0.4f * std::sin((u + v) * kTau * 5.0f + 1.3f);
            const float dy = 0.6f * std::sin(v * kTau * 3.0f + 1.5f * std::sin(u * kTau * 2.0f + 0.7f)) +
                             0.4f * std::sin((u - v) * kTau * 4.0f + 2.1f);
            uint8_t* pixel = &image->pixels[(y * kSize + x) * 4];
            pixel[0] = static_cast<uint8_t>(std::lround(128.0f + 127.0f * std::clamp(dx, -1.0f, 1.0f)));
            pixel[1] = static_cast<uint8_t>(std::lround(128.0f + 127.0f * std::clamp(dy, -1.0f, 1.0f)));
            pixel[2] = 128;
            pixel[3] = static_cast<uint8_t>(std::lround(255.0f * fade));
        }
    }
    return image;
}

// The ground's texture: square stone slabs, four by four (the texture spans 4 units, so a slab
// is one unit, like the grid's major cells), each a slightly different tone, with grainy noise
// and dark joints between them. sRGB, made in memory.
constexpr float kGroundTextureSize = 4.0f;

std::shared_ptr<const Image> CreateGroundImage()
{
    constexpr uint32_t kSize = 1024;
    constexpr uint32_t kSlab = kSize / 4;
    const auto hash = [](uint32_t x, uint32_t y, uint32_t seed) {
        uint32_t h = x * 0x8DA6B343u ^ y * 0xD8163841u ^ seed * 0xCB1AB31Fu;
        h ^= h >> 13;
        h *= 0x5BD1E995u;
        h ^= h >> 15;
        return static_cast<float>(h & 0xFFFFu) / 65535.0f;
    };
    // Smooth value noise with a period of `cells` cells over the texture, so it tiles.
    const auto noise = [&](float u, float v, uint32_t cells, uint32_t seed) {
        const float x = u * static_cast<float>(cells);
        const float y = v * static_cast<float>(cells);
        const auto x0 = static_cast<uint32_t>(x);
        const auto y0 = static_cast<uint32_t>(y);
        const float fx = x - static_cast<float>(x0);
        const float fy = y - static_cast<float>(y0);
        const float sx = fx * fx * (3.0f - 2.0f * fx);
        const float sy = fy * fy * (3.0f - 2.0f * fy);
        const auto at = [&](uint32_t cx, uint32_t cy) { return hash(cx % cells, cy % cells, seed); };
        const float top = at(x0, y0) + (at(x0 + 1, y0) - at(x0, y0)) * sx;
        const float bottom = at(x0, y0 + 1) + (at(x0 + 1, y0 + 1) - at(x0, y0 + 1)) * sx;
        return top + (bottom - top) * sy;
    };

    auto image = std::make_shared<Image>();
    image->name = "Ground (generated)";
    image->width = kSize;
    image->height = kSize;
    image->pixels.resize(kSize * kSize * 4);
    for (uint32_t y = 0; y < kSize; ++y)
    {
        for (uint32_t x = 0; x < kSize; ++x)
        {
            const float u = (static_cast<float>(x) + 0.5f) / kSize;
            const float v = (static_cast<float>(y) + 0.5f) / kSize;
            const float slabTone = 0.92f + 0.16f * hash(x / kSlab, y / kSlab, 3);
            const float grain = 0.5f * noise(u, v, 128, 1) + 0.3f * noise(u, v, 32, 2) + 0.2f * noise(u, v, 8, 5);
            // Distance to the nearest joint, in texels; joints are rounded off a little.
            const float jointX = static_cast<float>(std::min(x % kSlab, kSlab - 1 - x % kSlab));
            const float jointY = static_cast<float>(std::min(y % kSlab, kSlab - 1 - y % kSlab));
            const float joint = std::clamp((std::min(jointX, jointY) - 1.5f) / 4.0f, 0.0f, 1.0f);
            const float shade = slabTone * (0.75f + 0.5f * grain) * (0.35f + 0.65f * joint);
            uint8_t* pixel = &image->pixels[(y * kSize + x) * 4];
            pixel[0] = static_cast<uint8_t>(std::clamp(shade * 0.40f, 0.0f, 1.0f) * 255.0f + 0.5f);
            pixel[1] = static_cast<uint8_t>(std::clamp(shade * 0.39f, 0.0f, 1.0f) * 255.0f + 0.5f);
            pixel[2] = static_cast<uint8_t>(std::clamp(shade * 0.38f, 0.0f, 1.0f) * 255.0f + 0.5f);
            pixel[3] = 255;
        }
    }
    return image;
}

// A flat square of ground centred on the origin, `size` units across, facing up, textured
// with CreateGroundImage every kGroundTextureSize units.
std::shared_ptr<const Mesh> CreateGroundMesh(float size)
{
    auto mesh = std::make_shared<Mesh>();
    mesh->name = "Ground";
    mesh->albedo = CreateGroundImage();
    const float half = size * 0.5f;
    const float repeats = size / kGroundTextureSize;
    constexpr Float3 up = { 0.0f, 1.0f, 0.0f };
    mesh->vertices = {
        { { -half, 0.0f, half }, 0.0f, repeats, up },
        { { half, 0.0f, half }, repeats, repeats, up },
        { { half, 0.0f, -half }, repeats, 0.0f, up },
        { { -half, 0.0f, -half }, 0.0f, 0.0f, up },
    };
    mesh->indices = { 0, 1, 2, 0, 2, 3 }; // counter-clockwise seen from above
    return mesh;
}

// A light that flashes as a blast goes off: one particle per burst carrying a point light
// (Light module) that fades with it. Its sprite is drawn with intensity 0, so only the light shows.
void AddFlash(ParticleSystemAsset& asset, float time, float interval, float radius, float intensity,
              const Color& color)
{
    EmitterAsset& flash = asset.AddEmitter("Flash");
    flash.maxParticles = 4;
    flash.simulationSpace = SimulationSpace::World;
    flash.SetRenderer<SpriteRendererDesc>().intensity = 0.0f;
    auto& burst = flash.AddModule<SpawnBurstModule>();
    burst.time = time;
    burst.count = 1;
    burst.interval = interval;
    flash.AddModule<SphereShapeModule>().speed = 0.0f;
    flash.AddModule<InitLifetimeModule>().lifetime = 0.9f;
    flash.AddModule<InitSizeModule>().size = 1.0f;
    auto& tint = flash.AddModule<InitColorModule>();
    tint.colorA = color;
    tint.colorB = color;
    flash.AddModule<ColorOverLifeModule>().gradient = {
        { 0.0f, { 1.0f, 1.0f, 1.0f, 1.0f } },
        { 0.25f, { 1.0f, 0.8f, 0.6f, 0.6f } },
        { 1.0f, { 1.0f, 0.5f, 0.3f, 0.0f } },
    };
    auto& light = flash.AddModule<LightModule>();
    light.radiusScale = radius;
    light.intensity = intensity;
    light.maxLights = 1;
}

// An expanding ring that bends what is behind it (the default distortion sprite) as a blast
// goes off: one particle per burst, growing fast and fading out.
void AddShockwave(ParticleSystemAsset& asset, float time, float interval, float size, float strength)
{
    EmitterAsset& wave = asset.AddEmitter("Shockwave");
    wave.maxParticles = 4;
    wave.simulationSpace = SimulationSpace::World;
    auto& sprite = wave.SetRenderer<SpriteRendererDesc>();
    sprite.blendMode = BlendMode::Distortion;
    sprite.distortionStrength = strength;
    sprite.softFadeDistance = 0.3f;
    auto& burst = wave.AddModule<SpawnBurstModule>();
    burst.time = time;
    burst.count = 1;
    burst.interval = interval;
    auto& center = wave.AddModule<SphereShapeModule>();
    center.radius = 0.0f;
    center.speed = 0.0f;
    wave.AddModule<InitLifetimeModule>().lifetime = 0.7f;
    wave.AddModule<InitSizeModule>().size = size;
    wave.AddModule<SizeOverLifeModule>().curve = { { 0.0f, 0.15f }, { 0.4f, 0.75f }, { 1.0f, 1.0f } };
    wave.AddModule<ColorOverLifeModule>().gradient = {
        { 0.0f, { 1.0f, 1.0f, 1.0f, 1.0f } },
        { 0.5f, { 1.0f, 1.0f, 1.0f, 0.6f } },
        { 1.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
    };
}

// A fountain of round sparks: continuous spawn from a cone, gravity, color and size over life.
std::shared_ptr<ParticleSystemAsset> CreateSparksAsset()
{
    auto asset = std::make_shared<ParticleSystemAsset>();
    asset->name = "Sparks";

    EmitterAsset& sparks = asset->AddEmitter("Sparks");
    sparks.maxParticles = 2000;
    sparks.simulationSpace = SimulationSpace::World;
    auto& sparkSprites = sparks.SetRenderer<SpriteRendererDesc>();
    sparkSprites.blendMode = BlendMode::Additive;
    sparkSprites.intensity = 3.0f; // brighter than white: the sparks glow (bloom)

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
    // A few of the sparks light the ground around them as they fall.
    auto& light = sparks.AddModule<LightModule>();
    light.intensity = 1.0f;
    light.radiusScale = 18.0f;
    light.maxLights = 8;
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
    auto& streakSprites = streaks.SetRenderer<SpriteRendererDesc>();
    streakSprites.blendMode = BlendMode::Additive;
    streakSprites.alignment = SpriteAlignment::Velocity; // the streaks follow their flight
    streakSprites.intensity = 4.0f;

    streaks.AddModule<SpawnRateModule>().rate = 500.0f;

    auto& streakCone = streaks.AddModule<ConeShapeModule>();
    streakCone.angleDegrees = 35.0f;
    streakCone.radius = 0.02f;
    streakCone.speed = { 2.5f, 4.0f };

    streaks.AddModule<InitLifetimeModule>().lifetime = { 0.6f, 1.1f };
    streaks.AddModule<InitSizeModule>().size = { 0.037f, 0.04f };

    streaks.AddModule<GravityModule>().acceleration = { 0.0f, -4.0f, 0.0f };
    streaks.AddModule<DragModule>().drag = 0.8f;
    streaks.AddModule<SizeOverLifeModule>().curve = { { 0.0f, 1.0f }, { 1.0f, 0.6f } };
    streaks.AddModule<ColorOverLifeModule>().gradient = {
        { 0.0f, { 1.0f, 0.95f, 0.7f, 1.0f } },
        { 0.6f, { 1.0f, 0.6f, 0.2f, 1.0f } },
        { 1.0f, { 1.0f, 0.3f, 0.1f, 0.0f } },
    };
    // Some of the streaks light the floor under the fountain.
    auto& light = streaks.AddModule<LightModule>();
    light.intensity = 4.0f;
    light.radiusScale = 45.0f;
    light.maxLights = 6;
    // Last: it reads the size and velocity the modules above produce.
    auto& stretch = streaks.AddModule<SizeOverVelocityModule>();
    stretch.lengthPerSpeed = 0.076f;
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
    pop.SetRenderer<SpriteRendererDesc>().blendMode = BlendMode::AlphaBlend;

    auto& burst = pop.AddModule<SpawnBurstModule>();
    burst.time = 0.5f;
    burst.count = 300;
    burst.interval = 1.5f;

    auto& sphere = pop.AddModule<SphereShapeModule>();
    sphere.radius = 0.55f;
    sphere.surfaceOnly = true;
    sphere.speed = { 0.4f, 0.9f };

    pop.AddModule<InitLifetimeModule>().lifetime = { 0.9f, 1.3f };
    pop.AddModule<InitSizeModule>().size = { 0.14f, 0.255f };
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
    auto& burstSprites = bursts.SetRenderer<SpriteRendererDesc>();
    burstSprites.blendMode = BlendMode::Additive; // the texture's black background adds nothing
    burstSprites.texture = LoadImage(QStringLiteral(":/textures/teal_burst_8x8.jpg"));
    burstSprites.intensity = 2.0f;

    SpriteAnimation& animation = burstSprites.animation;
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
    // The flipbook brightens and dies out by itself; this does the same for the light.
    bursts.AddModule<ColorOverLifeModule>().gradient = {
        { 0.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
        { 0.1f, { 1.0f, 1.0f, 1.0f, 1.0f } },
        { 0.6f, { 1.0f, 1.0f, 1.0f, 1.0f } },
        { 1.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
    };
    auto& light = bursts.AddModule<LightModule>();
    light.color = { 0.25f, 1.0f, 0.9f, 1.0f }; // the texture's teal
    light.intensity = 2.0f;
    light.radiusScale = 3.5f;
    light.maxLights = 5;
    return asset;
}

// A column of rising smoke: alpha-blended puffs drawn with a 5x5 flipbook (256 px frames)
// played once over each puff's life, turned to random angles and slowly spinning both ways.
std::shared_ptr<ParticleSystemAsset> CreateSmokeAsset()
{
    auto asset = std::make_shared<ParticleSystemAsset>();
    asset->name = "Smoke";

    EmitterAsset& smoke = asset->AddEmitter("Smoke");
    smoke.maxParticles = 64;
    smoke.simulationSpace = SimulationSpace::World;
    auto& smokeSprites = smoke.SetRenderer<SpriteRendererDesc>();
    smokeSprites.blendMode = BlendMode::AlphaBlend;
    smokeSprites.texture = LoadImage(QStringLiteral(":/textures/smoke_5x5.png"));
    smokeSprites.softFadeDistance = 0.4f; // no hard edges where the puffs cut into geometry
    // Lit by the sun and the sky (and the lights nearby), and casting soft shadows on the
    // ground and on itself.
    smokeSprites.lit = true;
    smokeSprites.intensity = 1.4f;

    SpriteAnimation& animation = smokeSprites.animation;
    animation.frameWidth = 256;
    animation.frameHeight = 256;
    animation.timing = SpriteAnimationTiming::OverLifetime;
    animation.cycles = 1.0f;

    smoke.AddModule<SpawnRateModule>().rate = 5.0f;

    auto& cone = smoke.AddModule<ConeShapeModule>();
    cone.angleDegrees = 15.0f;
    cone.radius = 0.2f;
    cone.speed = { 0.6f, 0.9f };

    smoke.AddModule<InitLifetimeModule>().lifetime = { 4.0f, 5.0f };
    smoke.AddModule<InitSizeModule>().size = { 0.7f, 1.0f };
    smoke.AddModule<InitRotationModule>().angleDegrees = { 0.0f, 360.0f };
    auto& color = smoke.AddModule<InitColorModule>();
    color.colorA = { 0.72f, 0.72f, 0.74f, 1.0f };
    color.colorB = { 0.9f, 0.9f, 0.9f, 1.0f };

    // Buoyancy against drag: the puffs settle to a steady rise of about 0.6 units/s.
    smoke.AddModule<GravityModule>().acceleration = { 0.0f, 0.2f, 0.0f };
    smoke.AddModule<DragModule>().drag = 0.35f;
    smoke.AddModule<SizeOverLifeModule>().curve = { { 0.0f, 0.5f }, { 0.35f, 1.1f }, { 1.0f, 2.0f } };
    // Fade in quickly; the flipbook itself thins the puff out at the end.
    smoke.AddModule<ColorOverLifeModule>().gradient = {
        { 0.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
        { 0.12f, { 1.0f, 1.0f, 1.0f, 0.8f } },
        { 0.7f, { 1.0f, 1.0f, 1.0f, 0.55f } },
        { 1.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
    };
    auto& spin = smoke.AddModule<RotationOverLifeModule>();
    spin.speedDegrees = { 15.0f, 45.0f };
    spin.randomDirection = true;
    spin.curve = { { 0.0f, 1.0f }, { 1.0f, 0.25f } };
    return asset;
}

// Common setup of an emitter drawn with a flipbook of square frames played once over each
// particle's life.
EmitterAsset& AddFlipbookEmitter(ParticleSystemAsset& asset, const char* name, const QString& texture,
                                 uint32_t frameSize, BlendMode blendMode, uint32_t maxParticles)
{
    EmitterAsset& emitter = asset.AddEmitter(name);
    emitter.maxParticles = maxParticles;
    emitter.simulationSpace = SimulationSpace::World;
    auto& sprites = emitter.SetRenderer<SpriteRendererDesc>();
    sprites.blendMode = blendMode;
    sprites.texture = LoadImage(texture);
    SpriteAnimation& animation = sprites.animation;
    animation.frameWidth = frameSize;
    animation.frameHeight = frameSize;
    animation.timing = SpriteAnimationTiming::OverLifetime;
    animation.cycles = 1.0f;
    return emitter;
}

// An explosion every 2.5 s from an 8x6 flipbook (fire turning into dark smoke, so alpha
// blended): one big fireball and a few smaller ones thrown out around it.
std::shared_ptr<ParticleSystemAsset> CreateExplosionAsset()
{
    auto asset = std::make_shared<ParticleSystemAsset>();
    asset->name = "Explosion";
    const QString texture = QStringLiteral(":/textures/explosion_8x6.png");

    EmitterAsset& core = AddFlipbookEmitter(*asset, "Core", texture, 192, BlendMode::AlphaBlend, 4);
    auto& coreBurst = core.AddModule<SpawnBurstModule>();
    coreBurst.time = 0.3f;
    coreBurst.count = 1;
    coreBurst.interval = 2.5f;
    core.AddModule<SphereShapeModule>().speed = 0.0f;
    core.AddModule<InitLifetimeModule>().lifetime = 1.8f;
    core.AddModule<InitSizeModule>().size = { 2.4f, 2.6f };
    core.AddModule<InitRotationModule>();
    core.AddModule<GravityModule>().acceleration = { 0.0f, 0.4f, 0.0f };
    core.AddModule<SizeOverLifeModule>().curve = { { 0.0f, 0.6f }, { 0.25f, 1.0f }, { 1.0f, 1.25f } };

    EmitterAsset& puffs = AddFlipbookEmitter(*asset, "Puffs", texture, 192, BlendMode::AlphaBlend, 16);
    auto& puffBurst = puffs.AddModule<SpawnBurstModule>();
    puffBurst.time = 0.35f;
    puffBurst.count = 5;
    puffBurst.interval = 2.5f;
    auto& sphere = puffs.AddModule<SphereShapeModule>();
    sphere.radius = 0.3f;
    sphere.surfaceOnly = true;
    sphere.speed = { 0.8f, 1.5f };
    puffs.AddModule<InitLifetimeModule>().lifetime = { 1.2f, 1.6f };
    puffs.AddModule<InitSizeModule>().size = { 0.9f, 1.3f };
    puffs.AddModule<InitRotationModule>();
    puffs.AddModule<DragModule>().drag = 2.0f;
    puffs.AddModule<GravityModule>().acceleration = { 0.0f, 0.5f, 0.0f };
    puffs.AddModule<SizeOverLifeModule>().curve = { { 0.0f, 0.6f }, { 0.3f, 1.0f }, { 1.0f, 1.3f } };
    auto& spin = puffs.AddModule<RotationOverLifeModule>();
    spin.speedDegrees = { 20.0f, 60.0f };
    spin.randomDirection = true;

    AddShockwave(*asset, 0.3f, 2.5f, 5.0f, 0.075f);
    AddFlash(*asset, 0.3f, 2.5f, 7.0f, 14.0f, { 1.0f, 0.6f, 0.3f, 1.0f });
    return asset;
}

// A bright fiery blast every 2 s from a 5x4 flipbook: one large alpha-blended blast and
// smaller additive ones flying apart.
std::shared_ptr<ParticleSystemAsset> CreateFireballAsset()
{
    auto asset = std::make_shared<ParticleSystemAsset>();
    asset->name = "Fireball";
    const QString texture = QStringLiteral(":/textures/fireball_5x4.png");

    EmitterAsset& blast = AddFlipbookEmitter(*asset, "Blast", texture, 192, BlendMode::AlphaBlend, 4);
    blast.renderer->intensity = 0.8f; // keeps the core orange instead of burning to white
    auto& blastBurst = blast.AddModule<SpawnBurstModule>();
    blastBurst.time = 1.0f;
    blastBurst.count = 1;
    blastBurst.interval = 2.0f;
    blast.AddModule<SphereShapeModule>().speed = 0.0f;
    blast.AddModule<InitLifetimeModule>().lifetime = 1.2f;
    blast.AddModule<InitSizeModule>().size = { 2.0f, 2.2f };
    blast.AddModule<InitRotationModule>();
    blast.AddModule<SizeOverLifeModule>().curve = { { 0.0f, 0.7f }, { 0.3f, 1.0f }, { 1.0f, 1.15f } };

    EmitterAsset& sparks = AddFlipbookEmitter(*asset, "Fragments", texture, 192, BlendMode::Additive, 16);
    sparks.renderer->intensity = 0.8f;
    auto& sparkBurst = sparks.AddModule<SpawnBurstModule>();
    sparkBurst.time = 1.05f;
    sparkBurst.count = 4;
    sparkBurst.interval = 2.0f;
    auto& sphere = sparks.AddModule<SphereShapeModule>();
    sphere.radius = 0.2f;
    sphere.surfaceOnly = true;
    sphere.speed = { 1.0f, 1.6f };
    sparks.AddModule<InitLifetimeModule>().lifetime = { 0.8f, 1.1f };
    sparks.AddModule<InitSizeModule>().size = { 0.7f, 1.0f };
    sparks.AddModule<InitRotationModule>();
    sparks.AddModule<DragModule>().drag = 2.5f;
    auto& spin = sparks.AddModule<RotationOverLifeModule>();
    spin.speedDegrees = { 30.0f, 90.0f };
    spin.randomDirection = true;

    AddShockwave(*asset, 1.0f, 2.0f, 4.0f, 0.065f);
    AddFlash(*asset, 1.0f, 2.0f, 6.0f, 12.0f, { 1.0f, 0.55f, 0.25f, 1.0f });
    return asset;
}

// A campfire: flame tongues from an 8x8 flipbook rising from a small disk, drawn additively
// (so overlapping tongues are kept faint and orange, or they add up to white) and kept
// nearly upright, fading where they cut into the stones (soft particles). Embers brighter than
// white fly up out of it, and heat haze over it bends what is behind (distortion).
std::shared_ptr<ParticleSystemAsset> CreateFireAsset()
{
    auto asset = std::make_shared<ParticleSystemAsset>();
    asset->name = "Fire";

    EmitterAsset& flames =
        AddFlipbookEmitter(*asset, "Flames", QStringLiteral(":/textures/flame_8x8.png"), 192, BlendMode::Additive, 64);
    flames.renderer->intensity = 1.6f;
    flames.renderer->softFadeDistance = 0.25f;
    flames.AddModule<SpawnRateModule>().rate = 14.0f;
    auto& cone = flames.AddModule<ConeShapeModule>();
    cone.angleDegrees = 8.0f;
    cone.radius = 0.25f;
    cone.speed = { 0.3f, 0.6f };
    flames.AddModule<InitLifetimeModule>().lifetime = { 0.8f, 1.2f };
    flames.AddModule<InitSizeModule>().size = { 1.6f, 2.1f };
    flames.AddModule<InitRotationModule>().angleDegrees = { -12.0f, 12.0f };
    auto& color = flames.AddModule<InitColorModule>();
    color.colorA = { 1.0f, 0.55f, 0.25f, 1.0f };
    color.colorB = { 1.0f, 0.75f, 0.45f, 1.0f };
    flames.AddModule<GravityModule>().acceleration = { 0.0f, 0.8f, 0.0f };
    flames.AddModule<SizeOverLifeModule>().curve = { { 0.0f, 0.7f }, { 0.3f, 1.0f }, { 1.0f, 0.6f } };
    flames.AddModule<ColorOverLifeModule>().gradient = {
        { 0.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
        { 0.15f, { 1.0f, 1.0f, 1.0f, 0.75f } },
        { 0.7f, { 1.0f, 1.0f, 1.0f, 0.55f } },
        { 1.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
    };
    // The flames light the stones, the ground and the smoke; tongues come and go, so the light
    // flickers.
    auto& firelight = flames.AddModule<LightModule>();
    firelight.intensity = 4.0f;
    firelight.radiusScale = 2.4f;
    firelight.maxLights = 4;

    EmitterAsset& embers = asset->AddEmitter("Embers");
    embers.maxParticles = 128;
    embers.simulationSpace = SimulationSpace::World;
    auto& emberSprites = embers.SetRenderer<SpriteRendererDesc>();
    emberSprites.blendMode = BlendMode::Additive;
    emberSprites.intensity = 8.0f;
    embers.AddModule<SpawnRateModule>().rate = 22.0f;
    auto& emberCone = embers.AddModule<ConeShapeModule>();
    emberCone.angleDegrees = 25.0f;
    emberCone.radius = 0.25f;
    emberCone.speed = { 0.8f, 1.8f };
    embers.AddModule<InitLifetimeModule>().lifetime = { 1.2f, 2.4f };
    embers.AddModule<InitSizeModule>().size = { 0.025f, 0.045f };
    auto& emberColor = embers.AddModule<InitColorModule>();
    emberColor.colorA = { 1.0f, 0.55f, 0.15f, 1.0f };
    emberColor.colorB = { 1.0f, 0.75f, 0.3f, 1.0f };
    embers.AddModule<GravityModule>().acceleration = { 0.0f, 0.4f, 0.0f };
    embers.AddModule<DragModule>().drag = 0.6f;
    embers.AddModule<ColorOverLifeModule>().gradient = {
        { 0.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
        { 0.1f, { 1.0f, 1.0f, 1.0f, 1.0f } },
        { 0.6f, { 1.0f, 0.6f, 0.4f, 0.8f } },
        { 1.0f, { 0.8f, 0.2f, 0.1f, 0.0f } },
    };

    EmitterAsset& haze = asset->AddEmitter("Heat Haze");
    haze.maxParticles = 32;
    haze.simulationSpace = SimulationSpace::World;
    haze.offset = { 0.0f, 0.9f, 0.0f };
    auto& hazeSprites = haze.SetRenderer<SpriteRendererDesc>();
    hazeSprites.blendMode = BlendMode::Distortion;
    hazeSprites.texture = CreateHeatHazeImage();
    hazeSprites.distortionStrength = 0.03f;
    hazeSprites.softFadeDistance = 0.3f;
    haze.AddModule<SpawnRateModule>().rate = 7.0f;
    auto& hazeCone = haze.AddModule<ConeShapeModule>();
    hazeCone.angleDegrees = 10.0f;
    hazeCone.radius = 0.2f;
    hazeCone.speed = { 0.5f, 0.8f };
    haze.AddModule<InitLifetimeModule>().lifetime = { 1.8f, 2.4f };
    haze.AddModule<InitSizeModule>().size = { 1.2f, 1.6f };
    haze.AddModule<InitRotationModule>();
    auto& hazeSpin = haze.AddModule<RotationOverLifeModule>();
    hazeSpin.speedDegrees = { 20.0f, 50.0f };
    hazeSpin.randomDirection = true;
    haze.AddModule<SizeOverLifeModule>().curve = { { 0.0f, 0.7f }, { 1.0f, 1.3f } };
    haze.AddModule<ColorOverLifeModule>().gradient = {
        { 0.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
        { 0.25f, { 1.0f, 1.0f, 1.0f, 1.0f } },
        { 1.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
    };
    return asset;
}

// A glowing trail circling in the emitter's XZ plane: a ribbon through particles left behind by
// a moving source (Orbit Location), thinning and fading towards its end, plus a short-lived
// sprite at the source for a bright head. Both emitters orbit alike, so the head stays on the
// ribbon's newest end.
void AddTrail(ParticleSystemAsset& asset, const char* name, const Color& color, const OrbitLocationModule& orbit,
              const Float3& tiltDegrees, float lifetime, float width)
{
    EmitterAsset& trail = asset.AddEmitter(std::string(name) + " Trail");
    trail.maxParticles = 256;
    trail.simulationSpace = SimulationSpace::World;
    trail.rotationDegrees = tiltDegrees;
    auto& ribbon = trail.SetRenderer<RibbonRendererDesc>();
    ribbon.blendMode = BlendMode::Additive;
    ribbon.intensity = 2.5f;
    trail.AddModule<SpawnRateModule>().rate = 60.0f;
    trail.AddModule<OrbitLocationModule>() = orbit;
    trail.AddModule<InitLifetimeModule>().lifetime = lifetime;
    trail.AddModule<InitSizeModule>().size = width;
    auto& trailColor = trail.AddModule<InitColorModule>();
    trailColor.colorA = color;
    trailColor.colorB = color;
    trail.AddModule<SizeOverLifeModule>().curve = { { 0.0f, 1.0f }, { 1.0f, 0.15f } };
    trail.AddModule<ColorOverLifeModule>().gradient = {
        { 0.0f, { 1.0f, 1.0f, 1.0f, 1.0f } },
        { 1.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
    };

    EmitterAsset& head = asset.AddEmitter(std::string(name) + " Head");
    head.maxParticles = 32;
    head.simulationSpace = SimulationSpace::World;
    head.rotationDegrees = tiltDegrees;
    auto& headSprite = head.SetRenderer<SpriteRendererDesc>();
    headSprite.blendMode = BlendMode::Additive;
    headSprite.intensity = 5.0f;
    head.AddModule<SpawnRateModule>().rate = 60.0f;
    head.AddModule<OrbitLocationModule>() = orbit;
    head.AddModule<InitLifetimeModule>().lifetime = 0.12f;
    head.AddModule<InitSizeModule>().size = width * 2.5f;
    auto& headColor = head.AddModule<InitColorModule>();
    headColor.colorA = Lerp(color, { 1.0f, 1.0f, 1.0f, 1.0f }, 0.5f);
    headColor.colorB = headColor.colorA;
    head.AddModule<ColorOverLifeModule>().gradient = {
        { 0.0f, { 1.0f, 1.0f, 1.0f, 1.0f } },
        { 1.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
    };
    // The head lights what it flies past in the trail's color. Not the particles' own color:
    // they fade so fast that the light would flicker.
    auto& light = head.AddModule<LightModule>();
    light.color = color;
    light.useParticleColor = false;
    light.intensity = 1.8f;
    light.radiusScale = 8.0f;
    light.maxLights = 2;
}

// Two comets with trails circling each other: ribbons drawn through the particles their
// orbiting sources leave behind.
std::shared_ptr<ParticleSystemAsset> CreateRibbonsAsset()
{
    auto asset = std::make_shared<ParticleSystemAsset>();
    asset->name = "Ribbons";

    OrbitLocationModule cyan;
    cyan.radius = 1.0f;
    cyan.speedDegrees = 150.0f;
    cyan.waves = 3;
    cyan.waveHeight = 0.25f;
    AddTrail(*asset, "Cyan", { 0.35f, 0.85f, 1.0f, 1.0f }, cyan, {}, 1.2f, 0.14f);

    OrbitLocationModule orange;
    orange.radius = 0.65f;
    orange.speedDegrees = -220.0f;
    orange.waves = 2;
    orange.waveHeight = 0.3f;
    AddTrail(*asset, "Orange", { 1.0f, 0.55f, 0.2f, 1.0f }, orange, { 30.0f, 0.0f, 0.0f }, 0.9f, 0.1f);
    return asset;
}

// Crystal shards thrown up from a crystal cluster, tumbling as they fall: opaque mesh particles,
// each turning about an axis of its own, drawn with the model's own texture. A soft additive
// glow around the cluster blends over them.
std::shared_ptr<ParticleSystemAsset> CreateCrystalsAsset(const std::shared_ptr<const Mesh>& crystal)
{
    auto asset = std::make_shared<ParticleSystemAsset>();
    asset->name = "Crystals";

    EmitterAsset& shards = asset->AddEmitter("Shards");
    shards.maxParticles = 128;
    shards.simulationSpace = SimulationSpace::World;
    shards.offset = { 0.0f, 0.6f, 0.0f }; // the top of the cluster
    auto& shardMeshes = shards.SetRenderer<MeshRendererDesc>();
    shardMeshes.mesh = crystal; // opaque by default
    shardMeshes.lit = true;     // lit and casting shadows, like the cluster
    shards.AddModule<SpawnRateModule>().rate = 14.0f;
    auto& cone = shards.AddModule<ConeShapeModule>();
    cone.angleDegrees = 22.0f;
    cone.radius = 0.1f;
    cone.speed = { 3.2f, 4.4f };
    shards.AddModule<InitLifetimeModule>().lifetime = { 1.6f, 2.0f };
    shards.AddModule<InitSizeModule>().size = { 0.18f, 0.32f };
    auto& tint = shards.AddModule<InitColorModule>();
    tint.colorA = { 0.8f, 1.0f, 1.0f, 1.0f };
    tint.colorB = { 1.0f, 0.85f, 1.0f, 1.0f };
    shards.AddModule<InitRotationModule>(); // a random start angle about the particle's own axis
    shards.AddModule<GravityModule>();
    auto& spin = shards.AddModule<RotationOverLifeModule>();
    spin.speedDegrees = { 180.0f, 540.0f };
    spin.randomDirection = true;
    shards.AddModule<SizeOverLifeModule>().curve = { { 0.0f, 1.0f }, { 0.8f, 1.0f }, { 1.0f, 0.0f } };

    EmitterAsset& glow = asset->AddEmitter("Glow");
    glow.maxParticles = 32;
    glow.offset = { 0.0f, 0.45f, 0.0f };
    auto& glowSprite = glow.SetRenderer<SpriteRendererDesc>();
    glowSprite.blendMode = BlendMode::Additive;
    glowSprite.intensity = 2.5f;
    glowSprite.softFadeDistance = 0.35f; // no hard lines where the glow cuts through the crystals
    glow.AddModule<SpawnRateModule>().rate = 6.0f;
    glow.AddModule<InitLifetimeModule>().lifetime = { 1.0f, 1.4f };
    glow.AddModule<InitSizeModule>().size = { 1.3f, 1.7f };
    auto& glowColor = glow.AddModule<InitColorModule>();
    glowColor.colorA = { 0.3f, 0.8f, 1.0f, 0.3f };
    glowColor.colorB = { 0.6f, 0.5f, 1.0f, 0.3f };
    glow.AddModule<ColorOverLifeModule>().gradient = {
        { 0.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
        { 0.4f, { 1.0f, 1.0f, 1.0f, 1.0f } },
        { 1.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
    };
    // The glow lights the cluster and the ground around it.
    auto& glowLight = glow.AddModule<LightModule>();
    glowLight.intensity = 3.0f;
    glowLight.radiusScale = 1.6f;
    glowLight.maxLights = 2;
    return asset;
}

// Tens of thousands of GPU particles that follow a curl-noise vector field: born all over a
// ball, they stream along its swirls; the field tiles in every direction, so they find flow
// wherever they drift, and it turns slowly, so the flow keeps changing.
std::shared_ptr<ParticleSystemAsset> CreateCurlNoiseAsset()
{
    auto asset = std::make_shared<ParticleSystemAsset>();
    asset->name = "Curl Noise";

    EmitterAsset& motes = asset->AddEmitter("Motes");
    motes.simulationTarget = SimulationTarget::Gpu;
    motes.maxParticles = 65536;
    auto& moteSprites = motes.SetRenderer<SpriteRendererDesc>();
    moteSprites.blendMode = BlendMode::Additive;
    moteSprites.intensity = 1.5f;
    motes.AddModule<SpawnRateModule>().rate = 50000.0f;
    auto& sphere = motes.AddModule<SphereShapeModule>();
    sphere.radius = 1.0f;
    sphere.speed = { 0.0f, 0.2f };
    motes.AddModule<InitLifetimeModule>().lifetime = { 4.0f, 6.0f };
    motes.AddModule<InitSizeModule>().size = { 0.02f, 0.045f };
    auto& color = motes.AddModule<InitColorModule>();
    color.colorA = { 0.2f, 0.6f, 1.0f, 0.55f };
    color.colorB = { 0.85f, 0.3f, 1.0f, 0.55f };
    auto& flow = motes.AddModule<VectorFieldModule>();
    flow.field = GenerateVectorField({ .pattern = VectorFieldPattern::CurlNoise, .resolution = 32, .frequency = 3,
                                       .seed = 7 });
    flow.scale = 2.0f;
    flow.intensity = 5.3f;
    flow.tightness = 0.78f;
    flow.rotationRateDegrees = { 0.0f, 12.0f, 0.0f };
    flow.tileX = flow.tileY = flow.tileZ = true;
    motes.AddModule<ColorOverLifeModule>().gradient = {
        { 0.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
        { 0.15f, { 1.0f, 1.0f, 1.0f, 1.0f } },
        { 0.7f, { 1.0f, 1.0f, 1.0f, 1.0f } },
        { 1.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
    };
    return asset;
}

// A dust devil of GPU particles: a vortex field pulls them in from a disc on the ground, swirls
// them up its core and throws them out at the top, where they fly on until they fade. Sprites
// stretch along their velocity.
std::shared_ptr<ParticleSystemAsset> CreateVortexAsset()
{
    auto asset = std::make_shared<ParticleSystemAsset>();
    asset->name = "Vortex";

    EmitterAsset& dust = asset->AddEmitter("Dust");
    dust.simulationTarget = SimulationTarget::Gpu;
    dust.maxParticles = 32768;
    auto& sprite = dust.SetRenderer<SpriteRendererDesc>();
    sprite.blendMode = BlendMode::Additive;
    sprite.alignment = SpriteAlignment::Velocity;
    sprite.intensity = 2.0f;
    dust.AddModule<SpawnRateModule>().rate = 6000.0f;
    auto& disc = dust.AddModule<ConeShapeModule>();
    disc.angleDegrees = 10.0f;
    disc.radius = 1.7f;
    disc.speed = { 0.2f, 0.6f };
    dust.AddModule<InitLifetimeModule>().lifetime = { 3.0f, 4.5f };
    dust.AddModule<InitSizeModule>().size = { 0.037f, 0.05f };
    auto& color = dust.AddModule<InitColorModule>();
    color.colorA = { 1.0f, 0.5f, 0.15f, 0.5f };
    color.colorB = { 1.0f, 0.85f, 0.45f, 0.5f };
    auto& swirl = dust.AddModule<VectorFieldModule>();
    swirl.field = GenerateVectorField({ .pattern = VectorFieldPattern::Vortex, .resolution = 32 });
    swirl.offset = { 0.0f, 2.0f, 0.0f }; // the box spans 0..4 above the emitter
    swirl.scale = 2.0f;
    swirl.intensity = 3.5f;
    swirl.tightness = 0.5f;
    dust.AddModule<ColorOverLifeModule>().gradient = {
        { 0.0f, { 1.0f, 1.0f, 1.0f, 0.0f } },
        { 0.1f, { 1.0f, 1.0f, 1.0f, 1.0f } },
        { 0.75f, { 1.0f, 0.8f, 0.7f, 0.8f } },
        { 1.0f, { 1.0f, 0.6f, 0.5f, 0.0f } },
    };
    // GPU lights: a few of the glowing grains light the ground below the column.
    auto& light = dust.AddModule<LightModule>();
    light.intensity = 2.0f;
    light.radiusScale = 30.0f;
    light.maxLights = 16;
    auto& streak = dust.AddModule<SizeOverVelocityModule>();
    streak.lengthPerSpeed = 0.075f;
    streak.maxStretch = 12.0f;
    return asset;
}

// Static meshes under `parent`: copies of `mesh` placed relative to it, so they move (and go)
// with the particle system they belong to.
struct MeshPlacement
{
    Float3 position;
    Float3 rotationDegrees;
    float scale = 1.0f;
};

void AddMeshes(Scene& scene, SceneObject& parent, const char* name, const std::shared_ptr<const Mesh>& mesh,
               std::initializer_list<MeshPlacement> placements)
{
    if (!mesh)
    {
        return; // the model could not be loaded (logged)
    }
    int index = 1;
    for (const MeshPlacement& placement : placements)
    {
        SceneObject& object = scene.CreateObject(std::string(name) + " " + std::to_string(index++), &parent);
        object.SetLocalTransform({ .position = placement.position,
                                   .rotation = Quat::FromEulerDegrees(placement.rotationDegrees),
                                   .scale = placement.scale });
        object.AddComponent<MeshComponent>(mesh);
    }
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
                           uint64_t seed) -> SceneObject& {
        SceneObject& object = scene.CreateObject(name);
        object.SetLocalTransform({ .position = position });
        add(object, std::move(asset), seed);
        return object;
    };

    // The ground everything stands on, a little below the reference grid so the grid stays on top.
    SceneObject& ground = scene.CreateObject("Ground");
    ground.SetLocalTransform({ .position = { 0.0f, -0.01f, 0.0f } });
    ground.AddComponent<MeshComponent>(CreateGroundMesh(120.0f));

    // FBX models with their textures embedded (made by tools/make-demo-models.py).
    const std::shared_ptr<const Mesh> crystal = LoadMesh(QStringLiteral(":/models/crystal.fbx"));
    const std::shared_ptr<const Mesh> rock = LoadMesh(QStringLiteral(":/models/rock.fbx"));

    place("Sparks", { -5.0f, 0.0f, 0.0f }, CreateSparksAsset(), 1);
    place("Streaks", { -2.5f, 0.0f, 0.0f }, CreateStreaksAsset(), 2);
    place("Burst", { 0.0f, 1.25f, 0.0f }, CreateBurstAsset(), 3);
    place("Flipbook", { 2.5f, 1.0f, 0.0f }, CreateFlipbookAsset(), 4);
    place("Smoke", { 5.0f, 0.0f, 0.0f }, CreateSmokeAsset(), 5);
    // The ribbons circle the smoke, and their heads light it from all sides.
    place("Ribbons", { 5.0f, 1.5f, 0.0f }, CreateRibbonsAsset(), 9);
    // A second row in front and behind: the fire flipbooks.
    place("Explosion", { -1.5f, 1.0f, 4.0f }, CreateExplosionAsset(), 6);
    SceneObject& fire = place("Fire", { -1.25f, 0.0f, -4.0f }, CreateFireAsset(), 7);
    place("Fireball", { 1.5f, 1.0f, 4.0f }, CreateFireballAsset(), 8);
    // A third row: mesh particles from a crystal cluster in the middle.
    SceneObject& crystals = place("Crystals", { 0.0f, 0.0f, -8.0f }, CreateCrystalsAsset(crystal), 10);
    // On both sides of it, GPU particles moved by vector fields.
    place("Curl Noise", { -4.5f, 2.0f, -8.0f }, CreateCurlNoiseAsset(), 11);
    place("Vortex", { 4.5f, 0.0f, -8.0f }, CreateVortexAsset(), 12);

    // Static meshes: a ring of stones around the campfire and the crystal cluster.
    AddMeshes(scene, fire, "Stone", rock,
              {
                  { { 0.62f, 0.08f, 0.0f }, { 0.0f, 10.0f, 0.0f }, 0.36f },
                  { { 0.38f, 0.07f, 0.5f }, { 0.0f, 75.0f, 5.0f }, 0.32f },
                  { { -0.15f, 0.08f, 0.62f }, { 0.0f, 140.0f, 0.0f }, 0.38f },
                  { { -0.58f, 0.07f, 0.25f }, { 4.0f, 200.0f, 0.0f }, 0.33f },
                  { { -0.55f, 0.08f, -0.32f }, { 0.0f, 260.0f, 0.0f }, 0.37f },
                  { { -0.05f, 0.07f, -0.62f }, { 0.0f, 300.0f, -5.0f }, 0.32f },
                  { { 0.45f, 0.08f, -0.45f }, { 0.0f, 340.0f, 0.0f }, 0.35f },
              });
    AddMeshes(scene, crystals, "Crystal", crystal,
              {
                  { { 0.0f, 0.45f, 0.0f }, { 0.0f, 15.0f, 0.0f }, 1.0f },
                  { { 0.22f, 0.3f, 0.05f }, { 0.0f, 0.0f, -28.0f }, 0.7f },
                  { { -0.2f, 0.28f, 0.12f }, { 20.0f, 0.0f, 25.0f }, 0.65f },
                  { { 0.05f, 0.25f, -0.22f }, { -30.0f, 40.0f, 0.0f }, 0.6f },
                  { { -0.12f, 0.2f, -0.15f }, { -20.0f, 0.0f, 30.0f }, 0.5f },
              });
    return systems;
}

std::vector<CinematicShot> CreateDemoShots(const std::vector<EditableParticleSystem>& systems)
{
    std::vector<CinematicShot> shots;
    // The whole scene first (yaw 0 looks along -Z, a positive yaw from the right).
    shots.push_back({ .view = { .pivot = { 0.0f, 1.0f, -1.0f }, .yawDegrees = -15.0f, .pitchDegrees = -14.0f,
                                .distance = 14.0f } });
    // `height` is the middle of the effect above its object. The angles keep the camera out of
    // the neighbours: the blasts in front (z = 4) reach about 2 units around them.
    const auto show = [&](std::string_view name, float height, float yaw, float pitch, float distance,
                          float turn = 2.5f) {
        const auto system = std::ranges::find(systems, name, &EditableParticleSystem::name);
        if (system != systems.end())
        {
            shots.push_back({ .target = system->object,
                              .view = { .pivot = { 0.0f, height, 0.0f }, .yawDegrees = yaw, .pitchDegrees = pitch,
                                        .distance = distance },
                              .turnDegreesPerSecond = turn });
        }
    };
    show("Sparks", 0.8f, -30.0f, -12.0f, 4.2f);
    show("Streaks", 0.7f, -40.0f, -10.0f, 3.8f, -2.5f);
    show("Explosion", 0.2f, -12.0f, -8.0f, 3.8f);
    show("Fireball", 0.2f, 15.0f, -8.0f, 3.8f);
    show("Flipbook", 0.0f, 40.0f, -12.0f, 4.0f);
    show("Smoke", 1.5f, 40.0f, -10.0f, 5.0f, -4.0f); // with the ribbons around it
    show("Vortex", 2.2f, 22.0f, -6.0f, 8.0f);
    show("Crystals", 0.8f, 20.0f, -12.0f, 4.2f, -3.0f);
    show("Curl Noise", 0.0f, -28.0f, -6.0f, 7.5f, -2.5f);
    show("Fire", 0.6f, 60.0f, -12.0f, 3.4f);
    show("Burst", 0.0f, 155.0f, -8.0f, 4.0f); // from behind, against the blasts
    return shots;
}
