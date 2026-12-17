#include "ViewportInput.h"

#include "ViewportCameraController.h"
#include "ViewportGizmo.h"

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
    // Picking uses the same aspect ratio as the rendered image: the canvas's CSS box, which its
    // drawing buffer is sized to.
    double rect[4] = {};
    ParticlesGetElementRect(m_canvasSelector.c_str(), rect);
    x = static_cast<float>(event.clientX - rect[0]);
    y = static_cast<float>(event.clientY - rect[1]);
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

#endif
