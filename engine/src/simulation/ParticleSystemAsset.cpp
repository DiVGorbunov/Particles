#include "particles/simulation/ParticleSystemAsset.h"

#include <algorithm>
#include <string_view>

namespace particles {

namespace {

constexpr std::string_view kSimulationSpaceNames[] = { "Local", "World" };
constexpr std::string_view kBlendModeNames[] = { "Additive", "Alpha blend" };
constexpr std::string_view kAlignmentNames[] = { "Camera", "Velocity" };
constexpr std::string_view kTimingNames[] = { "Frames per second", "Over lifetime" };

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
    visitor.Enum("Blend mode", blendMode, kBlendModeNames);
    visitor.Enum("Alignment", alignment, kAlignmentNames);
    visitor.Texture("Texture", texture);
    visitor.UInt("Frame width (px, 0 = all)", animation.frameWidth, 0, 8192);
    visitor.UInt("Frame height (px, 0 = all)", animation.frameHeight, 0, 8192);
    visitor.UInt("Frame count (0 = all)", animation.frameCount, 0, 4096);
    visitor.Enum("Playback", animation.timing, kTimingNames);
    visitor.Float("Frames per second", animation.framesPerSecond, { 0.0f, 120.0f, 1.0f });
    visitor.Bool("Loop", animation.loop);
    visitor.Float("Cycles over lifetime", animation.cycles, { 0.0f, 20.0f, 0.1f });
}

void EmitterAsset::ReflectSettings(ParameterVisitor& visitor)
{
    visitor.Text("Name", name);
    visitor.UInt("Max particles", maxParticles, 1, 100000);
    visitor.Enum("Simulation space", simulationSpace, kSimulationSpaceNames);
    visitor.Vector("Offset", offset, { -20.0f, 20.0f, 0.05f });
    visitor.Vector("Rotation (degrees)", rotationDegrees, { -360.0f, 360.0f, 1.0f });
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
