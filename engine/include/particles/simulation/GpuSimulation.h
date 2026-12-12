#pragma once

#include "particles/core/Curve.h"
#include "particles/core/Math.h"
#include "particles/core/Matrix.h"
#include "particles/core/VectorField.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace particles {

// GPU emitters (EmitterAsset::simulationTarget = Gpu) keep their particles in GPU memory and
// move them there; the CPU never sees them again after their birth. The split:
// - CPU (EmitterInstance): Spawn modules decide how many particles are born, Initialize modules
//   set them up as for CPU emitters, and each newborn gets a free slot of the GPU storage. The
//   CPU knows when every particle dies (its lifetime is fixed at birth), so it frees slots and
//   counts particles without reading anything back.
// - Update modules describe themselves as GpuSimulationDesc, a fixed program the GPU runs for
//   every particle each step; modules that cannot (see UpdateModule::AppendToGpuSimulation) are
//   skipped and listed.
// - GPU (the renderer): moves the particles with that program, writes the newborns into their
//   slots, and draws them as sprites.

inline constexpr uint32_t kMaxGpuVectorFields = 4;

// A newborn particle as it goes to the GPU: one point of the spawn pass. 64 bytes.
struct GpuParticleSpawn
{
    float slot = 0.0f; // the slot index, exact as a float up to 2^24
    Float3 position;   // simulation space
    Float3 velocity;
    float rotation = 0.0f;
    float lifetime = 0.0f;
    float size = 0.0f;
    float seed = 0.0f; // the particle seed's low 24 bits, exact as a float
    float unused = 0.0f;
    Color color;
};
static_assert(sizeof(GpuParticleSpawn) == 64, "GpuParticleSpawn is a vertex of four float4 attributes");

// One vector field, placed for this step.
struct GpuVectorField
{
    std::shared_ptr<const VectorField> field;
    Matrix4x4 simulationToUvw;   // simulation space -> 0..1 inside the field's box
    Matrix4x4 fieldToSimulation; // turns field vectors into simulation space (rotation only)
    float intensity = 1.0f;
    float velocityBlend = 0.0f; // this step's share of "follow the field" (from tightness)
    bool tile[3] = { false, false, false };
};

// Light module of a GPU emitter: up to `maxLights` of its slots, spread evenly, are lights.
struct GpuParticleLight
{
    Color color;
    float intensity = 1.0f;
    float radiusScale = 1.0f;
    bool useParticleColor = true;
    uint32_t maxLights = 0;
};

// What the GPU does to every live particle in one step, in this order:
//   velocity += acceleration * dt
//   for each field f, inside its box: velocity = lerp(velocity + f * dt, f, velocityBlend)
//   velocity *= damping
//   rotation += spin(seed) * spinCurve(age / lifetime) * dt
//   position += velocity * dt;  age += dt
// and what the renderer applies when it draws, from the particle's age and velocity.
struct GpuSimulationDesc
{
    Float3 acceleration;
    float damping = 1.0f; // velocity multiplier for this step
    std::vector<GpuVectorField> vectorFields; // at most kMaxGpuVectorFields

    bool spin = false;
    float minSpinSpeed = 0.0f; // radians per second
    float maxSpinSpeed = 0.0f;
    bool randomSpinDirection = false;
    FloatCurve spinCurve;

    std::optional<FloatCurve> sizeOverLife;     // size = startSize * curve(age / lifetime)
    std::optional<ColorGradient> colorOverLife; // color = startColor * gradient(age / lifetime)

    bool stretch = false; // Size Over Velocity
    float lengthPerSpeed = 0.0f;
    float maxStretch = 1.0f;

    std::optional<GpuParticleLight> light;

    // Enabled Update modules the GPU cannot run (type names); they have no effect.
    std::vector<std::string_view> unsupportedModules;
};

// Everything the renderer needs from a GPU emitter, refreshed by each simulation step.
struct GpuEmitterState
{
    // Identifies the particle storage: a new id means new, empty storage (after a restart).
    uint64_t id = 0;
    // Counts the steps; the renderer runs each step once.
    uint64_t step = 0;
    float deltaTime = 0.0f; // of the last step
    uint32_t capacity = 0;  // slots, maxParticles
    // Slots [0, usedSlots) have held particles; the ones above have never been used.
    uint32_t usedSlots = 0;
    uint32_t aliveCount = 0;
    std::vector<GpuParticleSpawn> spawns; // born in the last step
    GpuSimulationDesc simulation;
};

} // namespace particles
