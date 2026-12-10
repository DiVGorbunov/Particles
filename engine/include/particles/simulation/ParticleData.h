#pragma once

#include "particles/core/Math.h"

#include <cstdint>
#include <vector>

namespace particles {

// Particles of one emitter as a structure of arrays: one array per attribute, so modules
// loop over exactly the data they touch. Indices [0, count) are alive; every array is
// sized to the capacity.
//
// Particles stay in spawn order, oldest first: new ones are appended and removal keeps the
// order of the others. Renderers that connect particles (ribbons) rely on it.
//
// "start" attributes are set by Initialize modules; size and color are the current values,
// which "over life" modules derive from them. `stretch` is the particle's length along its
// velocity as a multiple of its size (1 = round sprite), set by SizeOverVelocityModule.
// `rotation` is the sprite's angle on screen in radians, counter-clockwise.
//
// `seed` is a random number the emitter gives every particle at birth. Update modules that
// vary per particle (a spin speed between two values, say) derive their values from it with
// ParticleRandom, so the values stay the same for the whole life without being stored.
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
    std::vector<float> rotation;
    std::vector<uint32_t> seed;

    // Values a new particle gets before Initialize modules run.
    static constexpr float kDefaultLifetime = 1.0f;
    static constexpr float kDefaultSize = 0.05f;
    static constexpr Color kDefaultColor = { 1.0f, 1.0f, 1.0f, 1.0f };
    static constexpr float kDefaultStretch = 1.0f;
    static constexpr float kDefaultRotation = 0.0f;

    uint32_t GetCapacity() const { return static_cast<uint32_t>(position.size()); }

    // Removes all particles and resizes the arrays.
    void SetCapacity(uint32_t capacity);

    // Appends up to `requested` particles with default values (seed 0); returns how many fit.
    // The new particles are [count before the call, count).
    uint32_t Add(uint32_t requested);

    // Removes the particles whose age has reached their lifetime; the others keep their order.
    void RemoveExpired();

    void Clear() { count = 0; }

private:
    // Copies every attribute of particle `from` over particle `to`.
    void Move(uint32_t from, uint32_t to);
};

} // namespace particles
