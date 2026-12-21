#pragma once

#include "particles/core/Curve.h"
#include "particles/core/Math.h"
#include "particles/core/VectorField.h"
#include "particles/simulation/EmitterModule.h"

#include <memory>
#include <span>

namespace particles {

// ---------------------------------------------------------------------------------------------
// Spawn
// ---------------------------------------------------------------------------------------------

// Continuous emission at a constant rate.
class SpawnRateModule final : public SpawnModule
{
public:
    float rate = 10.0f; // particles per second

    void Reflect(ParameterVisitor& visitor) override;
    std::string_view GetTypeName() const override { return "Spawn Rate"; }
    uint32_t GetSpawnCount(const SpawnContext& context) const override;
};

// `count` particles at once at `time`, then every `interval` seconds (0 = only once).
class SpawnBurstModule final : public SpawnModule
{
public:
    float time = 0.0f;
    uint32_t count = 10;
    float interval = 0.0f;

    void Reflect(ParameterVisitor& visitor) override;
    std::string_view GetTypeName() const override { return "Spawn Burst"; }
    uint32_t GetSpawnCount(const SpawnContext& context) const override;
};

// ---------------------------------------------------------------------------------------------
// Initialize
// ---------------------------------------------------------------------------------------------

// Starts particles on a disk of `radius` in the XZ plane and shoots them along +Y within
// a cone of half-angle `angleDegrees`.
class ConeShapeModule final : public InitializeModule
{
public:
    float angleDegrees = 25.0f;
    float radius = 0.0f;
    FloatRange speed = { 1.0f, 1.0f };

    void Reflect(ParameterVisitor& visitor) override;
    std::string_view GetTypeName() const override { return "Cone Shape"; }
    void Initialize(ParticleData& particles, uint32_t first, uint32_t count, const SpawnContext& context,
                    Random& random) const override;
};

// Starts particles inside (or on the surface of) a sphere and shoots them outwards.
class SphereShapeModule final : public InitializeModule
{
public:
    float radius = 0.1f;
    bool surfaceOnly = false;
    FloatRange speed = { 1.0f, 1.0f };

    void Reflect(ParameterVisitor& visitor) override;
    std::string_view GetTypeName() const override { return "Sphere Shape"; }
    void Initialize(ParticleData& particles, uint32_t first, uint32_t count, const SpawnContext& context,
                    Random& random) const override;
};

// Starts particles on a circle of `radius` in the emitter's XZ plane, at a point that goes round
// at `speedDegrees` per second of emitter time (positive from +X towards +Z) and bobs `waves`
// times per turn by up to `waveHeight`. Particles born during one step are spread along the arc
// covered in that step. Sets positions only, so velocities from an earlier shape module stay.
//
// A moving source inside the effect itself: drawn as a ribbon, the particles form its trail.
class OrbitLocationModule final : public InitializeModule
{
public:
    float radius = 1.0f;
    float speedDegrees = 180.0f;
    uint32_t waves = 0;
    float waveHeight = 0.0f;

    void Reflect(ParameterVisitor& visitor) override;
    std::string_view GetTypeName() const override { return "Orbit Location"; }
    void Initialize(ParticleData& particles, uint32_t first, uint32_t count, const SpawnContext& context,
                    Random& random) const override;
};

class InitLifetimeModule final : public InitializeModule
{
public:
    FloatRange lifetime = { 1.0f, 1.0f }; // seconds

    void Reflect(ParameterVisitor& visitor) override;
    std::string_view GetTypeName() const override { return "Initial Lifetime"; }
    void Initialize(ParticleData& particles, uint32_t first, uint32_t count, const SpawnContext& context,
                    Random& random) const override;
};

class InitSizeModule final : public InitializeModule
{
public:
    FloatRange size = { 0.05f, 0.05f };

    void Reflect(ParameterVisitor& visitor) override;
    std::string_view GetTypeName() const override { return "Initial Size"; }
    void Initialize(ParticleData& particles, uint32_t first, uint32_t count, const SpawnContext& context,
                    Random& random) const override;
};

// A random color between colorA and colorB.
class InitColorModule final : public InitializeModule
{
public:
    Color colorA = { 1.0f, 1.0f, 1.0f, 1.0f };
    Color colorB = { 1.0f, 1.0f, 1.0f, 1.0f };

    void Reflect(ParameterVisitor& visitor) override;
    std::string_view GetTypeName() const override { return "Initial Color"; }
    void Initialize(ParticleData& particles, uint32_t first, uint32_t count, const SpawnContext& context,
                    Random& random) const override;
};

// A random sprite angle between the two values, counter-clockwise on screen. Rotation turns
// camera-aligned sprites only: velocity-aligned ones follow their flight.
class InitRotationModule final : public InitializeModule
{
public:
    FloatRange angleDegrees = { 0.0f, 360.0f };

    void Reflect(ParameterVisitor& visitor) override;
    std::string_view GetTypeName() const override { return "Initial Rotation"; }
    void Initialize(ParticleData& particles, uint32_t first, uint32_t count, const SpawnContext& context,
                    Random& random) const override;
};

// ---------------------------------------------------------------------------------------------
// Update
// ---------------------------------------------------------------------------------------------

// Constant acceleration, in the emitter's simulation space.
class GravityModule final : public UpdateModule
{
public:
    Float3 acceleration = { 0.0f, -9.81f, 0.0f };

    void Reflect(ParameterVisitor& visitor) override;
    std::string_view GetTypeName() const override { return "Gravity"; }
    void Update(ParticleData& particles, const UpdateContext& context) const override;
    bool AppendToGpuSimulation(GpuSimulationDesc& desc, const UpdateContext& context) const override;
};

// Exponential velocity damping: v *= exp(-drag * dt).
class DragModule final : public UpdateModule
{
public:
    float drag = 1.0f;

    void Reflect(ParameterVisitor& visitor) override;
    std::string_view GetTypeName() const override { return "Drag"; }
    void Update(ParticleData& particles, const UpdateContext& context) const override;
    bool AppendToGpuSimulation(GpuSimulationDesc& desc, const UpdateContext& context) const override;
};

// size = startSize * curve(age / lifetime)
class SizeOverLifeModule final : public UpdateModule
{
public:
    FloatCurve curve = { { 0.0f, 1.0f }, { 1.0f, 1.0f } };

    void Reflect(ParameterVisitor& visitor) override;
    std::string_view GetTypeName() const override { return "Size Over Life"; }
    void Update(ParticleData& particles, const UpdateContext& context) const override;
    bool AppendToGpuSimulation(GpuSimulationDesc& desc, const UpdateContext& context) const override;
};

// color = startColor * gradient(age / lifetime)
class ColorOverLifeModule final : public UpdateModule
{
public:
    ColorGradient gradient = { { 0.0f, { 1.0f, 1.0f, 1.0f, 1.0f } }, { 1.0f, { 1.0f, 1.0f, 1.0f, 1.0f } } };

    void Reflect(ParameterVisitor& visitor) override;
    std::string_view GetTypeName() const override { return "Color Over Life"; }
    void Update(ParticleData& particles, const UpdateContext& context) const override;
    bool AppendToGpuSimulation(GpuSimulationDesc& desc, const UpdateContext& context) const override;
};

// Spins sprites: each particle turns at its own speed, picked between the two values once
// for its life (degrees per second, counter-clockwise), and scaled over the life by `curve`.
// With `randomDirection`, about half of the particles spin the other way.
//   rotation += speed * curve(age / lifetime) * dt
class RotationOverLifeModule final : public UpdateModule
{
public:
    FloatRange speedDegrees = { 90.0f, 90.0f };
    bool randomDirection = false;
    FloatCurve curve = { { 0.0f, 1.0f }, { 1.0f, 1.0f } };

    void Reflect(ParameterVisitor& visitor) override;
    std::string_view GetTypeName() const override { return "Rotation Over Life"; }
    void Update(ParticleData& particles, const UpdateContext& context) const override;
    bool AppendToGpuSimulation(GpuSimulationDesc& desc, const UpdateContext& context) const override;
};

// Stretches particles along their direction of flight, so fast particles become streaks
// (sparks, rain). The width stays `size`; the length along the velocity is
//   length = size + speed * lengthPerSpeed,  at most size * maxStretch.
// It reads the current size and velocity: add it after Size Over Life, Gravity and Drag.
class SizeOverVelocityModule final : public UpdateModule
{
public:
    // Seconds: the streak is as long as the path the particle covers in this time.
    float lengthPerSpeed = 0.05f;
    // The longest streak as a multiple of the width.
    float maxStretch = 10.0f;

    void Reflect(ParameterVisitor& visitor) override;
    std::string_view GetTypeName() const override { return "Size Over Velocity"; }
    void Update(ParticleData& particles, const UpdateContext& context) const override;
    bool AppendToGpuSimulation(GpuSimulationDesc& desc, const UpdateContext& context) const override;
};

// Particles that light their surroundings: each lit particle is a point light at its position
// that reaches `radiusScale` times its size, colored by `color` (and by the particle color, when
// `useParticleColor`, its alpha included). The renderer uses up to `maxLights` particles of the
// emitter (spread evenly over them) and up to 32 lights of all CPU emitters together, the
// strongest ones first; GPU emitters have 32 more. Changes no particle.
class LightModule final : public UpdateModule
{
public:
    Color color = { 1.0f, 1.0f, 1.0f, 1.0f };
    float intensity = 2.0f;
    float radiusScale = 4.0f;
    bool useParticleColor = true;
    uint32_t maxLights = 8;

    void Reflect(ParameterVisitor& visitor) override;
    std::string_view GetTypeName() const override { return "Light"; }
    void Update(ParticleData& particles, const UpdateContext& context) const override;
    bool AppendToGpuSimulation(GpuSimulationDesc& desc, const UpdateContext& context) const override;
};

// Pushes particles with a vector field placed in the emitter, like Unreal's local vector field.
// The field's box (VectorField::boundsMin..boundsMax, times `scale`) sits at `offset` and
// `rotationDegrees` in emitter space and turns at `rotationRateDegrees` (Euler angles per
// second). Inside it the field vector f (turned with the box) times `intensity` acts as
//   velocity = lerp(velocity + f * dt, f, blend),  blend = 1 - (1 - tightness)^(30 dt)
// so tightness 0 is a pure force (an acceleration) and 1 makes particles move with the field.
// Along a tiled axis the field repeats forever; along the others it ends at the box.
class VectorFieldModule final : public UpdateModule
{
public:
    std::shared_ptr<const VectorField> field; // none: no effect
    Float3 offset{};
    Float3 rotationDegrees{};
    Float3 rotationRateDegrees{};
    float scale = 1.0f;
    float intensity = 1.0f;
    float tightness = 0.0f;
    bool tileX = false;
    bool tileY = false;
    bool tileZ = false;

    // The field's placement at one moment.
    struct Placement
    {
        Matrix4x4 simulationToUvw; // simulation space -> 0..1 in the box
        Quat fieldToSimulation;    // turns field vectors into simulation space
        float velocityBlend = 0.0f;
    };
    // False if there is no valid field.
    bool GetPlacement(const UpdateContext& context, Placement& placement) const;

    void Reflect(ParameterVisitor& visitor) override;
    std::string_view GetTypeName() const override { return "Vector Field"; }
    void Update(ParticleData& particles, const UpdateContext& context) const override;
    bool AppendToGpuSimulation(GpuSimulationDesc& desc, const UpdateContext& context) const override;
};

// ---------------------------------------------------------------------------------------------
// Registry: every module type the editor can add to an emitter.
// ---------------------------------------------------------------------------------------------

struct ModuleType
{
    std::string_view id;   // stable name used in saved files
    std::string_view name; // same as GetTypeName() of its modules, shown in the editor
    ModuleStage stage = ModuleStage::Update;
    std::unique_ptr<EmitterModule> (*create)() = nullptr;
    // What it does and what to mind when using it, for people and for the MCP server's clients.
    std::string_view description;
};

// All module types, grouped by stage in stage order.
std::span<const ModuleType> GetModuleTypes();

// The type with this id, or of this module; nullptr if there is none.
const ModuleType* FindModuleType(std::string_view id);
const ModuleType* FindModuleType(const EmitterModule& module);

} // namespace particles
