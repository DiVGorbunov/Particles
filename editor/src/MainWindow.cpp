#include "MainWindow.h"

#include "EngineHost.h"

#include <particles/rhi/Device.h>
#include <particles/scene/CameraComponent.h>
#include <particles/scene/SceneObject.h>

#include <QLabel>
#include <QTimer>
#include <QVBoxLayout>

namespace {

QString ToQString(std::string_view text)
{
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

} // namespace

MainWindow::MainWindow(EngineHost& engineHost, QWidget* parent)
    : QMainWindow(parent)
    , m_engineHost(engineHost)
{
    setWindowTitle(tr("Particles Editor"));

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(8);

    auto* title = new QLabel(tr("Particles Editor"), central);
    QFont titleFont = title->font();
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.6);
    titleFont.setBold(true);
    title->setFont(titleFont);

    auto* greeting = new QLabel(tr("Hello from Qt UI!"), central);

    auto* controls = new QLabel(tr("Viewport: right drag - rotate, left drag - pan, wheel - zoom"), central);
    controls->setWordWrap(true);

    m_engineStatus = new QLabel(central);
    m_engineStatus->setWordWrap(true);
    m_engineStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);

    layout->addWidget(title);
    layout->addWidget(greeting);
    layout->addWidget(controls);
    layout->addSpacing(8);
    layout->addWidget(m_engineStatus);
    layout->addStretch(1);

    setCentralWidget(central);

    m_statusTimer = new QTimer(this);
    m_statusTimer->setInterval(250);
    connect(m_statusTimer, &QTimer::timeout, this, &MainWindow::UpdateEngineStatus);
    m_statusTimer->start();

    UpdateEngineStatus();
}

void MainWindow::UpdateEngineStatus()
{
    const particles::Engine& engine = m_engineHost.GetEngine();
    const particles::rhi::IDevice* device = engine.GetDevice();

    if (!m_engineHost.IsRunning() || device == nullptr)
    {
        m_engineStatus->setText(tr("Engine %1: not running (see the browser console)")
                                    .arg(ToQString(particles::Engine::GetVersion())));
        return;
    }

    const particles::EngineStats& stats = engine.GetStats();
    const particles::Extent2D extent = device->GetSwapchainExtent();
    const double fps = stats.frameTimeMs > 0.0f ? 1000.0 / stats.frameTimeMs : 0.0;

    QString camera = tr("none");
    if (const particles::CameraComponent* cameraComponent = engine.GetScene().FindCamera())
    {
        const particles::Float3 position = cameraComponent->GetOwner().GetWorldTransform().position;
        camera = QStringLiteral("(%1, %2, %3)")
                     .arg(position.x, 0, 'f', 2)
                     .arg(position.y, 0, 'f', 2)
                     .arg(position.z, 0, 'f', 2);
    }

    m_engineStatus->setText(tr("Engine %1\nBackend: %2\nDevice: %3\nViewport: %4 x %5\n"
                               "Frame: %6 (%7 FPS)\nScene objects: %8\nCamera: %9\nParticles: %10\n"
                               "Draw calls: %11")
                                .arg(ToQString(particles::Engine::GetVersion()))
                                .arg(ToQString(particles::rhi::ToString(device->GetBackend())))
                                .arg(ToQString(device->GetDescription()))
                                .arg(extent.width)
                                .arg(extent.height)
                                .arg(stats.frameIndex)
                                .arg(fps, 0, 'f', 0)
                                .arg(engine.GetScene().GetObjects().size())
                                .arg(camera)
                                .arg(stats.particleCount)
                                .arg(stats.drawCalls));
}
