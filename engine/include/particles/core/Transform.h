#pragma once

#include "particles/core/Math.h"
#include "particles/core/Matrix.h"

namespace particles {

// Position, rotation and uniform scale. Uniform scale keeps parent * child a valid Transform.
struct Transform
{
    Float3 position{};
    Quat rotation{};
    float scale = 1.0f;

    constexpr Float3 TransformPoint(const Float3& point) const { return position + rotation.Rotate(point * scale); }
    constexpr Float3 TransformVector(const Float3& vector) const { return rotation.Rotate(vector * scale); }

    // The same transform as a matrix: Translation * Rotation * Scale.
    constexpr Matrix4x4 ToMatrix() const { return Matrix4x4::FromTranslationRotationScale(position, rotation, scale); }

    // The transform that undoes this one: Inverse() * this is the identity.
    constexpr Transform Inverse() const
    {
        const Quat inverseRotation = rotation.Conjugate();
        const float inverseScale = 1.0f / scale;
        return { inverseRotation.Rotate(-position) * inverseScale, inverseRotation, inverseScale };
    }

    // Composes a child transform expressed in this (parent) space into this transform's space.
    friend constexpr Transform operator*(const Transform& parent, const Transform& child)
    {
        return { parent.TransformPoint(child.position), parent.rotation * child.rotation, parent.scale * child.scale };
    }
};

} // namespace particles
