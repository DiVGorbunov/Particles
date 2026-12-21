#include "MainWindow.h"

#include "CinematicCamera.h"
#include "DemoScene.h"
#include "EngineHost.h"
#include "ParticleSystemEditor.h"

#include <particles/rhi/Device.h>
#include <particles/scene/CameraComponent.h>
#include <particles/scene/SceneObject.h>

#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

namespace {

QString ToQString(std::string_view text)
{
    return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size()));
}

} // namespace

MainWindow::MainWindow(EngineHost& engineHost, ViewportGizmo& gizmo, CinematicCamera& cinematicCamera,
                       std::vector<EditableParticleSystem> systems, QWidget* parent)
    : QMainWindow(parent)
    , m_engineHost(engineHost)
{
    setWindowTitle(tr("Particles Editor"));

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(6);

    auto* title = new QLabel(tr("Particles Editor"), central);
    QFont titleFont = title->font();
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.3);
    titleFont.setBold(true);
    title->setFont(titleFont);

    // Down while the camera flies; moving the camera by hand lands it.
    auto* cinematicButton = new QPushButton(tr("Cinematic camera"), central);
    cinematicButton->setCheckable(true);
    cinematicButton->setToolTip(tr("Fly the camera from one effect to the next; move it by hand to stop"));
    connect(cinematicButton, &QPushButton::toggled, &cinematicCamera, &CinematicCamera::SetActive);
    connect(&cinematicCamera, &CinematicCamera::ActiveChanged, cinematicButton, [cinematicButton](bool active) {
        cinematicButton->setChecked(active);
        // The style barely shows a button that is down.
        cinematicButton->setText(active ? tr("Stop the flight") : tr("Cinematic camera"));
    });
    auto* titleRow = new QHBoxLayout();
    titleRow->addWidget(title, 1);
    titleRow->addWidget(cinematicButton);

    m_editor = new ParticleSystemEditor(engineHost.GetEngine().GetScene(), gizmo, std::move(systems), central);

    // Last message from the editor (added, removed, texture loaded, ...).
    m_message = new QLabel(central);
    m_message->setWordWrap(true);
    m_message->setTextInteractionFlags(Qt::TextSelectableByMouse);
    connect(m_editor, &ParticleSystemEditor::MessageReported, m_message, &QLabel::setText);
    // The flight shows the effects of the scene that was opened.
    connect(m_editor, &ParticleSystemEditor::SceneOpened, &cinematicCamera, [this, &cinematicCamera] {
        cinematicCamera.SetShots(CreateDemoShots(m_engineHost.GetEngine().GetScene()));
    });

    auto* engineBox = new QGroupBox(tr("Engine"), central);
    auto* engineLayout = new QVBoxLayout(engineBox);
    engineLayout->setContentsMargins(6, 4, 6, 4);
    auto* controls = new QLabel(tr("Viewport: right drag - rotate, left drag - pan, wheel - zoom; drag an arrow or a square of the "
                                     "gizmo to move the selected system or emitter. Touch: one finger - rotate, "
                                     "two fingers - pinch to zoom, move to pan"), engineBox);
    controls->setWordWrap(true);
    m_engineStatus = new QLabel(engineBox);
    m_engineStatus->setWordWrap(true);
    m_engineStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
    engineLayout->addWidget(controls);
    engineLayout->addWidget(m_engineStatus);

    layout->addLayout(titleRow);
    layout->addWidget(m_editor, 1);
    layout->addWidget(m_message);
    layout->addWidget(engineBox);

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

    m_engineStatus->setText(tr("Engine %1, %2 on %3\nViewport %4 x %5, frame %6 (%7 FPS)\n"
                               "Scene objects: %8, camera %9\nParticles: %10, draw calls: %11")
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
