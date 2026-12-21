#include "particles/simulation/Renderers.h"

namespace particles {

namespace {

// Options in enum value order. Types without distortion offer the first three.
constexpr ChoiceOption kBlendModeNames[] = { { "Additive", "Additive" },
                                              { "AlphaBlend", "Alpha blend" },
                                              { "Opaque", "Opaque" },
                                              { "Distortion", "Distortion" } };
constexpr std::span<const ChoiceOption> kBlendModesWithoutDistortion = std::span(kBlendModeNames).first(3);

constexpr FloatHint kIntensityHint = { 0.0f, 20.0f, 0.05f };
constexpr FloatHint kSoftFadeHint = { 0.0f, 2.0f, 0.01f };
constexpr ChoiceOption kAlignmentNames[] = { { "Camera", "Camera" }, { "Velocity", "Velocity" } };
constexpr ChoiceOption kTimingNames[] = { { "FramesPerSecond", "Frames per second" },
                                          { "OverLifetime", "Over lifetime" } };
constexpr ChoiceOption kTextureModeNames[] = { { "Stretch", "Stretch over the ribbon" },
                                               { "Tile", "Tile by length" } };
constexpr ChoiceOption kMeshAlignmentNames[] = { { "SpaceAxes", "Simulation space axes" },
                                                 { "Velocity", "Velocity" } };
constexpr ChoiceOption kSpinAxisNames[] = { { "Random", "Random per particle" },
                                            { "X", "X" },
                                            { "Y", "Y" },
                                            { "Z", "Z" } };

template <typename T>
std::unique_ptr<RendererDesc> Create()
{
    return std::make_unique<T>();
}

template <typename T>
constexpr RendererType Describe(std::string_view description)
{
    return { T::kTypeId, T::kTypeName, &Create<T>, description };
}

} // namespace

void SpriteRendererDesc::Reflect(ParameterVisitor& visitor)
{
    visitor.Enum({ "blendMode", "Blend mode" }, blendMode, kBlendModeNames);
    visitor.Float({ "intensity", "Intensity (HDR)" }, intensity, kIntensityHint);
    visitor.Bool({ "lit", "Lit" }, lit);
    visitor.Float({ "softFadeDistance", "Soft fade distance" }, softFadeDistance, kSoftFadeHint);
    visitor.Float({ "distortionStrength", "Distortion strength" }, distortionStrength, { -1.0f, 1.0f, 0.01f });
    visitor.Enum({ "alignment", "Alignment" }, alignment, kAlignmentNames);
    visitor.Texture({ "texture", "Texture" }, texture);
    visitor.UInt({ "frameWidth", "Frame width (px, 0 = all)" }, animation.frameWidth, 0, 8192);
    visitor.UInt({ "frameHeight", "Frame height (px, 0 = all)" }, animation.frameHeight, 0, 8192);
    visitor.UInt({ "frameCount", "Frame count (0 = all)" }, animation.frameCount, 0, 4096);
    visitor.Enum({ "playback", "Playback" }, animation.timing, kTimingNames);
    visitor.Float({ "framesPerSecond", "Frames per second" }, animation.framesPerSecond, { 0.0f, 120.0f, 1.0f });
    visitor.Bool({ "loop", "Loop" }, animation.loop);
    visitor.Float({ "cycles", "Cycles over lifetime" }, animation.cycles, { 0.0f, 20.0f, 0.1f });
    visitor.Bool({ "blendFrames", "Blend frames" }, animation.blendFrames);
}

void RibbonRendererDesc::Reflect(ParameterVisitor& visitor)
{
    visitor.Enum({ "blendMode", "Blend mode" }, blendMode, kBlendModesWithoutDistortion);
    visitor.Float({ "intensity", "Intensity (HDR)" }, intensity, kIntensityHint);
    visitor.Float({ "softFadeDistance", "Soft fade distance" }, softFadeDistance, kSoftFadeHint);
    visitor.Texture({ "texture", "Texture" }, texture);
    visitor.Enum({ "textureMode", "Texture along the ribbon" }, textureMode, kTextureModeNames);
    visitor.Float({ "tileLength", "Tile length" }, tileLength, { 0.01f, 20.0f, 0.01f });
    visitor.UInt({ "subdivisions", "Subdivisions" }, subdivisions, 0, 16);
}

void MeshRendererDesc::Reflect(ParameterVisitor& visitor)
{
    visitor.Enum({ "blendMode", "Blend mode" }, blendMode, kBlendModesWithoutDistortion);
    visitor.Float({ "intensity", "Intensity (HDR)" }, intensity, kIntensityHint);
    visitor.Bool({ "lit", "Lit" }, lit);
    visitor.MeshValue({ "mesh", "Mesh" }, mesh);
    visitor.Texture({ "texture", "Texture" }, texture);
    visitor.Enum({ "alignment", "Alignment" }, alignment, kMeshAlignmentNames);
    visitor.Enum({ "spinAxis", "Spin axis" }, spinAxis, kSpinAxisNames);
}

std::span<const RendererType> GetRendererTypes()
{
    static constexpr RendererType types[] = {
        Describe<SpriteRendererDesc>(
            "One quad per particle, facing the camera. Without a texture it is a soft round dot. A texture may be a "
            "flipbook: a grid of frames of frameWidth x frameHeight pixels. blendMode Additive is for fire, sparks and "
            "glow, AlphaBlend for smoke and dust, Opaque cuts out by alpha, Distortion bends what is behind (heat haze, "
            "shock waves). intensity above 1 glows. lit shades it by the scene's lights (smoke, dust). alignment "
            "Velocity turns the sprite along its flight, needed for streaks with SizeOverVelocity."),
        Describe<RibbonRendererDesc>(
            "Joins the emitter's particles in spawn order into one strip facing the camera, like the trail behind a "
            "moving source. A particle's size is the strip's width there. Use it with OrbitLocation or a moving "
            "source, a steady SpawnRate and World simulation space."),
        Describe<MeshRendererDesc>(
            "A solid 3D model per particle, scaled by the particle's size, turned by its rotation and tinted by its "
            "color: debris, shards, stones. Without a mesh it draws cubes. Usually Opaque and lit. CPU emitters only."),
    };
    return types;
}

const RendererType* FindRendererType(std::string_view id)
{
    for (const RendererType& type : GetRendererTypes())
    {
        if (type.id == id)
        {
            return &type;
        }
    }
    return nullptr;
}

} // namespace particles
