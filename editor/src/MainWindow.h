#pragma once

#include "EditableParticleSystem.h"

#include <QMainWindow>

#include <vector>

class CinematicCamera;
class EngineHost;
class ParticleSystemEditor;
class ViewportGizmo;
class QLabel;
class QTimer;

class MainWindow final : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(EngineHost& engineHost, ViewportGizmo& gizmo, CinematicCamera& cinematicCamera,
               std::vector<EditableParticleSystem> systems, QWidget* parent = nullptr);

    ParticleSystemEditor& GetParticleSystemEditor() const { return *m_editor; }

private:
    void UpdateEngineStatus();

    EngineHost& m_engineHost;
    ParticleSystemEditor* m_editor = nullptr;
    QLabel* m_engineStatus = nullptr;
    QLabel* m_message = nullptr;
    QTimer* m_statusTimer = nullptr;
};
