#include "particles/simulation/Modules.h"

#include "particles/core/Random.h"
#include "particles/simulation/GpuSimulation.h"
#include "particles/simulation/Parameters.h"
#include "particles/simulation/ParticleData.h"

#include <algorithm>
#include <cmath>

namespace particles {

// ---------------------------------------------------------------------------------------------
// Spawn. Counts are derived from emitter time alone, so they need no per-instance state.
// ---------------------------------------------------------------------------------------------

uint32_t SpawnRateModule::GetSpawnCount(const SpawnContext& context) const
{
    if (rate <= 0.0f)
    {
        return 0;
    }
    const double before = std::floor(context.previousTime * rate);
    const double after = std::floor(context.time * rate);
    return static_cast<uint32_t>(std::max(0.0, after - before));
}

uint32_t SpawnBurstModule::GetSpawnCount(const SpawnContext& context) const
{
    if (count == 0)
    {
        return 0;
    }
    if (interval <= 0.0f)
    {
        return context.previousTime <= time && time < context.time ? count : 0;
    }

    // Bursts happen at time + k * interval, k >= 0; count those inside [previousTime, time).
    const double firstBurst = std::max(0.0, std::ceil((context.previousTime - time) / interval));
    const double lastBurst = std::ceil((context.time - time) / interval) - 1.0;
    return lastBurst >= firstBurst ? static_cast<uint32_t>(lastBurst - firstBurst + 1.0) * count : 0;
}

// ---------------------------------------------------------------------------------------------
// Initialize
// ---------------------------------------------------------------------------------------------

void ConeShapeModule::Initialize(ParticleData& particles, uint32_t first, uint32_t count,
                                 const SpawnContext& /*context*/, Random& random) const
{
    // Uniform over the cone's solid angle: cos(theta) uniform in [cos(angle), 1].
    const float cosAngle = std::cos(DegreesToRadians(std::clamp(angleDegrees, 0.0f, 180.0f)));
    for (uint32_t i = first; i < first + count; ++i)
    {
        const float cosTheta = random.Range(cosAngle, 1.0f);
        const float sinTheta = std::sqrt(std::max(0.0f, 1.0f - cosTheta * cosTheta));
        const float phi = random.Range(0.0f, 2.0f * kPi);
        const Float3 direction = { sinTheta * std::cos(phi), cosTheta, sinTheta * std::sin(phi) };

        // Uniform over the base disk.
        const float distance = radius * std::sqrt(random.NextFloat());
        const float psi = random.Range(0.0f, 2.0f * kPi);

        particles.position[i] = { distance * std::cos(psi), 0.0f, distance * std::sin(psi) };
        particles.velocity[i] = direction * random.Range(speed);
    }
}

void SphereShapeModule::Initialize(ParticleData& particles, uint32_t first, uint32_t count,
                                   const SpawnContext& /*context*/, Random& random) const
{
    for (uint32_t i = first; i < first + count; ++i)
    {
        const Float3 direction = random.UnitVector();
        // cbrt keeps the density uniform over the volume.
        const float distance = surfaceOnly ? radius : radius * std::cbrt(random.NextFloat());
        particles.position[i] = direction * distance;
        particles.velocity[i] = direction * random.Range(speed);
    }
}

void OrbitLocationModule::Initialize(ParticleData& particles, uint32_t first, uint32_t count,
                                     const SpawnContext& context, Random& /*random*/) const
{
    const double step = context.time - context.previousTime;
    for (uint32_t k = 0; k < count; ++k)
    {
        // Evenly spread over the step, the last one at its end.
        const double time = context.previousTime + step * (static_cast<double>(k + 1) / count);
        const double angle = static_cast<double>(DegreesToRadians(speedDegrees)) * time;
        const auto height = static_cast<float>(std::sin(static_cast<double>(waves) * angle)) * waveHeight;
        particles.position[first + k] = { radius * static_cast<float>(std::cos(angle)), height,
                                          radius * static_cast<float>(std::sin(angle)) };
    }
}

void InitLifetimeModule::Initialize(ParticleData& particles, uint32_t first, uint32_t count,
                                    const SpawnContext& /*context*/, Random& random) const
{
    constexpr float kMinLifetime = 0.001f;
    for (uint32_t i = first; i < first + count; ++i)
    {
        particles.lifetime[i] = std::max(random.Range(lifetime), kMinLifetime);
    }
}

void InitSizeModule::Initialize(ParticleData& particles, uint32_t first, uint32_t count,
                                const SpawnContext& /*context*/, Random& random) const
{
    for (uint32_t i = first; i < first + count; ++i)
    {
        particles.startSize[i] = random.Range(size);
    }
}

void InitColorModule::Initialize(ParticleData& particles, uint32_t first, uint32_t count,
                                 const SpawnContext& /*context*/, Random& random) const
{
    for (uint32_t i = first; i < first + count; ++i)
    {
        particles.startColor[i] = Lerp(colorA, colorB, random.NextFloat());
    }
}

void InitRotationModule::Initialize(ParticleData& particles, uint32_t first, uint32_t count,
                                    const SpawnContext& /*context*/, Random& random) const
{
    for (uint32_t i = first; i < first + count; ++i)
    {
        particles.rotation[i] = DegreesToRadians(random.Range(angleDegrees));
    }
}

// ---------------------------------------------------------------------------------------------
// Update
// ---------------------------------------------------------------------------------------------

void GravityModule::Update(ParticleData& particles, const UpdateContext& context) const
{
    const Float3 deltaVelocity = acceleration * context.deltaTime;
    for (uint32_t i = 0; i < particles.count; ++i)
    {
        particles.velocity[i] += deltaVelocity;
    }
}

void DragModule::Update(ParticleData& particles, const UpdateContext& context) const
{
    const float damping = std::exp(-std::max(drag, 0.0f) * context.deltaTime);
    for (uint32_t i = 0; i < particles.count; ++i)
    {
        particles.velocity[i] *= damping;
    }
}

void LightModule::Update(ParticleData& /*particles*/, const UpdateContext& /*context*/) const
{
    // The renderer reads the particles; nothing to change.
}

void SizeOverLifeModule::Update(ParticleData& particles, const UpdateContext& /*context*/) const
{
    for (uint32_t i = 0; i < particles.count; ++i)
    {
        particles.size[i] = particles.startSize[i] * curve.Evaluate(particles.age[i] / particles.lifetime[i]);
    }
}

void ColorOverLifeModule::Update(ParticleData& particles, const UpdateContext& /*context*/) const
{
    for (uint32_t i = 0; i < particles.count; ++i)
    {
        particles.color[i] = particles.startColor[i] * gradient.Evaluate(particles.age[i] / particles.lifetime[i]);
    }
}

void RotationOverLifeModule::Update(ParticleData& particles, const UpdateContext& context) const
{
    // Streams of ParticleRandom owned by this module.
    constexpr uint32_t kSpeedStream = 0x524F5401;
    constexpr uint32_t kDirectionStream = 0x524F5402;

    const float minSpeed = DegreesToRadians(speedDegrees.min);
    const float maxSpeed = DegreesToRadians(speedDegrees.max);
    for (uint32_t i = 0; i < particles.count; ++i)
    {
        const uint32_t seed = particles.seed[i];
        float speed = minSpeed + (maxSpeed - minSpeed) * ParticleRandom(seed, kSpeedStream);
        if (randomDirection && ParticleRandom(seed, kDirectionStream) < 0.5f)
        {
            speed = -speed;
        }
        particles.rotation[i] += speed * curve.Evaluate(particles.age[i] / particles.lifetime[i]) * context.deltaTime;
    }
}

namespace {

bool Inside(float u, bool tiled)
{
    return tiled || (u >= 0.0f && u <= 1.0f);
}

} // namespace

bool VectorFieldModule::GetPlacement(const UpdateContext& context, Placement& placement) const
{
    if (!field || !field->IsValid() || !(scale > 0.0f))
    {
        return false;
    }
    // The box turns over time; wrap the angle so it keeps its precision.
    const auto turned = [&](float base, float rate) {
        return base + static_cast<float>(std::fmod(static_cast<double>(rate) * context.time, 360.0));
    };
    const Float3 angles = { turned(rotationDegrees.x, rotationRateDegrees.x),
                            turned(rotationDegrees.y, rotationRateDegrees.y),
                            turned(rotationDegrees.z, rotationRateDegrees.z) };
    const Transform fieldToEmitter = { offset, Quat::FromEulerDegrees(angles), scale };
    const Transform fieldToSimulation = context.emitterToSimulation * fieldToEmitter;

    // Field space -> 0..1 in the box: subtract the minimum, divide by the size per axis.
    const Float3 size = field->GetBoundsSize();
    Matrix4x4 boxToUvw;
    boxToUvw.columns[0][0] = 1.0f / size.x;
    boxToUvw.columns[1][1] = 1.0f / size.y;
    boxToUvw.columns[2][2] = 1.0f / size.z;
    boxToUvw.SetColumn(3, { -field->boundsMin.x / size.x, -field->boundsMin.y / size.y, -field->boundsMin.z / size.z },
                       1.0f);
    placement.simulationToUvw = boxToUvw * fieldToSimulation.Inverse().ToMatrix();
    placement.fieldToSimulation = fieldToSimulation.rotation;

    // The share of the field velocity taken per step, the same per second at any frame rate.
    const float keep = std::clamp(1.0f - tightness, 0.0f, 1.0f);
    placement.velocityBlend = 1.0f - std::pow(keep, 30.0f * context.deltaTime);
    return true;
}

void VectorFieldModule::Update(ParticleData& particles, const UpdateContext& context) const
{
    Placement placement;
    if (!GetPlacement(context, placement))
    {
        return;
    }
    for (uint32_t i = 0; i < particles.count; ++i)
    {
        const Float3 uvw = placement.simulationToUvw.TransformPoint(particles.position[i]);
        if (!Inside(uvw.x, tileX) || !Inside(uvw.y, tileY) || !Inside(uvw.z, tileZ))
        {
            continue;
        }
        const Float3 force =
            placement.fieldToSimulation.Rotate(field->Sample(uvw, tileX, tileY, tileZ)) * intensity;
        Float3& velocity = particles.velocity[i];
        velocity = Lerp(velocity + force * context.deltaTime, force, placement.velocityBlend);
    }
}

// ---------------------------------------------------------------------------------------------
// GPU simulation: each Update module adds its part to the program the GPU runs.
// ---------------------------------------------------------------------------------------------

bool GravityModule::AppendToGpuSimulation(GpuSimulationDesc& desc, const UpdateContext& /*context*/) const
{
    desc.acceleration += acceleration;
    return true;
}

bool DragModule::AppendToGpuSimulation(GpuSimulationDesc& desc, const UpdateContext& context) const
{
    desc.damping *= std::exp(-std::max(drag, 0.0f) * context.deltaTime);
    return true;
}

bool LightModule::AppendToGpuSimulation(GpuSimulationDesc& desc, const UpdateContext& /*context*/) const
{
    if (desc.light)
    {
        return false; // one light module per GPU emitter
    }
    desc.light = GpuParticleLight{
        .color = color,
        .intensity = intensity,
        .radiusScale = radiusScale,
        .useParticleColor = useParticleColor,
        .maxLights = maxLights,
    };
    return true;
}

bool SizeOverLifeModule::AppendToGpuSimulation(GpuSimulationDesc& desc, const UpdateContext& /*context*/) const
{
    desc.sizeOverLife = curve; // the last one wins, as on the CPU
    return true;
}

bool ColorOverLifeModule::AppendToGpuSimulation(GpuSimulationDesc& desc, const UpdateContext& /*context*/) const
{
    desc.colorOverLife = gradient;
    return true;
}

bool RotationOverLifeModule::AppendToGpuSimulation(GpuSimulationDesc& desc, const UpdateContext& /*context*/) const
{
    if (desc.spin)
    {
        return false; // one spin per particle on the GPU
    }
    desc.spin = true;
    desc.minSpinSpeed = DegreesToRadians(speedDegrees.min);
    desc.maxSpinSpeed = DegreesToRadians(speedDegrees.max);
    desc.randomSpinDirection = randomDirection;
    desc.spinCurve = curve;
    return true;
}

bool SizeOverVelocityModule::AppendToGpuSimulation(GpuSimulationDesc& desc, const UpdateContext& /*context*/) const
{
    desc.stretch = true;
    desc.lengthPerSpeed = std::max(lengthPerSpeed, 0.0f);
    desc.maxStretch = std::max(maxStretch, 1.0f);
    return true;
}

bool VectorFieldModule::AppendToGpuSimulation(GpuSimulationDesc& desc, const UpdateContext& context) const
{
    if (desc.vectorFields.size() >= kMaxGpuVectorFields)
    {
        return false;
    }
    Placement placement;
    if (!GetPlacement(context, placement))
    {
        return true; // no field: nothing to do, on the GPU as well
    }
    desc.vectorFields.push_back({
        .field = field,
        .simulationToUvw = placement.simulationToUvw,
        .fieldToSimulation = Matrix4x4::FromTranslationRotationScale({}, placement.fieldToSimulation, 1.0f),
        .intensity = intensity,
        .velocityBlend = placement.velocityBlend,
        .tile = { tileX, tileY, tileZ },
    });
    return true;
}

void SizeOverVelocityModule::Update(ParticleData& particles, const UpdateContext& /*context*/) const
{
    const float secondsOfPath = std::max(lengthPerSpeed, 0.0f);
    const float longest = std::max(maxStretch, 1.0f);
    for (uint32_t i = 0; i < particles.count; ++i)
    {
        const float size = particles.size[i];
        if (size <= 0.0f)
        {
            particles.stretch[i] = 1.0f;
            continue;
        }
        const float length = size + Length(particles.velocity[i]) * secondsOfPath;
        particles.stretch[i] = std::min(length / size, longest);
    }
}

// ---------------------------------------------------------------------------------------------
// Reflection: parameter names and editor ranges.
// ---------------------------------------------------------------------------------------------

namespace {

constexpr FloatHint kSpeedHint = { 0.0f, 20.0f, 0.05f };
constexpr FloatHint kSizeHint = { 0.0f, 5.0f, 0.005f };
constexpr FloatHint kRadiusHint = { 0.0f, 5.0f, 0.01f };
constexpr FloatHint kSecondsHint = { 0.0f, 20.0f, 0.05f };

} // namespace

void SpawnRateModule::Reflect(ParameterVisitor& visitor)
{
    visitor.Float({ "rate", "Rate (per second)" }, rate, { 0.0f, 50000.0f, 1.0f });
}

void SpawnBurstModule::Reflect(ParameterVisitor& visitor)
{
    visitor.Float({ "time", "Time" }, time, kSecondsHint);
    visitor.UInt({ "count", "Count" }, count, 0, 1000000);
    visitor.Float({ "interval", "Interval (0 = once)" }, interval, kSecondsHint);
}

void ConeShapeModule::Reflect(ParameterVisitor& visitor)
{
    visitor.Float({ "angle", "Angle (degrees)" }, angleDegrees, { 0.0f, 180.0f, 1.0f });
    visitor.Float({ "radius", "Radius" }, radius, kRadiusHint);
    visitor.Range({ "speed", "Speed" }, speed, kSpeedHint);
}

void SphereShapeModule::Reflect(ParameterVisitor& visitor)
{
    visitor.Float({ "radius", "Radius" }, radius, kRadiusHint);
    visitor.Bool({ "surfaceOnly", "Surface only" }, surfaceOnly);
    visitor.Range({ "speed", "Speed" }, speed, kSpeedHint);
}

void OrbitLocationModule::Reflect(ParameterVisitor& visitor)
{
    visitor.Float({ "radius", "Radius" }, radius, kRadiusHint);
    visitor.Float({ "speed", "Speed (degrees/s)" }, speedDegrees, { -1080.0f, 1080.0f, 1.0f });
    visitor.UInt({ "waves", "Waves per turn" }, waves, 0, 32);
    visitor.Float({ "waveHeight", "Wave height" }, waveHeight, { 0.0f, 5.0f, 0.01f });
}

void InitLifetimeModule::Reflect(ParameterVisitor& visitor)
{
    visitor.Range({ "lifetime", "Lifetime (seconds)" }, lifetime, { 0.01f, 20.0f, 0.05f });
}

void InitSizeModule::Reflect(ParameterVisitor& visitor)
{
    visitor.Range({ "size", "Size" }, size, kSizeHint);
}

void InitColorModule::Reflect(ParameterVisitor& visitor)
{
    visitor.ColorValue({ "colorA", "Color A" }, colorA);
    visitor.ColorValue({ "colorB", "Color B" }, colorB);
}

void InitRotationModule::Reflect(ParameterVisitor& visitor)
{
    visitor.Range({ "angle", "Angle (degrees)" }, angleDegrees, { -360.0f, 360.0f, 1.0f });
}

void GravityModule::Reflect(ParameterVisitor& visitor)
{
    visitor.Vector({ "acceleration", "Acceleration" }, acceleration, { -50.0f, 50.0f, 0.1f });
}

void DragModule::Reflect(ParameterVisitor& visitor)
{
    visitor.Float({ "drag", "Drag" }, drag, { 0.0f, 20.0f, 0.05f });
}

void LightModule::Reflect(ParameterVisitor& visitor)
{
    visitor.ColorValue({ "color", "Color" }, color);
    visitor.Float({ "intensity", "Intensity" }, intensity, { 0.0f, 50.0f, 0.1f });
    visitor.Float({ "radiusScale", "Radius (x size)" }, radiusScale, { 0.0f, 50.0f, 0.1f });
    visitor.Bool({ "useParticleColor", "Use particle color" }, useParticleColor);
    visitor.UInt({ "maxLights", "Max lights" }, maxLights, 1, 32);
}

void SizeOverLifeModule::Reflect(ParameterVisitor& visitor)
{
    visitor.Curve({ "curve", "Size multiplier" }, curve, { 0.0f, 5.0f, 0.05f });
}

void ColorOverLifeModule::Reflect(ParameterVisitor& visitor)
{
    visitor.Gradient({ "gradient", "Color multiplier" }, gradient);
}

void RotationOverLifeModule::Reflect(ParameterVisitor& visitor)
{
    visitor.Range({ "speed", "Speed (degrees/s)" }, speedDegrees, { -720.0f, 720.0f, 1.0f });
    visitor.Bool({ "randomDirection", "Random direction" }, randomDirection);
    visitor.Curve({ "curve", "Speed multiplier" }, curve, { -5.0f, 5.0f, 0.05f });
}

void VectorFieldModule::Reflect(ParameterVisitor& visitor)
{
    visitor.VectorFieldValue({ "field", "Field" }, field);
    visitor.Float({ "intensity", "Intensity" }, intensity, { 0.0f, 50.0f, 0.1f });
    visitor.Float({ "tightness", "Tightness" }, tightness, { 0.0f, 1.0f, 0.01f });
    visitor.Float({ "scale", "Scale" }, scale, { 0.05f, 20.0f, 0.05f });
    visitor.Vector({ "offset", "Offset" }, offset, { -20.0f, 20.0f, 0.05f });
    visitor.Vector({ "rotation", "Rotation (degrees)" }, rotationDegrees, { -360.0f, 360.0f, 1.0f });
    visitor.Vector({ "rotationRate", "Rotation rate (degrees/s)" }, rotationRateDegrees, { -360.0f, 360.0f, 1.0f });
    visitor.Bool({ "tileX", "Tile X" }, tileX);
    visitor.Bool({ "tileY", "Tile Y" }, tileY);
    visitor.Bool({ "tileZ", "Tile Z" }, tileZ);
}

void SizeOverVelocityModule::Reflect(ParameterVisitor& visitor)
{
    visitor.Float({ "lengthPerSpeed", "Length per speed (s)" }, lengthPerSpeed, { 0.0f, 1.0f, 0.005f });
    visitor.Float({ "maxStretch", "Max stretch" }, maxStretch, { 1.0f, 50.0f, 0.5f });
}

// ---------------------------------------------------------------------------------------------
// Registry
// ---------------------------------------------------------------------------------------------

namespace {

template <typename T>
std::unique_ptr<EmitterModule> Create()
{
    return std::make_unique<T>();
}

template <typename T>
ModuleType Describe(std::string_view id, std::string_view description)
{
    const T prototype;
    return { id, prototype.GetTypeName(), prototype.GetStage(), &Create<T>, description };
}

} // namespace

std::span<const ModuleType> GetModuleTypes()
{
    static const ModuleType types[] = {
        Describe<SpawnRateModule>(
            "SpawnRate",
            "Emits particles continuously: rate particles per second. About rate x lifetime of them are alive at once; "
            "maxParticles must hold that many."),
        Describe<SpawnBurstModule>(
            "SpawnBurst",
            "Emits count particles at once at time, then again every interval seconds (0: only once). For explosions, "
            "impacts and pulses."),
        Describe<ConeShapeModule>(
            "ConeShape",
            "Starts particles on a disc of radius in the emitter's XZ plane and shoots them up along +Y within a cone of "
            "half-angle angle, at a random speed. Turn the emitter (rotation) to aim it elsewhere."),
        Describe<SphereShapeModule>(
            "SphereShape",
            "Starts particles inside a sphere of radius (or on its surface) and shoots them outwards at a random speed; "
            "a speed of 0 leaves them where they are."),
        Describe<OrbitLocationModule>(
            "OrbitLocation",
            "Starts particles at a point that circles in the emitter's XZ plane at speed degrees per second and bobs "
            "waves times per turn by waveHeight. Sets the position only, so it follows a shape module. With a Ribbon "
            "renderer it draws a circling trail."),
        Describe<InitLifetimeModule>(
            "InitLifetime",
            "How long each particle lives, in seconds, random between the two values. Without it: 1 second."),
        Describe<InitSizeModule>(
            "InitSize",
            "Size of each particle in world units (metres), random between the two values: the diameter of a sprite, "
            "the width of a ribbon, the scale of a mesh. Without it: 0.05."),
        Describe<InitColorModule>(
            "InitColor",
            "Color of each particle, random between colorA and colorB; it multiplies the texture. Without it: white."),
        Describe<InitRotationModule>(
            "InitRotation",
            "Starting angle of each particle in degrees, random between the two values. Makes textured sprites look less "
            "alike. No effect on sprites aligned to Velocity."),
        Describe<GravityModule>(
            "Gravity",
            "Constant acceleration in units per second squared: 0 -9.81 0 falls, a small positive Y makes smoke and "
            "flames rise."),
        Describe<DragModule>(
            "Drag",
            "Slows particles down exponentially: velocity x exp(-drag x time). Makes a fast burst stop softly."),
        Describe<SizeOverLifeModule>(
            "SizeOverLife",
            "Multiplies the starting size by a curve over the particle's life (time 0 is birth, 1 is death). Growing suits "
            "smoke, shrinking to 0 suits sparks and flames."),
        Describe<ColorOverLifeModule>(
            "ColorOverLife",
            "Multiplies the starting color by a gradient over the particle's life (time 0 is birth, 1 is death). End "
            "with alpha 0, or particles vanish abruptly; start with alpha 0 for a soft appearance."),
        Describe<RotationOverLifeModule>(
            "RotationOverLife",
            "Spins each particle at its own speed in degrees per second, scaled by a curve over its life; with "
            "randomDirection about half of them turn the other way."),
        Describe<SizeOverVelocityModule>(
            "SizeOverVelocity",
            "Stretches particles along their flight into streaks: length = size + speed x lengthPerSpeed, at most size x "
            "maxStretch. The renderer's alignment must be Velocity. Add it after SizeOverLife, Gravity and Drag."),
        Describe<VectorFieldModule>(
            "VectorField",
            "Pushes particles with a 3D field of vectors in a box of scale around offset: CurlNoise is swirling "
            "turbulence, Vortex is a tornado around +Y. tightness 0 is a force, 1 makes particles move exactly with "
            "the field at speed intensity. Outside the box nothing happens unless the axis is tiled."),
        Describe<LightModule>(
            "Light",
            "Makes up to maxLights of the particles light the floor, meshes and lit particles around them, as far as "
            "their size x radiusScale. Add it after the modules that change size and color. The whole scene shows 32 "
            "lights at most, so keep maxLights low (1 to 8)."),
    };
    return types;
}

const ModuleType* FindModuleType(std::string_view id)
{
    for (const ModuleType& type : GetModuleTypes())
    {
        if (type.id == id)
        {
            return &type;
        }
    }
    return nullptr;
}

const ModuleType* FindModuleType(const EmitterModule& module)
{
    for (const ModuleType& type : GetModuleTypes())
    {
        if (type.name == module.GetTypeName())
        {
            return &type;
        }
    }
    return nullptr;
}

} // namespace particles
