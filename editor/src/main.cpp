#include "CinematicCamera.h"
#include "DemoScene.h"
#include "EngineHost.h"
#include "MainWindow.h"
#include "ViewportCameraController.h"
#include "ViewportGizmo.h"
#include "ViewportInput.h"

#include <particles/scene/CameraComponent.h>
#include <particles/scene/Scene.h>

#include <QApplication>

namespace {

// The <canvas> the engine renders into on the web; the host page places it next to the
// Qt UI container (see editor/web/index.html).
constexpr const char* kViewportCanvasSelector = "#viewport";

particles::rhi::SurfaceDesc CreateViewportSurface()
{
    particles::rhi::SurfaceDesc surface;
#if defined(__EMSCRIPTEN__)
    surface.canvasSelector = kViewportCanvasSelector;
#endif
    return surface;
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Particles Editor"));

    EngineHost engineHost;
    particles::Scene& scene = engineHost.GetEngine().GetScene();
    std::vector<EditableParticleSystem> systems = CreateDemoScene(scene);

    // The editor camera: a scene object with a camera component, navigated with the mouse.
    particles::SceneObject& cameraObject = scene.CreateObject("Editor Camera");
    cameraObject.AddComponent<particles::CameraComponent>();
    ViewportCameraController cameraController(cameraObject);
    // The flight over the demo's effects, started by a button of the window.
    CinematicCamera cinematicCamera(scene, cameraController, CreateDemoShots(systems));
    QObject::connect(&engineHost, &EngineHost::FrameStarting, &cinematicCamera, &CinematicCamera::Update);
    // The move gizmo of the selection in the panel (set by ParticleSystemEditor).
    ViewportGizmo gizmo(scene);
    ViewportInput viewportInput(kViewportCanvasSelector, cameraController, gizmo);

    particles::EngineDesc engineDesc;
    engineDesc.surface = CreateViewportSurface();
    engineHost.Start(engineDesc);

    MainWindow window(engineHost, gizmo, cinematicCamera, std::move(systems));
#if defined(__EMSCRIPTEN__)
    // Fill the page's Qt container element without window decorations.
    window.showFullScreen();
#else
    window.show();
#endif

    // On the web exec() hands control back to the browser and never returns,
    // while keeping this stack frame (and the objects above) alive.
    return QApplication::exec();
}
