#include "ViewportInput.h"

#include "ViewportCameraController.h"
#include "ViewportGizmo.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#if defined(__EMSCRIPTEN__)
#include <emscripten/em_js.h>

// The element's box in CSS pixels of the page: left, top, width, height.
EM_JS(void, ParticlesGetElementRect, (const char* selector, double* rect), {
    const element = document.querySelector(UTF8ToString(selector));
    const box = element ? element.getBoundingClientRect() : { left : 0, top : 0, width : 0, height : 0 };
    const index = rect >> 3;
    HEAPF64[index] = box.left;
    HEAPF64[index + 1] = box.top;
    HEAPF64[index + 2] = box.width;
    HEAPF64[index + 3] = box.height;
});

EM_JS(void, ParticlesSetCursor, (const char* selector, const char* cursor), {
    const element = document.querySelector(UTF8ToString(selector));
    if (element)
    {
        element.style.cursor = UTF8ToString(cursor);
    }
});
#endif

namespace {

#if defined(__EMSCRIPTEN__)
// Bits of the DOM MouseEvent.buttons mask.
constexpr uint16_t kLeftButton = 1;
constexpr uint16_t kRightButton = 2;

// MouseEvent.button (which button changed) -> its MouseEvent.buttons bit.
uint16_t ToButtonBit(unsigned short button)
{
    switch (button)
    {
    case 0: return kLeftButton;
    case 2: return kRightButton;
    default: return 0; // middle and extra buttons are not used
    }
}

// Fingers closer than this (CSS pixels) do not change the zoom: the ratio of distances would jump.
constexpr double kMinPinchDistance = 10.0;

// Rough pixel sizes of wheel deltas that browsers report in lines or pages (Firefox).
constexpr double kPixelsPerLine = 33.0;
constexpr double kPixelsPerPage = 800.0;
#endif

} // namespace

ViewportInput::ViewportInput(std::string canvasSelector, ViewportCameraController& controller, ViewportGizmo& gizmo)
    : m_canvasSelector(std::move(canvasSelector))
    , m_controller(controller)
    , m_gizmo(gizmo)
{
#if defined(__EMSCRIPTEN__)
    const char* canvas = m_canvasSelector.c_str();
    emscripten_set_mousedown_callback(canvas, this, true, &ViewportInput::OnMouseDown);
    emscripten_set_wheel_callback(canvas, this, true, &ViewportInput::OnWheel);
    // A touch keeps sending its events to the element it started on, even outside it, so these
    // stay on the canvas (where they are not passive: returning true stops scrolling and the
    // mouse events browsers emulate from taps; the page also sets touch-action: none there).
    emscripten_set_touchstart_callback(canvas, this, true, &ViewportInput::OnTouchStart);
    emscripten_set_touchmove_callback(canvas, this, true, &ViewportInput::OnTouchMove);
    emscripten_set_touchend_callback(canvas, this, true, &ViewportInput::OnTouchEnd);
    emscripten_set_touchcancel_callback(canvas, this, true, &ViewportInput::OnTouchEnd);
    // Moves and releases are tracked on the whole document, so a drag survives leaving the canvas.
    emscripten_set_mousemove_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, this, true, &ViewportInput::OnMouseMove);
    emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, this, true, &ViewportInput::OnMouseUp);
#endif
}

ViewportInput::~ViewportInput()
{
#if defined(__EMSCRIPTEN__)
    // Passing no callback removes the handlers registered for that target and event.
    const char* canvas = m_canvasSelector.c_str();
    emscripten_set_mousedown_callback(canvas, nullptr, true, nullptr);
    emscripten_set_wheel_callback(canvas, nullptr, true, nullptr);
    emscripten_set_touchstart_callback(canvas, nullptr, true, nullptr);
    emscripten_set_touchmove_callback(canvas, nullptr, true, nullptr);
    emscripten_set_touchend_callback(canvas, nullptr, true, nullptr);
    emscripten_set_touchcancel_callback(canvas, nullptr, true, nullptr);
    emscripten_set_mousemove_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, nullptr, true, nullptr);
    emscripten_set_mouseup_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, nullptr, true, nullptr);
#endif
}

#if defined(__EMSCRIPTEN__)

// Returning true from a callback calls preventDefault() on the DOM event.

bool ViewportInput::OnMouseDown(int /*eventType*/, const EmscriptenMouseEvent* event, void* userData)
{
    auto* self = static_cast<ViewportInput*>(userData);
    const uint16_t button = ToButtonBit(event->button);
    if (button == 0)
    {
        return false;
    }

    // A left press on a gizmo handle starts moving the selection instead of panning.
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    if (button == kLeftButton && (self->m_dragButtons & kLeftButton) == 0 &&
        self->ToViewport(*event, x, y, width, height))
    {
        self->m_gizmoDrag = self->m_gizmo.Press(x, y, width, height);
    }

    self->m_dragButtons |= button;
    self->m_lastX = event->clientX;
    self->m_lastY = event->clientY;
    return true; // no text selection or focus change while dragging
}

bool ViewportInput::OnMouseUp(int /*eventType*/, const EmscriptenMouseEvent* event, void* userData)
{
    auto* self = static_cast<ViewportInput*>(userData);
    const uint16_t button = ToButtonBit(event->button);
    self->m_dragButtons &= static_cast<uint16_t>(~button);
    if (button == kLeftButton && self->m_gizmoDrag)
    {
        self->m_gizmoDrag = false;
        self->m_gizmo.Release();
        self->UpdateHover(*event);
    }
    return false;
}

bool ViewportInput::OnMouseMove(int /*eventType*/, const EmscriptenMouseEvent* event, void* userData)
{
    auto* self = static_cast<ViewportInput*>(userData);

    // Forget drags whose button was released where we did not see it (e.g. outside the window).
    self->m_dragButtons &= event->buttons;
    if (self->m_gizmoDrag && (self->m_dragButtons & kLeftButton) == 0)
    {
        self->m_gizmoDrag = false;
        self->m_gizmo.Release();
    }
    if (self->m_dragButtons == 0)
    {
        self->UpdateHover(*event);
        return false;
    }

    const auto deltaX = static_cast<float>(event->clientX - self->m_lastX);
    const auto deltaY = static_cast<float>(event->clientY - self->m_lastY);
    self->m_lastX = event->clientX;
    self->m_lastY = event->clientY;

    if ((self->m_dragButtons & kRightButton) != 0)
    {
        self->m_controller.Rotate(deltaX, deltaY);
    }
    else if (self->m_gizmoDrag)
    {
        float x = 0.0f;
        float y = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
        if (self->ToViewport(*event, x, y, width, height))
        {
            self->m_gizmo.Move(x, y, width, height);
        }
    }
    else if ((self->m_dragButtons & kLeftButton) != 0)
    {
        self->m_controller.Pan(deltaX, deltaY, self->GetViewportHeight());
    }
    return true;
}

bool ViewportInput::OnWheel(int /*eventType*/, const EmscriptenWheelEvent* event, void* userData)
{
    auto* self = static_cast<ViewportInput*>(userData);

    double delta = event->deltaY;
    if (event->deltaMode == DOM_DELTA_LINE)
    {
        delta *= kPixelsPerLine;
    }
    else if (event->deltaMode == DOM_DELTA_PAGE)
    {
        delta *= kPixelsPerPage;
    }
    self->m_controller.Zoom(static_cast<float>(delta));
    return true; // do not scroll the page
}

float ViewportInput::GetViewportHeight() const
{
    // CSS pixels, the same units as the mouse coordinates.
    double width = 0.0;
    double height = 0.0;
    if (emscripten_get_element_css_size(m_canvasSelector.c_str(), &width, &height) != EMSCRIPTEN_RESULT_SUCCESS)
    {
        return 0.0f;
    }
    return static_cast<float>(height);
}

bool ViewportInput::ToViewport(const EmscriptenMouseEvent& event, float& x, float& y, float& width,
                               float& height) const
{
    return ToViewport(event.clientX, event.clientY, x, y, width, height);
}

bool ViewportInput::ToViewport(double clientX, double clientY, float& x, float& y, float& width, float& height) const
{
    // Picking uses the same aspect ratio as the rendered image: the canvas's CSS box, which its
    // drawing buffer is sized to.
    double rect[4] = {};
    ParticlesGetElementRect(m_canvasSelector.c_str(), rect);
    x = static_cast<float>(clientX - rect[0]);
    y = static_cast<float>(clientY - rect[1]);
    width = static_cast<float>(rect[2]);
    height = static_cast<float>(rect[3]);
    return width > 0.0f && height > 0.0f;
}

void ViewportInput::UpdateHover(const EmscriptenMouseEvent& event)
{
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    const bool inside = ToViewport(event, x, y, width, height) && x >= 0.0f && y >= 0.0f && x < width && y < height;
    // Outside the viewport nothing is under the cursor; a point far off the gizmo clears it.
    m_gizmo.Move(inside ? x : -1.0e4f, inside ? y : -1.0e4f, width, height);
    SetCursor(m_gizmo.IsHovering() ? "move" : "");
}

void ViewportInput::SetCursor(const char* cursor)
{
    if (std::strcmp(cursor, m_cursor) != 0)
    {
        m_cursor = cursor;
        ParticlesSetCursor(m_canvasSelector.c_str(), cursor);
    }
}

// ---------------------------------------------------------------------------------------------
// Touch
// ---------------------------------------------------------------------------------------------

bool ViewportInput::OnTouchStart(int /*eventType*/, const EmscriptenTouchEvent* event, void* userData)
{
    auto* self = static_cast<ViewportInput*>(userData);
    for (int i = 0; i < event->numTouches; ++i)
    {
        const EmscriptenTouchPoint& point = event->touches[i];
        const bool known = std::ranges::any_of(self->m_touches, [&](const Touch& t) { return t.id == point.identifier; });
        if (point.isChanged && !known)
        {
            self->m_touches.push_back({ point.identifier, static_cast<double>(point.clientX),
                                        static_cast<double>(point.clientY) });
        }
    }
    self->BeginTouchGesture();
    return true;
}

bool ViewportInput::OnTouchMove(int /*eventType*/, const EmscriptenTouchEvent* event, void* userData)
{
    auto* self = static_cast<ViewportInput*>(userData);
    for (int i = 0; i < event->numTouches; ++i)
    {
        const EmscriptenTouchPoint& point = event->touches[i];
        for (Touch& touch : self->m_touches)
        {
            if (touch.id == point.identifier)
            {
                touch.x = static_cast<double>(point.clientX);
                touch.y = static_cast<double>(point.clientY);
            }
        }
    }
    if (self->m_touches.empty())
    {
        return true;
    }

    const Touch& first = self->m_touches[0];
    switch (self->m_touchGesture)
    {
    case TouchGesture::Orbit:
        self->m_controller.Rotate(static_cast<float>(first.x - self->m_lastTouchX),
                                  static_cast<float>(first.y - self->m_lastTouchY));
        self->m_lastTouchX = first.x;
        self->m_lastTouchY = first.y;
        break;
    case TouchGesture::GizmoDrag:
    {
        float x = 0.0f;
        float y = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
        if (self->ToViewport(first.x, first.y, x, y, width, height))
        {
            self->m_gizmo.Move(x, y, width, height);
        }
        break;
    }
    case TouchGesture::PinchPan:
    {
        const Touch& second = self->m_touches[1];
        const double midX = (first.x + second.x) * 0.5;
        const double midY = (first.y + second.y) * 0.5;
        const double distance = std::hypot(second.x - first.x, second.y - first.y);
        // Fingers apart bring the camera closer: the scene grows with the spread.
        if (distance > kMinPinchDistance && self->m_lastPinchDistance > kMinPinchDistance)
        {
            self->m_controller.ZoomBy(static_cast<float>(self->m_lastPinchDistance / distance));
        }
        self->m_controller.Pan(static_cast<float>(midX - self->m_lastTouchX),
                               static_cast<float>(midY - self->m_lastTouchY), self->GetViewportHeight());
        self->m_lastTouchX = midX;
        self->m_lastTouchY = midY;
        self->m_lastPinchDistance = distance;
        break;
    }
    case TouchGesture::None: break;
    }
    return true;
}

bool ViewportInput::OnTouchEnd(int /*eventType*/, const EmscriptenTouchEvent* event, void* userData)
{
    auto* self = static_cast<ViewportInput*>(userData);
    for (int i = 0; i < event->numTouches; ++i)
    {
        const EmscriptenTouchPoint& point = event->touches[i];
        if (point.isChanged)
        {
            std::erase_if(self->m_touches, [&](const Touch& touch) { return touch.id == point.identifier; });
        }
    }
    self->BeginTouchGesture();
    return true;
}

void ViewportInput::BeginTouchGesture()
{
    // Whatever was going on ends: the remaining fingers start afresh from where they are, so
    // the camera does not jump when a finger is added or lifted.
    if (m_touchGesture == TouchGesture::GizmoDrag)
    {
        m_gizmo.Release();
    }
    m_touchGesture = TouchGesture::None;
    if (m_touches.empty())
    {
        m_lastPinchDistance = 0.0; // the next first finger is a fresh touch
        return;
    }

    const Touch& first = m_touches[0];
    if (m_touches.size() >= 2)
    {
        const Touch& second = m_touches[1];
        m_touchGesture = TouchGesture::PinchPan;
        m_lastTouchX = (first.x + second.x) * 0.5;
        m_lastTouchY = (first.y + second.y) * 0.5;
        m_lastPinchDistance = std::hypot(second.x - first.x, second.y - first.y);
        return;
    }

    // One finger: on a gizmo handle it moves the selection, elsewhere it orbits. A finger that is
    // left after a pinch orbits, so lifting one of two does not grab the gizmo by surprise.
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    const bool fresh = m_lastPinchDistance <= 0.0;
    if (fresh && ToViewport(first.x, first.y, x, y, width, height) && m_gizmo.Press(x, y, width, height))
    {
        m_touchGesture = TouchGesture::GizmoDrag;
    }
    else
    {
        m_touchGesture = TouchGesture::Orbit;
    }
    m_lastTouchX = first.x;
    m_lastTouchY = first.y;
}

#endif
