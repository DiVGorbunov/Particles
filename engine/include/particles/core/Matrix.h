#pragma once

#include "particles/core/Math.h"

#include <cmath>
#include <cstdint>

namespace particles {

// Clip-space depth range a projection maps the near..far planes to. The RHI reports which
// one the device uses (rhi::DeviceCaps::clipSpaceDepthZeroToOne).
enum class ClipDepthRange : uint8_t
{
    NegativeOneToOne, // OpenGL / WebGL
    ZeroToOne,        // Direct3D, Vulkan, WebGPU
};

// 4x4 matrix for column vectors: v' = M * v, and A * B applies B first.
// Stored column by column, the memory layout of a GLSL mat4 and of an HLSL float4x4 with
// the default column_major packing, so it can be copied into constant buffers as is.
//
// Engine conventions: right-handed world, +Y up; a camera looks along its local -Z.
struct Matrix4x4
{
    // columns[c][r]: column c, row r. Identity by default.
    float columns[4][4] = {
        { 1.0f, 0.0f, 0.0f, 0.0f },
        { 0.0f, 1.0f, 0.0f, 0.0f },
        { 0.0f, 0.0f, 1.0f, 0.0f },
        { 0.0f, 0.0f, 0.0f, 1.0f },
    };

    static constexpr Matrix4x4 Identity() { return {}; }

    static constexpr Matrix4x4 Translation(const Float3& offset)
    {
        Matrix4x4 result;
        result.columns[3][0] = offset.x;
        result.columns[3][1] = offset.y;
        result.columns[3][2] = offset.z;
        return result;
    }

    // Translation * Rotation * Scale with a uniform scale.
    static constexpr Matrix4x4 FromTranslationRotationScale(const Float3& translation, const Quat& rotation,
                                                            float scale)
    {
        const Float3 axisX = rotation.Rotate({ scale, 0.0f, 0.0f });
        const Float3 axisY = rotation.Rotate({ 0.0f, scale, 0.0f });
        const Float3 axisZ = rotation.Rotate({ 0.0f, 0.0f, scale });

        Matrix4x4 result;
        result.SetColumn(0, axisX, 0.0f);
        result.SetColumn(1, axisY, 0.0f);
        result.SetColumn(2, axisZ, 0.0f);
        result.SetColumn(3, translation, 1.0f);
        return result;
    }

    // Right-handed perspective projection looking along -Z.
    static Matrix4x4 Perspective(float verticalFovRadians, float aspectRatio, float nearPlane, float farPlane,
                                 ClipDepthRange depthRange)
    {
        const float focalLength = 1.0f / std::tan(verticalFovRadians * 0.5f);
        const float depthScale = 1.0f / (nearPlane - farPlane);

        Matrix4x4 result;
        result.columns[0][0] = focalLength / aspectRatio;
        result.columns[1][1] = focalLength;
        result.columns[2][3] = -1.0f; // w_clip = -z_view
        result.columns[3][3] = 0.0f;
        if (depthRange == ClipDepthRange::ZeroToOne)
        {
            result.columns[2][2] = farPlane * depthScale;
            result.columns[3][2] = nearPlane * farPlane * depthScale;
        }
        else
        {
            result.columns[2][2] = (farPlane + nearPlane) * depthScale;
            result.columns[3][2] = 2.0f * nearPlane * farPlane * depthScale;
        }
        return result;
    }

    friend constexpr Matrix4x4 operator*(const Matrix4x4& a, const Matrix4x4& b)
    {
        Matrix4x4 result;
        for (int column = 0; column < 4; ++column)
        {
            for (int row = 0; row < 4; ++row)
            {
                float sum = 0.0f;
                for (int k = 0; k < 4; ++k)
                {
                    sum += a.columns[k][row] * b.columns[column][k];
                }
                result.columns[column][row] = sum;
            }
        }
        return result;
    }

    // Affine transforms of a point (w = 1) and a direction (w = 0).
    constexpr Float3 TransformPoint(const Float3& point) const
    {
        return GetColumn(0) * point.x + GetColumn(1) * point.y + GetColumn(2) * point.z + GetColumn(3);
    }

    constexpr Float3 TransformVector(const Float3& vector) const
    {
        return GetColumn(0) * vector.x + GetColumn(1) * vector.y + GetColumn(2) * vector.z;
    }

    // The xyz part of a column: the local X, Y, Z axes and the translation of an affine transform.
    constexpr Float3 GetColumn(int column) const
    {
        return { columns[column][0], columns[column][1], columns[column][2] };
    }

    constexpr void SetColumn(int column, const Float3& xyz, float w)
    {
        columns[column][0] = xyz.x;
        columns[column][1] = xyz.y;
        columns[column][2] = xyz.z;
        columns[column][3] = w;
    }
};

static_assert(sizeof(Matrix4x4) == 64, "Matrix4x4 is uploaded to GPU constant buffers as 16 floats");

} // namespace particles
