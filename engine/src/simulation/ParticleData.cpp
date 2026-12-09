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

void ParticleData::Remove(uint32_t index)
{
    const uint32_t last = count - 1;
    if (index != last)
    {
        position[index] = position[last];
        velocity[index] = velocity[last];
        age[index] = age[last];
        lifetime[index] = lifetime[last];
        startSize[index] = startSize[last];
        size[index] = size[last];
        startColor[index] = startColor[last];
        color[index] = color[last];
        stretch[index] = stretch[last];
        rotation[index] = rotation[last];
        seed[index] = seed[last];
    }
    --count;
}

} // namespace particles
