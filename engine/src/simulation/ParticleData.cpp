#include "particles/simulation/ParticleData.h"

#include <algorithm>

namespace particles {

void ParticleData::SetCapacity(uint32_t capacity)
{
    count = 0;
    position.resize(capacity);
    velocity.resize(capacity);
    age.resize(capacity);
    lifetime.resize(capacity);
    startSize.resize(capacity);
    size.resize(capacity);
    startColor.resize(capacity);
    color.resize(capacity);
    stretch.resize(capacity);
    rotation.resize(capacity);
    seed.resize(capacity);
}

uint32_t ParticleData::Add(uint32_t requested)
{
    const uint32_t added = std::min(requested, GetCapacity() - count);
    for (uint32_t i = count; i < count + added; ++i)
    {
        position[i] = {};
        velocity[i] = {};
        age[i] = 0.0f;
        lifetime[i] = kDefaultLifetime;
        startSize[i] = kDefaultSize;
        size[i] = kDefaultSize;
        startColor[i] = kDefaultColor;
        color[i] = kDefaultColor;
        stretch[i] = kDefaultStretch;
        rotation[i] = kDefaultRotation;
        seed[i] = 0;
    }
    count += added;
    return added;
}

void ParticleData::RemoveExpired()
{
    // Compact in place: every survivor moves down over the expired particles before it.
    uint32_t kept = 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        if (age[i] >= lifetime[i])
        {
            continue;
        }
        if (kept != i)
        {
            Move(i, kept);
        }
        ++kept;
    }
    count = kept;
}

void ParticleData::Move(uint32_t from, uint32_t to)
{
    position[to] = position[from];
    velocity[to] = velocity[from];
    age[to] = age[from];
    lifetime[to] = lifetime[from];
    startSize[to] = startSize[from];
    size[to] = size[from];
    startColor[to] = startColor[from];
    color[to] = color[from];
    stretch[to] = stretch[from];
    rotation[to] = rotation[from];
    seed[to] = seed[from];
}

} // namespace particles
