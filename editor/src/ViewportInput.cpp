#include "ViewportInput.h"

#include "ViewportCameraController.h"

#include <utility>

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

// Rough pixel sizes of wheel deltas that browsers report in lines or pages (Firefox).
constexpr double kPixelsPerLine = 33.0;
constexpr double kPixelsPerPage = 800.0;
#endif

} // namespace

ViewportInput::ViewportInput(std::string canvasSelector, ViewportCameraController& controller)
    : m_canvasSelector(std::move(canvasSelector))
    , m_controller(controller)
{
#if defined(__EMSCRIPTEN__)
    const char* canvas = m_canvasSelector.c_str();
    emscripten_set_mousedown_callback(canvas, this, true, &ViewportInput::OnMouseDown);
    emscripten_set_wheel_callback(canvas, this, true, &ViewportInput::OnWheel);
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

    self->m_dragButtons |= button;
    self->m_lastX = event->clientX;
    self->m_lastY = event->clientY;
    return true; // no text selection or focus change while dragging
}

bool ViewportInput::OnMouseUp(int /*eventType*/, const EmscriptenMouseEvent* event, void* userData)
{
    auto* self = static_cast<ViewportInput*>(userData);
    self->m_dragButtons &= static_cast<uint16_t>(~ToButtonBit(event->button));
    return false;
}

bool ViewportInput::OnMouseMove(int /*eventType*/, const EmscriptenMouseEvent* event, void* userData)
{
    auto* self = static_cast<ViewportInput*>(userData);

    // Forget drags whose button was released where we did not see it (e.g. outside the window).
    self->m_dragButtons &= event->buttons;
    if (self->m_dragButtons == 0)
    {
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

#endif
