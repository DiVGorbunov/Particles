#pragma once

#include <cstdint>
#include <string>
#include <vector>

#if defined(__EMSCRIPTEN__)
#include <emscripten/html5.h>
#endif

class ViewportCameraController;
class ViewportGizmo;

// Routes mouse input of the engine viewport to the move gizmo and the camera controller.
// Web: DOM events of the viewport <canvas>. A drag starts with a press inside the viewport
// and continues anywhere on the page until the button is released. A left press on a gizmo
// handle drags the selection; anywhere else it pans the camera.
// Touch: one finger orbits the camera (or drags a gizmo handle it lands on), two fingers pinch
// to zoom and move together to pan.
// Desktop: not wired yet; the desktop viewport widget will feed the same controller.
class ViewportInput
{
public:
    ViewportInput(std::string canvasSelector, ViewportCameraController& controller, ViewportGizmo& gizmo);
    ~ViewportInput();

    ViewportInput(const ViewportInput&) = delete;
    ViewportInput& operator=(const ViewportInput&) = delete;

private:
#if defined(__EMSCRIPTEN__)
    static bool OnMouseDown(int eventType, const EmscriptenMouseEvent* event, void* userData);
    static bool OnMouseUp(int eventType, const EmscriptenMouseEvent* event, void* userData);
    static bool OnMouseMove(int eventType, const EmscriptenMouseEvent* event, void* userData);
    static bool OnWheel(int eventType, const EmscriptenWheelEvent* event, void* userData);
    static bool OnTouchStart(int eventType, const EmscriptenTouchEvent* event, void* userData);
    static bool OnTouchMove(int eventType, const EmscriptenTouchEvent* event, void* userData);
    static bool OnTouchEnd(int eventType, const EmscriptenTouchEvent* event, void* userData);

    // Starts the gesture that fits the fingers now down (after one is added or lifted).
    void BeginTouchGesture();
    // Canvas-relative position of a page point, and the viewport size.
    bool ToViewport(double clientX, double clientY, float& x, float& y, float& width, float& height) const;

    float GetViewportHeight() const;
    // The mouse position in viewport pixels, and the viewport size; false when the viewport has
    // no size.
    bool ToViewport(const EmscriptenMouseEvent& event, float& x, float& y, float& width, float& height) const;
    // Highlights the handle under the cursor and shows a matching cursor.
    void UpdateHover(const EmscriptenMouseEvent& event);
    void SetCursor(const char* cursor);
#endif

    std::string m_canvasSelector;
    ViewportCameraController& m_controller;
    ViewportGizmo& m_gizmo;

    // DOM `buttons` bits of the drags that started in the viewport: 1 left, 2 right, 4 middle.
    uint16_t m_dragButtons = 0;
    int m_lastX = 0;
    int m_lastY = 0;
    bool m_gizmoDrag = false; // the left drag moves the selection

    struct Touch
    {
        int id = 0;
        double x = 0.0; // page (client) coordinates
        double y = 0.0;
    };
    enum class TouchGesture : uint8_t
    {
        None,
        Orbit,     // one finger
        GizmoDrag, // one finger that landed on a gizmo handle
        PinchPan,  // two fingers
    };
    std::vector<Touch> m_touches; // down, in the order they touched
    TouchGesture m_touchGesture = TouchGesture::None;
    double m_lastTouchX = 0.0;    // Orbit: the finger; PinchPan: the midpoint
    double m_lastTouchY = 0.0;
    double m_lastPinchDistance = 0.0;
    const char* m_cursor = "";
};
