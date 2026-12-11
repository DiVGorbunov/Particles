#pragma once

#include "particles/core/Image.h"
#include "particles/simulation/Renderers.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

// What the CPU sprite renderer (SpriteRenderer) and the GPU one (GpuParticleRenderer) share:
// flipbook layout, the default sprites and shader code.

namespace particles {

// How a sprite texture splits into flipbook frames.
struct FrameLayout
{
    uint32_t columns = 1;
    uint32_t frameCount = 1;
    float frameU = 1.0f; // frame size in UV
    float frameV = 1.0f;
};

inline FrameLayout GetFrameLayout(const SpriteAnimation& animation, const Image& image)
{
    const uint32_t frameWidth = animation.frameWidth > 0 ? std::min(animation.frameWidth, image.width) : image.width;
    const uint32_t frameHeight =
        animation.frameHeight > 0 ? std::min(animation.frameHeight, image.height) : image.height;

    FrameLayout layout;
    layout.columns = image.width / frameWidth;
    const uint32_t rows = image.height / frameHeight;
    const uint32_t cells = layout.columns * rows;
    layout.frameCount = animation.frameCount > 0 ? std::min(animation.frameCount, cells) : cells;
    layout.frameU = static_cast<float>(frameWidth) / static_cast<float>(image.width);
    layout.frameV = static_cast<float>(frameHeight) / static_cast<float>(image.height);
    return layout;
}

// The flipbook frame a particle of this age shows. The GPU renderer has the same in GLSL.
inline uint32_t GetFrameIndex(const SpriteAnimation& animation, uint32_t frameCount, float age, float lifetime)
{
    if (frameCount <= 1)
    {
        return 0;
    }

    if (animation.timing == SpriteAnimationTiming::OverLifetime)
    {
        const float progress = std::clamp(age / lifetime, 0.0f, 1.0f);
        const float frames = std::max(animation.cycles, 0.0f) * static_cast<float>(frameCount);
        // The last moment of life shows the last frame instead of wrapping to the first.
        const float frame = std::min(progress * frames, std::max(frames - 1.0f, 0.0f));
        return static_cast<uint32_t>(frame) % frameCount;
    }

    const auto frame = static_cast<uint64_t>(std::max(age * animation.framesPerSecond, 0.0f));
    return animation.loop ? static_cast<uint32_t>(frame % frameCount)
                          : static_cast<uint32_t>(std::min<uint64_t>(frame, frameCount - 1));
}

inline constexpr uint32_t kDefaultSpriteSize = 64;

// Sprite for emitters without a texture: white with a soft round alpha falloff, 1 at the
// center and 0 at the inscribed circle. RGBA8, kDefaultSpriteSize square.
inline std::vector<uint8_t> BuildDefaultSprite()
{
    std::vector<uint8_t> pixels(kDefaultSpriteSize * kDefaultSpriteSize * 4);
    for (uint32_t y = 0; y < kDefaultSpriteSize; ++y)
    {
        for (uint32_t x = 0; x < kDefaultSpriteSize; ++x)
        {
            const float u = (static_cast<float>(x) + 0.5f) / kDefaultSpriteSize - 0.5f;
            const float v = (static_cast<float>(y) + 0.5f) / kDefaultSpriteSize - 0.5f;
            const float falloff = std::clamp(1.0f - std::sqrt(u * u + v * v) * 2.0f, 0.0f, 1.0f);
            uint8_t* pixel = &pixels[(y * kDefaultSpriteSize + x) * 4];
            pixel[0] = pixel[1] = pixel[2] = 255;
            pixel[3] = static_cast<uint8_t>(falloff * falloff * 255.0f + 0.5f);
        }
    }
    return pixels;
}

inline constexpr uint32_t kDefaultDistortionSize = 64;

// Distortion sprite for emitters without a texture: a ring-shaped lens, like a shock wave. The
// offset (see BlendMode::Distortion) points away from the center, strongest halfway between the
// inscribed circle's middle and its edge, zero inside half the radius and at the edge. RGBA8,
// read linearly (not sRGB), kDefaultDistortionSize square.
inline std::vector<uint8_t> BuildDefaultDistortionSprite()
{
    constexpr float kPi = 3.14159265f;
    std::vector<uint8_t> pixels(kDefaultDistortionSize * kDefaultDistortionSize * 4);
    for (uint32_t y = 0; y < kDefaultDistortionSize; ++y)
    {
        for (uint32_t x = 0; x < kDefaultDistortionSize; ++x)
        {
            // The sprite's own axes: X to the right, Y up (texture rows go down).
            const float px = ((static_cast<float>(x) + 0.5f) / kDefaultDistortionSize) * 2.0f - 1.0f;
            const float py = 1.0f - ((static_cast<float>(y) + 0.5f) / kDefaultDistortionSize) * 2.0f;
            const float r = std::sqrt(px * px + py * py);
            const float ring = std::sin(kPi * std::clamp((r - 0.5f) / 0.5f, 0.0f, 1.0f));
            const float dx = r > 1e-4f ? px / r * ring : 0.0f;
            const float dy = r > 1e-4f ? py / r * ring : 0.0f;
            uint8_t* pixel = &pixels[(y * kDefaultDistortionSize + x) * 4];
            // 128 is no offset: the shader maps 0..255 to (v - 128) / 127.
            pixel[0] = static_cast<uint8_t>(std::lround(128.0f + 127.0f * dx));
            pixel[1] = static_cast<uint8_t>(std::lround(128.0f + 127.0f * dy));
            pixel[2] = 128;
            pixel[3] = 255;
        }
    }
    return pixels;
}

// GLSL ES 3.00: the clip-space position of one corner of a camera-facing sprite. Needs the
// FrameConstants block. The quad is expanded in view space, so it always faces the camera; its
// X axis follows the velocity as seen on the view plane (screen X without one), turned by
// `rotation` (radians, counter-clockwise), and it is `stretch` times longer along it. Flying
// towards or away from the camera foreshortens the stretch. `screenAxisX` receives the X axis
// on screen (a unit vector, Y up).
//
// DistortionFrame: what the distortion pixel shader needs (vDistortion): the sprite's X axis on
// screen and the UV shift of a unit offset, `strength` times the sprite's size at its depth.
inline constexpr std::string_view kBillboardGlsl = R"(
vec4 BillboardCorner(vec3 worldPosition, vec3 worldVelocity, float stretch, float rotation, float size, vec2 corner,
                     out vec2 screenAxisX)
{
    vec4 viewPosition = uView * vec4(worldPosition, 1.0);
    vec3 viewVelocity = mat3(uView) * worldVelocity;
    float speed = length(viewVelocity);
    float planarSpeed = length(viewVelocity.xy);
    vec2 axisX = planarSpeed > 1e-6 ? viewVelocity.xy / planarSpeed : vec2(1.0, 0.0);
    float c = cos(rotation);
    float s = sin(rotation);
    axisX = vec2(c * axisX.x - s * axisX.y, s * axisX.x + c * axisX.y);
    vec2 axisY = vec2(-axisX.y, axisX.x);
    float facing = speed > 1e-6 ? planarSpeed / speed : 0.0;
    float stretched = 1.0 + (stretch - 1.0) * facing;
    viewPosition.xy += (axisX * (corner.x * stretched) + axisY * corner.y) * size;
    screenAxisX = axisX;
    return uProjection * viewPosition;
}

vec4 DistortionFrame(vec3 worldPosition, vec2 screenAxisX, float size, float strength)
{
    float depth = max(-(uView * vec4(worldPosition, 1.0)).z, 1e-3);
    vec2 uvPerUnit = 0.5 * vec2(uProjection[0][0], uProjection[1][1]) / depth;
    return vec4(screenAxisX, uvPerUnit * (size * strength));
}
)";

// Body of the sprite pixel shader (see MakePixelShaderSource): the texture times the particle
// color (linear, times the intensity), cut out by alpha for opaque draws and faded near the
// scene for translucent ones (soft particles). The distortion variant writes the screen UV
// offset the sprite's texture asks for instead.
inline constexpr std::string_view kSpritePixelShaderBody = R"(
uniform sampler2D uSprite;

in vec2 vTexCoord;
in vec4 vColor;
in vec4 vParams; // x: soft fade distance
#ifdef DISTORTION
in vec4 vDistortion; // xy: the sprite's X axis on screen, zw: UV shift of a unit offset
#endif

out vec4 outColor;

void main()
{
    vec4 texel = texture(uSprite, vTexCoord);
#ifdef DISTORTION
    vec2 local = (texel.rg * 255.0 - 128.0) / 127.0 * (texel.a * vColor.a * SoftFade(vParams.x));
    vec2 axisY = vec2(-vDistortion.y, vDistortion.x);
    outColor = vec4((vDistortion.xy * local.x + axisY * local.y) * vDistortion.zw, 0.0, 0.0);
#else
    vec4 color = texel * vColor;
#ifdef ALPHA_CUTOUT
    if (color.a < 0.5)
    {
        discard;
    }
    color.a = 1.0;
#else
    color.a *= SoftFade(vParams.x);
#endif
    outColor = color;
#endif
}
)";

// "#version 300 es", then each part in order.
inline std::string JoinGlsl(std::initializer_list<std::string_view> parts)
{
    std::string source = "#version 300 es\n";
    for (const std::string_view part : parts)
    {
        source += part;
    }
    return source;
}

} // namespace particles
