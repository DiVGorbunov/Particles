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
constexpr RendererType Describe()
{
    return { T::kTypeId, T::kTypeName, &Create<T> };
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
        Describe<SpriteRendererDesc>(),
        Describe<RibbonRendererDesc>(),
        Describe<MeshRendererDesc>(),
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
