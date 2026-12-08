#pragma once

#include "particles/core/Math.h"

#include <cstdint>
#include <vector>

namespace particles {

// Particles of one emitter as a structure of arrays: one array per attribute, so modules
// loop over exactly the data they touch. Indices [0, count) are alive; every array is
// sized to the capacity.
//
// "start" attributes are set by Initialize modules; size and color are the current values,
// which "over life" modules derive from them. `stretch` is the particle's length along its
// velocity as a multiple of its size (1 = round sprite), set by SizeOverVelocityModule.
struct ParticleData
{
    uint32_t count = 0;

    std::vector<Float3> position;
    std::vector<Float3> velocity;
    std::vector<float> age;
    std::vector<float> lifetime;
    std::vector<float> startSize;
    std::vector<float> size;
    std::vector<Color> startColor;
    std::vector<Color> color;
    std::vector<float> stretch;

    // Values a new particle gets before Initialize modules run.
    static constexpr float kDefaultLifetime = 1.0f;
    static constexpr float kDefaultSize = 0.05f;
    static constexpr Color kDefaultColor = { 1.0f, 1.0f, 1.0f, 1.0f };
    static constexpr float kDefaultStretch = 1.0f;

    uint32_t GetCapacity() const { return static_cast<uint32_t>(position.size()); }

    // Removes all particles and resizes the arrays.
    void SetCapacity(uint32_t capacity);

    // Appends up to `requested` particles with default values; returns how many fit.
    // The new particles are [count before the call, count).
    uint32_t Add(uint32_t requested);

    // Removes a particle by moving the last one into its place.
    void Remove(uint32_t index);

    void Clear() { count = 0; }
};

} // namespace particles
