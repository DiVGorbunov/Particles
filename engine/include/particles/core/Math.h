#pragma once

#include <algorithm>
#include <cstdint>

namespace particles {

struct Float2
{
    float x = 0.0f;
    float y = 0.0f;

    constexpr Float2& operator+=(const Float2& other)
    {
        x += other.x;
        y += other.y;
        return *this;
    }

    friend constexpr Float2 operator+(Float2 a, const Float2& b) { return a += b; }
    friend constexpr Float2 operator-(const Float2& a, const Float2& b) { return { a.x - b.x, a.y - b.y }; }
    friend constexpr Float2 operator*(const Float2& v, float s) { return { v.x * s, v.y * s }; }
    friend constexpr Float2 operator*(float s, const Float2& v) { return v * s; }
};

struct Color
{
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};

struct Extent2D
{
    uint32_t width = 0;
    uint32_t height = 0;

    friend bool operator==(const Extent2D&, const Extent2D&) = default;
};

constexpr float Lerp(float a, float b, float t)
{
    return a + (b - a) * t;
}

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

} // namespace particles
