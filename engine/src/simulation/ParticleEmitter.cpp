#include "simulation/ParticleEmitter.h"

#include <cmath>
#include <numbers>

namespace particles {

ParticleEmitter::ParticleEmitter(const EmitterSettings& settings, uint32_t seed)
    : m_settings(settings)
    , m_random(seed)
{
    m_particles.reserve(m_settings.maxParticles);
}

void ParticleEmitter::Update(float deltaSeconds)
{
    // Age and integrate; dead particles are swap-removed (order does not matter yet).
    for (size_t i = 0; i < m_particles.size();)
    {
        Particle& particle = m_particles[i];
        particle.age += deltaSeconds;
        if (particle.age >= particle.lifetime)
        {
            particle = m_particles.back();
            m_particles.pop_back();
            continue;
        }

        particle.velocity += m_settings.gravity * deltaSeconds;
        particle.position += particle.velocity * deltaSeconds;
        Evaluate(particle);
        ++i;
    }

    m_spawnAccumulator += m_settings.spawnRate * deltaSeconds;
    while (m_spawnAccumulator >= 1.0f && m_particles.size() < m_settings.maxParticles)
    {
        Spawn();
        m_spawnAccumulator -= 1.0f;
    }
    if (m_particles.size() >= m_settings.maxParticles)
    {
        m_spawnAccumulator = 0.0f; // do not burst once capacity frees up
    }
}

void ParticleEmitter::Spawn()
{
    constexpr float kDegreesToRadians = std::numbers::pi_v<float> / 180.0f;
    const float angle = std::numbers::pi_v<float> * 0.5f +
                        Random(-m_settings.spreadDegrees, m_settings.spreadDegrees) * kDegreesToRadians;
    const float speed = Random(m_settings.speedMin, m_settings.speedMax);

    Particle particle;
    particle.position = m_settings.origin;
    particle.velocity = { std::cos(angle) * speed, std::sin(angle) * speed };
    particle.lifetime = Random(m_settings.lifetimeMin, m_settings.lifetimeMax);
    Evaluate(particle);
    m_particles.push_back(particle);
}

void ParticleEmitter::Evaluate(Particle& particle) const
{
    const float t = particle.age / particle.lifetime;
    particle.size = Lerp(m_settings.sizeStart, m_settings.sizeEnd, t);
    particle.color = Lerp(m_settings.colorStart, m_settings.colorEnd, t);
}

float ParticleEmitter::Random(float min, float max)
{
    return std::uniform_real_distribution<float>(min, max)(m_random);
}

} // namespace particles
