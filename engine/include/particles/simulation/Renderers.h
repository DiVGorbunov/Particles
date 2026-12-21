#pragma once

#include "particles/core/Image.h"
#include "particles/core/Mesh.h"
#include "particles/simulation/Parameters.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string_view>

namespace particles {

// ---------------------------------------------------------------------------------------------
// Renderer types: how an emitter's particles are drawn (an emitter's "type data" in Unreal's
// Cascade). Each type is a RendererDesc subclass with its own parameters, listed in the
// registry below; the render side has one drawer per type, found by the type id
// (engine/src/render). Adding a type means a desc here, a registry entry and a drawer.
//
// Every type shares the same CPU simulation and its particle data. Particles are kept in spawn
// order (see ParticleData), so a type that connects them, like ribbons, needs nothing more.
// ---------------------------------------------------------------------------------------------

enum class BlendMode : uint8_t
{
    Additive,   // order-independent, for fire, sparks, glow
    AlphaBlend, // for smoke and dust; drawn back to front within an emitter
    // Solid: writes depth and needs no sorting; drawn before everything translucent. Pixels
    // whose alpha (texture times particle color) is below 0.5 are cut out.
    Opaque,
    // Invisible itself: bends what is behind it, like heat haze or a shock wave. The texture's
    // red and green channels are a 2D direction (0.5 = none; red to the particle's right, green
    // up), its alpha and the particle's alpha scale it. Sprites only (SupportsDistortion).
    Distortion,
};

class RendererDesc
{
public:
    virtual ~RendererDesc() = default;

    // Stable id of the type, used in saved files and to find the type's drawer.
    virtual std::string_view GetTypeId() const = 0;
    // The type's name in the editor.
    virtual std::string_view GetTypeName() const = 0;

    // Reports every editable parameter, the shared ones included (see ParameterVisitor).
    virtual void Reflect(ParameterVisitor& visitor) = 0;

    // Whether BlendMode::Distortion draws anything with this type.
    virtual bool SupportsDistortion() const { return false; }

    // Settings every type has; they carry over when an emitter switches to another type.
    BlendMode blendMode = BlendMode::Additive;
    // Multiplied by the particle color; nullptr draws the type's default (a soft dot for
    // sprites, a strip soft at its edges for ribbons, the mesh's own texture for meshes).
    std::shared_ptr<const Image> texture;
    // Brightness: multiplies the particle color, which is at most 1. The scene is rendered in
    // HDR, so above 1 a particle is brighter than white and glows (bloom).
    float intensity = 1.0f;
    // Soft particles (translucent sprites and ribbons): over this distance in front of opaque
    // geometry a particle fades out, so it meets the geometry without a hard edge. 0: off.
    float softFadeDistance = 0.0f;
    // Lit by the scene (LightingSettings): the sun with its shadows, the ambient light and
    // particle lights, instead of shown at full brightness; for smoke, dust and solid debris.
    // Sprites are shaded like soft spheres, and alpha-blended lit sprites cast soft shadows.
    // Sprites (CPU and GPU) and meshes; ribbons are never lit.
    bool lit = false;

protected:
    // A desc is copied only as its own type: through the base it would slice.
    RendererDesc() = default;
    RendererDesc(const RendererDesc&) = default;
    RendererDesc& operator=(const RendererDesc&) = default;
};

// ---------------------------------------------------------------------------------------------
// Sprite: one camera-facing quad per particle.
// ---------------------------------------------------------------------------------------------

enum class SpriteAnimationTiming : uint8_t
{
    FramesPerSecond, // `framesPerSecond` frames per second of particle age
    OverLifetime,    // the whole sequence `cycles` times over each particle's lifetime
};

// Flipbook: the sprite texture is a grid of equally sized frames, read left to right,
// top to bottom, and each particle plays them as it ages.
struct SpriteAnimation
{
    // Frame size in texture pixels; 0 uses the whole texture width / height (a single frame).
    uint32_t frameWidth = 0;
    uint32_t frameHeight = 0;
    // Number of frames to play; 0 = every frame of the grid. Lets a sheet end with empty cells.
    uint32_t frameCount = 0;

    SpriteAnimationTiming timing = SpriteAnimationTiming::FramesPerSecond;
    float framesPerSecond = 30.0f; // FramesPerSecond: playback speed
    bool loop = true;              // FramesPerSecond: wrap around, or hold the last frame
    float cycles = 1.0f;           // OverLifetime: how many times the sequence plays
    // Cross-fades every frame into the next one instead of switching. A slow flipbook (a puff of
    // smoke shows a frame for about 0.2 s) otherwise jumps; off for frames that must stay crisp.
    bool blendFrames = true;
};

enum class SpriteAlignment : uint8_t
{
    Camera,   // upright on screen, turned by the particle's rotation
    Velocity, // the sprite's X axis follows the velocity; needed for SizeOverVelocity streaks
};

class SpriteRendererDesc final : public RendererDesc
{
public:
    static constexpr std::string_view kTypeId = "Sprite";
    static constexpr std::string_view kTypeName = "Sprite";

    SpriteAlignment alignment = SpriteAlignment::Camera;
    SpriteAnimation animation;
    // BlendMode::Distortion: the largest shift of what is behind, as a fraction of the sprite's
    // size. Without a texture a sprite bends like a ring-shaped lens (a shock wave).
    float distortionStrength = 0.1f;

    std::string_view GetTypeId() const override { return kTypeId; }
    std::string_view GetTypeName() const override { return kTypeName; }
    void Reflect(ParameterVisitor& visitor) override;
    bool SupportsDistortion() const override { return true; }
};

// ---------------------------------------------------------------------------------------------
// Ribbon: the emitter's particles joined in spawn order into one strip that faces the camera,
// like a trail behind a moving source. Where the strip passes a particle, the particle's size
// is the strip's width and its color the strip's color.
// ---------------------------------------------------------------------------------------------

enum class RibbonTextureMode : uint8_t
{
    Stretch, // the texture's U spans the whole ribbon once, from the newest particle to the oldest
    Tile,    // the texture repeats every `tileLength` world units, starting at the newest particle
};

class RibbonRendererDesc final : public RendererDesc
{
public:
    static constexpr std::string_view kTypeId = "Ribbon";
    static constexpr std::string_view kTypeName = "Ribbon";

    // The texture's U runs along the ribbon, V across it.
    RibbonTextureMode textureMode = RibbonTextureMode::Stretch;
    float tileLength = 1.0f;
    // Extra points between two particles, on a smooth curve through them (Catmull-Rom), so
    // a ribbon of few particles still bends smoothly.
    uint32_t subdivisions = 2;

    std::string_view GetTypeId() const override { return kTypeId; }
    std::string_view GetTypeName() const override { return kTypeName; }
    void Reflect(ParameterVisitor& visitor) override;
};

// ---------------------------------------------------------------------------------------------
// Mesh: a copy of a mesh per particle, at the particle's position, scaled by its size, turned
// by its rotation and tinted by its color. Unlit: the texture times the color (and intensity),
// as for sprites.
// ---------------------------------------------------------------------------------------------

enum class MeshAlignment : uint8_t
{
    // The mesh's axes are those of the simulation space (the world, or the emitter for Local),
    // turned by the particle's rotation about the spin axis.
    SpaceAxes,
    // The mesh's Y axis points along the velocity; the rotation spins the mesh about it.
    Velocity,
};

enum class MeshSpinAxis : uint8_t
{
    Random, // an axis of its own for every particle, so they tumble each their own way
    X,      // the mesh's own axes
    Y,
    Z,
};

class MeshRendererDesc final : public RendererDesc
{
public:
    static constexpr std::string_view kTypeId = "Mesh";
    static constexpr std::string_view kTypeName = "Mesh";

    MeshRendererDesc() { blendMode = BlendMode::Opaque; }

    // nullptr draws a cube. RendererDesc::texture, when set, replaces the mesh's own albedo.
    std::shared_ptr<const Mesh> mesh;
    MeshAlignment alignment = MeshAlignment::SpaceAxes;
    // What the particle's rotation (Initial Rotation, Rotation Over Life) turns the mesh about,
    // with SpaceAxes alignment.
    MeshSpinAxis spinAxis = MeshSpinAxis::Random;

    std::string_view GetTypeId() const override { return kTypeId; }
    std::string_view GetTypeName() const override { return kTypeName; }
    void Reflect(ParameterVisitor& visitor) override;
};

// ---------------------------------------------------------------------------------------------
// Registry: every renderer type an emitter can use.
// ---------------------------------------------------------------------------------------------

struct RendererType
{
    std::string_view id;   // GetTypeId() of its descs: stable, used in saved files
    std::string_view name; // GetTypeName() of its descs, shown in the editor
    std::unique_ptr<RendererDesc> (*create)() = nullptr;
    std::string_view description; // as ModuleType::description
};

std::span<const RendererType> GetRendererTypes();

// The type with this id; nullptr if there is none.
const RendererType* FindRendererType(std::string_view id);

} // namespace particles
