#include "particles/simulation/ParticleSystemAsset.h"

#include <algorithm>
#include <string_view>

namespace particles {

namespace {

// Options in enum value order.
constexpr ChoiceOption kSimulationSpaceNames[] = { { "Local", "Local" }, { "World", "World" } };
constexpr ChoiceOption kSimulationTargetNames[] = { { "CPU", "CPU" }, { "GPU", "GPU" } };

// GPU emitters keep their particles in textures, so they can hold many more.
constexpr uint32_t kMaxParticlesLimit = 1000000;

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

void EmitterAsset::ReflectSettings(ParameterVisitor& visitor)
{
    visitor.Text({ "name", "Name" }, name);
    visitor.UInt({ "maxParticles", "Max particles" }, maxParticles, 1, kMaxParticlesLimit);
    visitor.Enum({ "simulationSpace", "Simulation space" }, simulationSpace, kSimulationSpaceNames);
    visitor.Enum({ "simulationTarget", "Simulation" }, simulationTarget, kSimulationTargetNames);
    visitor.Vector({ "offset", "Offset" }, offset, { -20.0f, 20.0f, 0.05f });
    visitor.Vector({ "rotation", "Rotation (degrees)" }, rotationDegrees, { -360.0f, 360.0f, 1.0f });
}

RendererDesc& EmitterAsset::ChangeRendererType(const RendererType& type)
{
    std::unique_ptr<RendererDesc> changed = type.create();
    changed->blendMode = renderer->blendMode;
    if (changed->blendMode == BlendMode::Distortion && !changed->SupportsDistortion())
    {
        changed->blendMode = BlendMode::Additive;
    }
    changed->texture = renderer->texture;
    changed->intensity = renderer->intensity;
    changed->softFadeDistance = renderer->softFadeDistance;
    changed->lit = renderer->lit;
    renderer = std::move(changed);
    return *renderer;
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
