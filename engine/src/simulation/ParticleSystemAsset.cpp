#include "particles/simulation/ParticleSystemAsset.h"

#include <algorithm>
#include <string_view>

namespace particles {

namespace {

// Options in enum value order.
constexpr ChoiceOption kSimulationSpaceNames[] = { { "Local", "Local" }, { "World", "World" } };
constexpr ChoiceOption kBlendModeNames[] = { { "Additive", "Additive" }, { "AlphaBlend", "Alpha blend" } };
constexpr ChoiceOption kAlignmentNames[] = { { "Camera", "Camera" }, { "Velocity", "Velocity" } };
constexpr ChoiceOption kTimingNames[] = { { "FramesPerSecond", "Frames per second" },
                                          { "OverLifetime", "Over lifetime" } };

template <typename Base>
EmitterModule* Append(std::vector<std::unique_ptr<Base>>& stack, std::unique_ptr<EmitterModule> module)
{
    // The stage says which base the module derives from.
    auto& added = stack.emplace_back(static_cast<Base*>(module.release()));
    return added.get();
}

template <typename Base>
bool Erase(std::vector<std::unique_ptr<Base>>& stack, const EmitterModule* module)
{
    return std::erase_if(stack, [module](const auto& item) { return item.get() == module; }) > 0;
}

} // namespace

void SpriteRendererDesc::Reflect(ParameterVisitor& visitor)
{
    visitor.Enum({ "blendMode", "Blend mode" }, blendMode, kBlendModeNames);
    visitor.Enum({ "alignment", "Alignment" }, alignment, kAlignmentNames);
    visitor.Texture({ "texture", "Texture" }, texture);
    visitor.UInt({ "frameWidth", "Frame width (px, 0 = all)" }, animation.frameWidth, 0, 8192);
    visitor.UInt({ "frameHeight", "Frame height (px, 0 = all)" }, animation.frameHeight, 0, 8192);
    visitor.UInt({ "frameCount", "Frame count (0 = all)" }, animation.frameCount, 0, 4096);
    visitor.Enum({ "playback", "Playback" }, animation.timing, kTimingNames);
    visitor.Float({ "framesPerSecond", "Frames per second" }, animation.framesPerSecond, { 0.0f, 120.0f, 1.0f });
    visitor.Bool({ "loop", "Loop" }, animation.loop);
    visitor.Float({ "cycles", "Cycles over lifetime" }, animation.cycles, { 0.0f, 20.0f, 0.1f });
}

void EmitterAsset::ReflectSettings(ParameterVisitor& visitor)
{
    visitor.Text({ "name", "Name" }, name);
    visitor.UInt({ "maxParticles", "Max particles" }, maxParticles, 1, 100000);
    visitor.Enum({ "simulationSpace", "Simulation space" }, simulationSpace, kSimulationSpaceNames);
    visitor.Vector({ "offset", "Offset" }, offset, { -20.0f, 20.0f, 0.05f });
    visitor.Vector({ "rotation", "Rotation (degrees)" }, rotationDegrees, { -360.0f, 360.0f, 1.0f });
}

EmitterModule* EmitterAsset::AddModule(std::unique_ptr<EmitterModule> module)
{
    if (!module)
    {
        return nullptr;
    }
    switch (module->GetStage())
    {
    case ModuleStage::Spawn:      return Append(spawnModules, std::move(module));
    case ModuleStage::Initialize: return Append(initializeModules, std::move(module));
    case ModuleStage::Update:     return Append(updateModules, std::move(module));
    }
    return nullptr;
}

bool EmitterAsset::RemoveModule(const EmitterModule* module)
{
    return Erase(spawnModules, module) || Erase(initializeModules, module) || Erase(updateModules, module);
}

} // namespace particles
