#pragma once

#include "particles/core/Math.h"

#include <cstdint>
#include <random>
#include <span>
#include <vector>

namespace particles {

struct Particle
{
    Float2 position;
    Float2 velocity;
    float age = 0.0f;
    float lifetime = 1.0f;
    // Current visual state, evaluated from age by the emitter every update.
    float size = 0.0f;
    Color color;
};

// World units: the viewport is 2 units tall (y from -1 to 1), centered on the origin.
struct EmitterSettings
{
    uint32_t maxParticles = 4000;
    float spawnRate = 500.0f; // particles per second

    Float2 origin = { 0.0f, -0.85f };
    float spreadDegrees = 22.0f; // half-angle of the emission cone around +Y
    float speedMin = 1.3f;
    float speedMax = 2.0f;
    Float2 gravity = { 0.0f, -1.6f };

    float lifetimeMin = 1.6f;
    float lifetimeMax = 2.4f;

    float sizeStart = 0.07f;
    float sizeEnd = 0.02f;
    Color colorStart = { 1.0f, 0.62f, 0.22f, 1.0f };
    Color colorEnd = { 0.35f, 0.3f, 1.0f, 0.0f };
};

// Simple CPU-simulated emitter: spawns at a constant rate, integrates velocity under
// gravity and interpolates size and color over each particle's lifetime.
class ParticleEmitter
{
public:
    explicit ParticleEmitter(const EmitterSettings& settings, uint32_t seed = 1);

    void Update(float deltaSeconds);

    std::span<const Particle> GetParticles() const { return m_particles; }
    const EmitterSettings& GetSettings() const { return m_settings; }

private:
    void Spawn();
    void Evaluate(Particle& particle) const;
    float Random(float min, float max);

    EmitterSettings m_settings;
    std::vector<Particle> m_particles;
    float m_spawnAccumulator = 0.0f;
    std::mt19937 m_random;
};

} // namespace particles
