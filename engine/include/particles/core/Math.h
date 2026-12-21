#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace particles {

inline constexpr float kPi = std::numbers::pi_v<float>;

constexpr float DegreesToRadians(float degrees)
{
    return degrees * (kPi / 180.0f);
}

constexpr float RadiansToDegrees(float radians)
{
    return radians * (180.0f / kPi);
}

constexpr float Lerp(float a, float b, float t)
{
    return a + (b - a) * t;
}

// ---------------------------------------------------------------------------------------------
// Float3
// ---------------------------------------------------------------------------------------------

struct Float3
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr Float3& operator+=(const Float3& other)
    {
        x += other.x;
        y += other.y;
        z += other.z;
        return *this;
    }

    constexpr Float3& operator-=(const Float3& other)
    {
        x -= other.x;
        y -= other.y;
        z -= other.z;
        return *this;
    }

    constexpr Float3& operator*=(float scale)
    {
        x *= scale;
        y *= scale;
        z *= scale;
        return *this;
    }

    friend constexpr Float3 operator+(Float3 a, const Float3& b) { return a += b; }
    friend constexpr Float3 operator-(Float3 a, const Float3& b) { return a -= b; }
    friend constexpr Float3 operator-(const Float3& v) { return { -v.x, -v.y, -v.z }; }
    friend constexpr Float3 operator*(Float3 v, float scale) { return v *= scale; }
    friend constexpr Float3 operator*(float scale, Float3 v) { return v *= scale; }
};

constexpr float Dot(const Float3& a, const Float3& b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

constexpr Float3 Cross(const Float3& a, const Float3& b)
{
    return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

inline float Length(const Float3& v)
{
    return std::sqrt(Dot(v, v));
}

constexpr Float3 Lerp(const Float3& a, const Float3& b, float t)
{
    return { Lerp(a.x, b.x, t), Lerp(a.y, b.y, t), Lerp(a.z, b.z, t) };
}

// ---------------------------------------------------------------------------------------------
// Quat: unit quaternion rotation
// ---------------------------------------------------------------------------------------------

struct Quat
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;

    // `axis` must be normalized.
    static Quat FromAxisAngle(const Float3& axis, float radians)
    {
        const float s = std::sin(radians * 0.5f);
        return { axis.x * s, axis.y * s, axis.z * s, std::cos(radians * 0.5f) };
    }

    // Rotates around X, then Y, then Z.
    static Quat FromEulerDegrees(const Float3& degrees)
    {
        return FromAxisAngle({ 0.0f, 0.0f, 1.0f }, DegreesToRadians(degrees.z)) *
               FromAxisAngle({ 0.0f, 1.0f, 0.0f }, DegreesToRadians(degrees.y)) *
               FromAxisAngle({ 1.0f, 0.0f, 0.0f }, DegreesToRadians(degrees.x));
    }

    // The angles FromEulerDegrees takes for this rotation, each in [-180, 180]. Every rotation
    // has two sets, (x, y, z) and (x +- 180, 180 - y, z +- 180): this is the one that turns less
    // around X and Z, so (0, 140, 0) comes back as it went in and not as (180, 40, 180). At
    // Y = +-90 only X and Z together are defined, and X is returned as 0.
    Float3 ToEulerDegrees() const
    {
        // Rows of the rotation matrix Rz * Ry * Rx that the angles are read from.
        const float r00 = 1.0f - 2.0f * (y * y + z * z);
        const float r01 = 2.0f * (x * y - z * w);
        const float r10 = 2.0f * (x * y + z * w);
        const float r11 = 1.0f - 2.0f * (x * x + z * z);
        const float r20 = 2.0f * (x * z - y * w);
        const float r21 = 2.0f * (y * z + x * w);
        const float r22 = 1.0f - 2.0f * (x * x + y * y);
        const float angleY = std::asin(std::clamp(-r20, -1.0f, 1.0f));
        if (std::abs(r20) > 0.9999f)
        {
            return { 0.0f, RadiansToDegrees(angleY), RadiansToDegrees(std::atan2(-r01, r11)) };
        }
        Float3 degrees = { RadiansToDegrees(std::atan2(r21, r22)), RadiansToDegrees(angleY),
                           RadiansToDegrees(std::atan2(r10, r00)) };
        if (std::abs(degrees.x) > 90.0f && std::abs(degrees.z) > 90.0f)
        {
            degrees.x -= std::copysign(180.0f, degrees.x);
            degrees.y = std::copysign(180.0f, degrees.y) - degrees.y;
            degrees.z -= std::copysign(180.0f, degrees.z);
        }
        return degrees;
    }

    // a * b rotates by b first, then by a.
    friend constexpr Quat operator*(const Quat& a, const Quat& b)
    {
        return {
            a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z,
        };
    }

    constexpr Float3 Rotate(const Float3& v) const
    {
        const Float3 axis = { x, y, z };
        const Float3 t = 2.0f * Cross(axis, v);
        return v + w * t + Cross(axis, t);
    }

    // The inverse rotation of a unit quaternion.
    constexpr Quat Conjugate() const { return { -x, -y, -z, w }; }

    // Removes the drift that accumulates when rotations are composed many times.
    Quat Normalized() const
    {
        const float length = std::sqrt(x * x + y * y + z * z + w * w);
        return length > 0.0f ? Quat{ x / length, y / length, z / length, w / length } : Quat{};
    }
};

// ---------------------------------------------------------------------------------------------
// Color, sizes, ranges
// ---------------------------------------------------------------------------------------------

struct Color
{
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;

    // Component-wise product, e.g. a start color tinted by a gradient.
    friend constexpr Color operator*(const Color& x, const Color& y)
    {
        return { x.r * y.r, x.g * y.g, x.b * y.b, x.a * y.a };
    }
};

constexpr Color Lerp(const Color& a, const Color& b, float t)
{
    return { Lerp(a.r, b.r, t), Lerp(a.g, b.g, t), Lerp(a.b, b.b, t), Lerp(a.a, b.a, t) };
}

// Packs a color into 8-bit RGBA, byte order R, G, B, A in memory (Format::RGBA8Unorm).
constexpr uint32_t PackRGBA8(const Color& color)
{
    const auto toByte = [](float value) {
        return static_cast<uint32_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
    };
    return toByte(color.r) | (toByte(color.g) << 8) | (toByte(color.b) << 16) | (toByte(color.a) << 24);
}

struct Extent2D
{
    uint32_t width = 0;
    uint32_t height = 0;

    friend bool operator==(const Extent2D&, const Extent2D&) = default;
};

// A value picked uniformly between min and max; a single value when both are equal.
struct FloatRange
{
    float min = 0.0f;
    float max = 0.0f;

    constexpr FloatRange() = default;
    constexpr FloatRange(float value)
        : min(value)
        , max(value)
    {
    }
    constexpr FloatRange(float minValue, float maxValue)
        : min(minValue)
        , max(maxValue)
    {
    }
};

} // namespace particles
