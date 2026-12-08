#pragma once

#include <QMainWindow>

class EngineHost;
class QLabel;
class QTimer;

class MainWindow final : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(EngineHost& engineHost, QWidget* parent = nullptr);

private:
    void UpdateEngineStatus();

    EngineHost& m_engineHost;
    QLabel* m_engineStatus = nullptr;
    QTimer* m_statusTimer = nullptr;
};
