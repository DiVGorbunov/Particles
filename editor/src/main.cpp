#include "DemoScene.h"
#include "EngineHost.h"
#include "MainWindow.h"

#include <QApplication>

namespace {

// Where the engine renders. On the web this is a <canvas> that the host page
// places next to the Qt UI container (see editor/web/index.html).
particles::rhi::SurfaceDesc CreateViewportSurface()
{
    particles::rhi::SurfaceDesc surface;
#if defined(__EMSCRIPTEN__)
    surface.canvasSelector = "#viewport";
#endif
    return surface;
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Particles Editor"));

    EngineHost engineHost;
    CreateDemoScene(engineHost.GetEngine().GetScene());

    particles::EngineDesc engineDesc;
    engineDesc.surface = CreateViewportSurface();
    engineHost.Start(engineDesc);

    MainWindow window(engineHost);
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
