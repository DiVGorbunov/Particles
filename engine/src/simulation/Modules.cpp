#include "particles/simulation/Modules.h"

#include "particles/core/Random.h"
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

void ConeShapeModule::Initialize(ParticleData& particles, uint32_t first, uint32_t count, Random& random) const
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

void SphereShapeModule::Initialize(ParticleData& particles, uint32_t first, uint32_t count, Random& random) const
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

void InitLifetimeModule::Initialize(ParticleData& particles, uint32_t first, uint32_t count, Random& random) const
{
    constexpr float kMinLifetime = 0.001f;
    for (uint32_t i = first; i < first + count; ++i)
    {
        particles.lifetime[i] = std::max(random.Range(lifetime), kMinLifetime);
    }
}

void InitSizeModule::Initialize(ParticleData& particles, uint32_t first, uint32_t count, Random& random) const
{
    for (uint32_t i = first; i < first + count; ++i)
    {
        particles.startSize[i] = random.Range(size);
    }
}

void InitColorModule::Initialize(ParticleData& particles, uint32_t first, uint32_t count, Random& random) const
{
    for (uint32_t i = first; i < first + count; ++i)
    {
        particles.startColor[i] = Lerp(colorA, colorB, random.NextFloat());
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

} // namespace particles
