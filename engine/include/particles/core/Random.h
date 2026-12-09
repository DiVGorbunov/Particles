#pragma once

#include "particles/core/Math.h"

#include <cmath>
#include <cstdint>

namespace particles {

// Small deterministic generator (PCG32). Unlike std::uniform_*_distribution, the float
// conversion here is fixed, so a seed gives the same sequence on every platform.
class Random
{
public:
    explicit Random(uint64_t seed = 1) { Seed(seed); }

    void Seed(uint64_t seed)
    {
        m_state = 0;
        NextUInt();
        m_state += seed;
        NextUInt();
    }

    uint32_t NextUInt()
    {
        const uint64_t old = m_state;
        m_state = old * 6364136223846793005ULL + kIncrement;
        const auto xorShifted = static_cast<uint32_t>(((old >> 18u) ^ old) >> 27u);
        const auto rotation = static_cast<uint32_t>(old >> 59u);
        return (xorShifted >> rotation) | (xorShifted << ((32u - rotation) & 31u));
    }

    // Uniform in [0, 1).
    float NextFloat() { return static_cast<float>(NextUInt() >> 8) * (1.0f / 16777216.0f); }

    float Range(float min, float max) { return min + (max - min) * NextFloat(); }
    float Range(const FloatRange& range) { return Range(range.min, range.max); }

    // Uniformly distributed direction on the unit sphere.
    Float3 UnitVector()
    {
        const float z = Range(-1.0f, 1.0f);
        const float phi = Range(0.0f, 2.0f * kPi);
        const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
        return { r * std::cos(phi), r * std::sin(phi), z };
    }

private:
    static constexpr uint64_t kIncrement = 1442695040888963407ULL; // PCG default stream

    uint64_t m_state = 0;
};

// A stable random value in [0, 1) for a particle's seed (ParticleData::seed). Different
// `stream`s give independent values for the same seed: each module uses its own streams.
constexpr float ParticleRandom(uint32_t seed, uint32_t stream)
{
    // Murmur3 finalizer over the seed mixed with the stream.
    uint32_t hash = seed ^ (stream * 0x9E3779B9u);
    hash ^= hash >> 16;
    hash *= 0x85EBCA6Bu;
    hash ^= hash >> 13;
    hash *= 0xC2B2AE35u;
    hash ^= hash >> 16;
    return static_cast<float>(hash >> 8) * (1.0f / 16777216.0f);
}

} // namespace particles
