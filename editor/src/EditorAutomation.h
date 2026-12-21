#pragma once

class CinematicCamera;
class EngineHost;
class ParticleSystemEditor;
class ViewportCameraController;

// Lets the page drive the editor: functions on the application's JavaScript module (see the
// bindings in the .cpp) that list, load, save, remove, frame and step particle systems. The MCP
// server uses them through mcp/web/bridge.js; without it nothing calls them.
//
// Only one exists, while the application runs. On the desktop it does nothing.
class EditorAutomation
{
public:
    EditorAutomation(EngineHost& engineHost, ParticleSystemEditor& editor, ViewportCameraController& cameraController,
                     CinematicCamera& cinematicCamera);
    ~EditorAutomation();

    EditorAutomation(const EditorAutomation&) = delete;
    EditorAutomation& operator=(const EditorAutomation&) = delete;

    EngineHost& engineHost;
    ParticleSystemEditor& editor;
    ViewportCameraController& cameraController;
    CinematicCamera& cinematicCamera;
};
