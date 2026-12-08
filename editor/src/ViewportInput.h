#pragma once

#include <cstdint>
#include <string>

#if defined(__EMSCRIPTEN__)
#include <emscripten/html5.h>
#endif

class ViewportCameraController;

// Routes mouse input of the engine viewport to the camera controller.
// Web: DOM events of the viewport <canvas>. A drag starts with a press inside the viewport
// and continues anywhere on the page until the button is released.
// Desktop: not wired yet; the desktop viewport widget will feed the same controller.
class ViewportInput
{
public:
    ViewportInput(std::string canvasSelector, ViewportCameraController& controller);
    ~ViewportInput();

    ViewportInput(const ViewportInput&) = delete;
    ViewportInput& operator=(const ViewportInput&) = delete;

private:
#if defined(__EMSCRIPTEN__)
    static bool OnMouseDown(int eventType, const EmscriptenMouseEvent* event, void* userData);
    static bool OnMouseUp(int eventType, const EmscriptenMouseEvent* event, void* userData);
    static bool OnMouseMove(int eventType, const EmscriptenMouseEvent* event, void* userData);
    static bool OnWheel(int eventType, const EmscriptenWheelEvent* event, void* userData);

    float GetViewportHeight() const;
#endif

    std::string m_canvasSelector;
    ViewportCameraController& m_controller;

    // DOM `buttons` bits of the drags that started in the viewport: 1 left, 2 right, 4 middle.
    uint16_t m_dragButtons = 0;
    int m_lastX = 0;
    int m_lastY = 0;
};
