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

// What a particle shows of a flipbook: `frame`, mixed with `next` by `blend` (0..1).
struct FrameSample
{
    uint32_t frame = 0;
    uint32_t next = 0;
    float blend = 0.0f;
};

// The flipbook frames a particle of this age shows. The GPU renderer has the same in GLSL.
inline FrameSample GetFrameSample(const SpriteAnimation& animation, uint32_t frameCount, float age, float lifetime)
{
    if (frameCount <= 1)
    {
        return {};
    }

    // The place in the sequence, in frames: frame k is shown alone at k.
    float position = 0.0f;
    const bool overLifetime = animation.timing == SpriteAnimationTiming::OverLifetime;
    if (overLifetime)
    {
        const float progress = std::clamp(age / lifetime, 0.0f, 1.0f);
        const float frames = std::max(animation.cycles, 0.0f) * static_cast<float>(frameCount);
        // The last moment of life shows the last frame instead of wrapping to the first.
        position = std::min(progress * frames, std::max(frames - 1.0f, 0.0f));
    }
    else
    {
        position = std::max(age * animation.framesPerSecond, 0.0f);
        if (!animation.loop)
        {
            position = std::min(position, static_cast<float>(frameCount - 1));
        }
    }

    const float whole = std::floor(position);
    FrameSample sample;
    sample.frame = static_cast<uint32_t>(static_cast<uint64_t>(whole) % frameCount);
    sample.next = sample.frame;
    if (animation.blendFrames)
    {
        // Past the last frame the sequence starts again; one that ends stops there with blend 0.
        sample.next = (sample.frame + 1) % frameCount;
        sample.blend = position - whole;
    }
    return sample;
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

// GLSL ES 3.00: one corner of a camera-facing sprite. Needs the FrameConstants block. The quad
// is expanded in view space, so it always faces the camera (or the sun, in the shadow pass,
// whose FrameConstants are the sun's); its X axis follows the velocity as seen on the view plane
// (screen X without one), turned by `rotation` (radians, counter-clockwise), and it is
// `stretch` times longer along it. Flying towards or away from the camera foreshortens the
// stretch. Lit sprites are shaded like a sphere bulging towards the camera: worldNormal.
//
// DistortionFrame: what the distortion pixel shader needs (vDistortion): the sprite's X axis on
// screen and the UV shift of a unit offset, `strength` times the sprite's size at its depth.
inline constexpr std::string_view kBillboardGlsl = R"(
struct Billboard
{
    vec4 clipPosition;
    vec2 screenAxisX;   // the sprite's X axis on screen, a unit vector (Y up)
    vec3 worldPosition; // of the corner
    vec3 worldNormal;
    // xyz: the particle's center, w: the radius of the sphere the puff is lit as. Shadows are read
    // on that sphere (center + normal * radius) rather than on the flat quad: the quad faces the
    // camera, so its points lie in front of or behind the puff's own density in the sun's view
    // depending on where the camera is, which cut every puff with a straight shadow line that
    // turned with the camera.
    vec4 shadowSphere;
};

Billboard MakeBillboard(vec3 worldPosition, vec3 worldVelocity, float stretch, float rotation, float size, vec2 corner)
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
    vec2 offset = (axisX * (corner.x * stretched) + axisY * corner.y) * size;
    viewPosition.xy += offset;

    // The view matrix is a rotation and a translation: its inverse rotation is the transpose.
    mat3 viewToWorld = transpose(mat3(uView));
    vec2 bulge = (axisX * corner.x + axisY * corner.y) * 2.0;

    Billboard billboard;
    billboard.clipPosition = uProjection * viewPosition;
    billboard.screenAxisX = axisX;
    billboard.worldPosition = worldPosition + viewToWorld * vec3(offset, 0.0);
    billboard.worldNormal = viewToWorld * normalize(vec3(bulge * 0.8, 1.0));
    // The quad spans `size`; the soft puff drawn on it is narrower.
    billboard.shadowSphere = vec4(worldPosition, size * 0.35);
    return billboard;
}

vec4 DistortionFrame(vec3 worldPosition, vec2 screenAxisX, float size, float strength)
{
    float depth = max(-(uView * vec4(worldPosition, 1.0)).z, 1e-3);
    vec2 uvPerUnit = 0.5 * vec2(uProjection[0][0], uProjection[1][1]) / depth;
    return vec4(screenAxisX, uvPerUnit * (size * strength));
}
)";

// Body of the sprite pixel shader (see MakePixelShaderSource): the texture times the particle
// color (linear, times the intensity), lit (LIT), cut out by alpha for opaque draws and faded
// near the scene for translucent ones (soft particles). The distortion variant writes the
// screen UV offset the sprite's texture asks for instead, the shadow density one its optical
// depth -ln(1 - alpha) (so that exp(-sum) is the product of the (1 - alpha) in front).
inline constexpr std::string_view kSpritePixelShaderBody = R"(
uniform sampler2D uSprite;

in vec2 vTexCoord;
in vec3 vNextFrame; // the flipbook's next frame, xy: its texture coordinates, z: its share
in vec4 vColor;
in vec4 vParams; // x: soft fade distance
#ifdef DISTORTION
in vec4 vDistortion; // xy: the sprite's X axis on screen, zw: UV shift of a unit offset
#endif
#ifdef LIT
in highp vec3 vWorldPosition;
in vec3 vWorldNormal;
in highp vec4 vShadowSphere; // see Billboard::shadowSphere
#endif

#ifdef OIT
layout(location = 0) out vec4 outColor;
layout(location = 1) out vec4 outWeight;
#else
out vec4 outColor;
#endif

// The flipbook frame mixed with the next one. Colors count by their alpha, so what a frame hides
// (alpha 0) does not tint the other; the result is not premultiplied, like the texture.
vec4 SampleSprite()
{
    vec4 current = texture(uSprite, vTexCoord);
    vec4 next = texture(uSprite, vNextFrame.xy);
    float currentShare = current.a * (1.0 - vNextFrame.z);
    float nextShare = next.a * vNextFrame.z;
    float alpha = currentShare + nextShare;
    return alpha > 0.0 ? vec4((current.rgb * currentShare + next.rgb * nextShare) / alpha, alpha)
                       : vec4(current.rgb, 0.0);
}

void main()
{
    vec4 texel = SampleSprite();
#if defined(DISTORTION)
    vec2 local = (texel.rg * 255.0 - 128.0) / 127.0 * (texel.a * vColor.a * SoftFade(vParams.x));
    vec2 axisY = vec2(-vDistortion.y, vDistortion.x);
    outColor = vec4((vDistortion.xy * local.x + axisY * local.y) * vDistortion.zw, 0.0, 0.0);
#elif defined(SHADOW_DENSITY)
    float density = -log(1.0 - min(texel.a * vColor.a, 0.98));
    // The sun's frame constants map the depth to the one of the moments (LightingConstants::
    // particleDepth).
    highp float depth = gl_FragCoord.z * uDepthParams.x + uDepthParams.y;
    outColor = vec4(density, density * depth, density * depth * depth, 0.0);
#else
    vec4 color = texel * vColor;
#ifdef LIT
    // The normal is normalized per pixel, so the shadow point follows a sphere, not a plane.
    vec3 normal = normalize(vWorldNormal);
    vec3 shadowPosition = vShadowSphere.xyz + normal * vShadowSphere.w;
    color.rgb = ApplyFog(color.rgb * VolumeLight(vWorldPosition, normal, shadowPosition), vWorldPosition);
#endif
#ifdef ALPHA_CUTOUT
    if (color.a < 0.5)
    {
        discard;
    }
    color.a = 1.0;
#else
    color.a *= SoftFade(vParams.x);
#endif
#ifdef OIT
    // Weight (McGuire and Bavoil, eq. 7): nearer layers count more, so the average leans
    // towards the front.
    float z = LinearDepth(gl_FragCoord.z);
    float weight = color.a * clamp(10.0 / (1e-5 + pow(z / 5.0, 2.0) + pow(z / 200.0, 6.0)), 1e-2, 300.0);
    outColor = vec4(color.rgb * (color.a * weight), color.a);
    outWeight = vec4(color.a * weight, 0.0, 0.0, 0.0);
#else
    outColor = color;
#endif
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
