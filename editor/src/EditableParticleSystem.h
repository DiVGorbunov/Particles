#pragma once

#include <particles/core/Math.h>
#include <particles/simulation/ParticleSystemAsset.h>

#include <memory>
#include <string>

namespace particles {
class ParticleSystemComponent;
class SceneObject;
} // namespace particles

// A particle system the editor can change: the scene object that plays it and the asset it
// plays, writable (the component only holds it as const).
struct EditableParticleSystem
{
    particles::SceneObject* object = nullptr;
    particles::ParticleSystemComponent* component = nullptr;
    std::shared_ptr<particles::ParticleSystemAsset> asset;

    // Editor-side copy of the object's name and placement, edited in the property table
    // and written back to the object (rotation as Euler angles, which a Quat cannot give back).
    std::string name;
    particles::Float3 position;
    particles::Float3 rotationDegrees;
};
