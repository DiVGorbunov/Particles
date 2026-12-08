#include "MainWindow.h"

#include "EngineHost.h"

#include <particles/render/Renderer.h>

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

    m_engineStatus = new QLabel(central);
    m_engineStatus->setWordWrap(true);
    m_engineStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);

    layout->addWidget(title);
    layout->addWidget(greeting);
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
    const particles::IRenderer* renderer = engine.GetRenderer();

    if (!m_engineHost.IsRunning() || renderer == nullptr)
    {
        m_engineStatus->setText(tr("Engine %1: not running (see the browser console)")
                                    .arg(ToQString(particles::Engine::GetVersion())));
        return;
    }

    const particles::Extent2D extent = renderer->GetSurfaceExtent();
    m_engineStatus->setText(tr("Engine %1\nBackend: %2\nDevice: %3\nViewport: %4 x %5\nFrame: %6")
                                .arg(ToQString(particles::Engine::GetVersion()))
                                .arg(ToQString(particles::ToString(renderer->GetBackend())))
                                .arg(QString::fromStdString(renderer->GetDeviceDescription()))
                                .arg(extent.width)
                                .arg(extent.height)
                                .arg(engine.GetFrameIndex()));
}
