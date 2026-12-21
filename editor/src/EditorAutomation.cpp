#include "EditorAutomation.h"

#include "CinematicCamera.h"
#include "EngineHost.h"
#include "ImageLoader.h"
#include "ParticleSystemEditor.h"
#include "ViewportCameraController.h"

#include <particles/rhi/Device.h>
#include <particles/scene/CameraComponent.h>
#include <particles/scene/ParticleSystemComponent.h>
#include <particles/scene/SceneObject.h>
#include <particles/simulation/ParticleSystemXml.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#if defined(__EMSCRIPTEN__)
#include <emscripten/bind.h>
#endif

using namespace particles;

namespace {

EditorAutomation* s_automation = nullptr;

} // namespace

EditorAutomation::EditorAutomation(EngineHost& engineHost_, ParticleSystemEditor& editor_,
                                   ViewportCameraController& cameraController_, CinematicCamera& cinematicCamera_)
    : engineHost(engineHost_)
    , editor(editor_)
    , cameraController(cameraController_)
    , cinematicCamera(cinematicCamera_)
{
    s_automation = this;
}

EditorAutomation::~EditorAutomation()
{
    s_automation = nullptr;
}

#if defined(__EMSCRIPTEN__)

namespace {

using emscripten::val;

// Effects made by the MCP server's clients stand on a stage of their own, in front of the demo
// and far enough from it: seen from between the two, with the demo behind the camera.
constexpr float kStageZ = 26.0f;
constexpr float kStageSpacing = 9.0f;
constexpr float kStageYawDegrees = 180.0f;

Float3 FindStagePosition()
{
    // 0, then alternately to the right and to the left of what is there.
    for (int slot = 0;; ++slot)
    {
        const float side = slot % 2 == 0 ? 1.0f : -1.0f;
        const Float3 position = { side * kStageSpacing * static_cast<float>((slot + 1) / 2), 0.0f, kStageZ };
        const auto& systems = s_automation->editor.GetSystems();
        const bool taken = std::ranges::any_of(systems, [&](const EditableParticleSystem& system) {
            return Length(system.object->GetWorldTransform().position - position) < kStageSpacing * 0.5f;
        });
        if (!taken)
        {
            return position;
        }
    }
}

val ToArray(const Float3& value)
{
    val array = val::array();
    array.call<void>("push", value.x, value.y, value.z);
    return array;
}

// The application has started and its functions may be called.
bool IsReady()
{
    return s_automation != nullptr && s_automation->engineHost.IsRunning();
}

// [{ name, position: [x, y, z], emitters }]
val ListSystems()
{
    val list = val::array();
    for (const EditableParticleSystem& system : s_automation->editor.GetSystems())
    {
        val item = val::object();
        item.set("name", system.name);
        item.set("position", ToArray(system.position));
        item.set("emitters", static_cast<int>(system.asset->emitters.size()));
        list.call<void>("push", item);
    }
    return list;
}

// The system as XML, or an empty string if there is none of that name.
std::string SaveSystem(const std::string& name)
{
    const EditableParticleSystem* system = s_automation->editor.FindSystem(name);
    return system != nullptr ? SaveParticleSystemXml(*system->asset) : std::string();
}

// Plays the effect in the XML in place of the system called `replace`; if there is none, adds it
// at `position` ([x, y, z]) or, when that is null, on the stage. Returns { error } or
// { name, position, warnings, replaced }.
val LoadSystem(const std::string& xml, const std::string& replace, const val& position)
{
    val result = val::object();
    ParticleSystemLoadResult loaded = LoadParticleSystemXml(xml, GetImageDecoder());
    if (!loaded.asset)
    {
        result.set("error", loaded.error);
        return result;
    }

    ParticleSystemEditor& editor = s_automation->editor;
    EditableParticleSystem* system = editor.FindSystem(replace);
    result.set("replaced", system != nullptr);
    if (system != nullptr)
    {
        editor.ReplaceAsset(*system, std::move(loaded.asset));
    }
    else
    {
        const Float3 place = position.isArray()
                                 ? Float3{ position[0].as<float>(), position[1].as<float>(), position[2].as<float>() }
                                 : FindStagePosition();
        system = &editor.AddSystemAt(std::move(loaded.asset), place);
    }

    val warnings = val::array();
    for (const std::string& warning : loaded.warnings)
    {
        warnings.call<void>("push", warning);
    }
    result.set("name", system->name);
    result.set("position", ToArray(system->position));
    result.set("warnings", warnings);
    return result;
}

bool RemoveSystem(const std::string& name)
{
    EditableParticleSystem* system = s_automation->editor.FindSystem(name);
    if (system == nullptr)
    {
        return false;
    }
    s_automation->editor.DeleteSystem(*system);
    return true;
}

// Points the camera at a sphere around (x, y, z) in the system's space, so that it fits into the
// middle square of the viewport. `yaw` 0 is the front.
bool FrameSystem(const std::string& name, float x, float y, float z, float radius, float yaw, float pitch)
{
    const EditableParticleSystem* system = s_automation->editor.FindSystem(name);
    const Engine& engine = s_automation->engineHost.GetEngine();
    const CameraComponent* camera = engine.GetScene().FindCamera();
    if (system == nullptr || camera == nullptr || engine.GetDevice() == nullptr)
    {
        return false;
    }

    // The field of view is given for the height; in a tall viewport the width is the smaller side.
    const Extent2D extent = engine.GetDevice()->GetSwapchainExtent();
    const float aspect = extent.height > 0 ? static_cast<float>(extent.width) / static_cast<float>(extent.height) : 1.0f;
    const float halfFov = std::atan(std::tan(DegreesToRadians(camera->projection.verticalFovDegrees) * 0.5f) *
                                    std::min(aspect, 1.0f));

    s_automation->cinematicCamera.SetActive(false);
    ViewportCameraController::View view;
    view.pivot = system->object->GetWorldTransform().TransformPoint({ x, y, z });
    view.yawDegrees = kStageYawDegrees + yaw;
    view.pitchDegrees = pitch;
    view.distance = radius / std::sin(std::max(halfFov, 0.05f));
    s_automation->cameraController.SetView(view);
    return true;
}

bool RestartSystem(const std::string& name)
{
    const EditableParticleSystem* system = s_automation->editor.FindSystem(name);
    if (system == nullptr)
    {
        return false;
    }
    system->component->Restart();
    return true;
}

// Advances the scene by `deltaTime` and renders it. Several steps in one task are drawn without
// waiting for the browser's frames, so this works in a hidden tab too. Meant for taking pictures:
// the gizmo is left out.
void Step(float deltaTime)
{
    Engine& engine = s_automation->engineHost.GetEngine();
    bool& gizmoVisible = engine.GetScene().gizmo.visible;
    const bool wasVisible = std::exchange(gizmoVisible, false);
    engine.Step(deltaTime);
    gizmoVisible = wasVisible;
}

// Every system as a scene file (SceneFile.h).
std::string SaveScene()
{
    return s_automation->editor.SaveScene();
}

// Replaces every system with those of the scene file; false if it cannot be read.
bool OpenScene(const std::string& xml)
{
    return s_automation->editor.OpenScene(xml, QStringLiteral("from automation"));
}

// Shows a message at the bottom of the panel.
void Report(const std::string& message)
{
    emit s_automation->editor.MessageReported(QString::fromStdString(message));
}

} // namespace

// All but editorIsReady may be called only when it returns true.
EMSCRIPTEN_BINDINGS(particles_editor_automation)
{
    emscripten::function("editorIsReady", &IsReady);
    emscripten::function("editorListSystems", &ListSystems);
    emscripten::function("editorSaveSystem", &SaveSystem);
    emscripten::function("editorLoadSystem", &LoadSystem);
    emscripten::function("editorRemoveSystem", &RemoveSystem);
    emscripten::function("editorFrameSystem", &FrameSystem);
    emscripten::function("editorRestartSystem", &RestartSystem);
    emscripten::function("editorStep", &Step);
    emscripten::function("editorSaveScene", &SaveScene);
    emscripten::function("editorOpenScene", &OpenScene);
    emscripten::function("editorReport", &Report);
}

#endif
