#include "CinematicCamera.h"

#include <particles/scene/Scene.h>
#include <particles/scene/SceneObject.h>

#include <algorithm>
#include <cmath>
#include <utility>

using namespace particles;

namespace {

constexpr float kShotSeconds = 5.0f; // between two flights
constexpr float kMinTravelSeconds = 3.5f;
constexpr float kMaxTravelSeconds = 7.0f;
// A long pause (a hidden browser tab) does not make the camera jump.
constexpr float kMaxStepSeconds = 0.1f;

// 0..1 with no speed and no acceleration at both ends.
float SmootherStep(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

float Mix(float a, float b, float t)
{
    return a + (b - a) * t;
}

} // namespace

CinematicCamera::CinematicCamera(const Scene& scene, ViewportCameraController& controller,
                                 std::vector<CinematicShot> shots, QObject* parent)
    : QObject(parent)
    , m_scene(scene)
    , m_controller(controller)
    , m_shots(std::move(shots))
{
    m_controller.onUserInput = [this] { SetActive(false); };
}

CinematicCamera::~CinematicCamera()
{
    m_controller.onUserInput = nullptr;
}

void CinematicCamera::SetActive(bool active)
{
    if (active == m_active)
    {
        return;
    }
    if (active)
    {
        m_fromView = m_controller.GetView();
        m_fromTurn = 0.0f;
        active = !m_shots.empty() && FlyToNext(m_shots.size() - 1);
        m_clock.start();
    }
    m_active = active;
    emit ActiveChanged(m_active);
}

void CinematicCamera::SetShots(std::vector<CinematicShot> shots)
{
    // A flight in progress heads for a shot that may be gone: it starts again from where it is.
    const bool active = m_active;
    SetActive(false);
    m_shots = std::move(shots);
    SetActive(active);
}

void CinematicCamera::Update()
{
    if (!m_active)
    {
        return;
    }
    m_time += std::min(static_cast<float>(m_clock.nsecsElapsed()) * 1e-9f, kMaxStepSeconds);
    m_clock.restart();

    if (m_time >= m_travelTime + kShotSeconds || !IsAvailable(m_shots[m_current]))
    {
        const CinematicShot& shot = m_shots[m_current];
        if (IsAvailable(shot))
        {
            m_fromView = GetView(shot, m_time - m_travelTime - kShotSeconds * 0.5f);
            m_fromTurn = shot.turnDegreesPerSecond;
        }
        else
        {
            m_fromView = m_controller.GetView(); // its object was removed: leave from here
            m_fromTurn = 0.0f;
        }
        if (!FlyToNext(m_current))
        {
            SetActive(false);
            return;
        }
    }

    using View = ViewportCameraController::View;
    const View to = GetView(m_shots[m_current], m_time - m_travelTime - kShotSeconds * 0.5f);
    const float t = SmootherStep(m_time / m_travelTime);
    if (t >= 1.0f)
    {
        m_controller.SetView(to);
        return;
    }

    const CinematicShot& shot = m_shots[m_current];
    const float fromYaw = m_fromView.yawDegrees + m_fromTurn * m_time;
    View view;
    view.pivot = m_fromView.pivot + (to.pivot - m_fromView.pivot) * t;
    // The short way round, decided without the turning of the shots: with it, a half turn could
    // change its mind on the way.
    const float yawChange = std::remainder(shot.view.yawDegrees - m_fromView.yawDegrees, 360.0f);
    const float turned = to.yawDegrees - shot.view.yawDegrees;
    view.yawDegrees = Mix(fromYaw, m_fromView.yawDegrees + yawChange + turned, t);
    view.pitchDegrees = Mix(m_fromView.pitchDegrees, to.pitchDegrees, t);
    // Distances by ratio, and further back in the middle of a long way: the camera flies over
    // what is between the two shots, and shows where it is going.
    const float way = Length(to.pivot - m_fromView.pivot);
    view.distance = std::exp(Mix(std::log(m_fromView.distance), std::log(to.distance), t)) + way * t * (1.0f - t);
    m_controller.SetView(view);
}

bool CinematicCamera::IsAvailable(const CinematicShot& shot) const
{
    return shot.target == nullptr ||
           std::ranges::any_of(m_scene.GetObjects(), [&](const auto& object) { return object.get() == shot.target; });
}

ViewportCameraController::View CinematicCamera::GetView(const CinematicShot& shot, float time)
{
    ViewportCameraController::View view = shot.view;
    if (shot.target != nullptr)
    {
        view.pivot += shot.target->GetWorldTransform().position;
    }
    view.yawDegrees += shot.turnDegreesPerSecond * time;
    return view;
}

bool CinematicCamera::FlyToNext(size_t index)
{
    for (size_t step = 1; step <= m_shots.size(); ++step)
    {
        const size_t next = (index + step) % m_shots.size();
        if (IsAvailable(m_shots[next]))
        {
            m_current = next;
            m_time = 0.0f;
            const ViewportCameraController::View to = GetView(m_shots[next], 0.0f);
            const float turn = std::abs(std::remainder(to.yawDegrees - m_fromView.yawDegrees, 360.0f));
            m_travelTime = std::clamp(2.0f + Length(to.pivot - m_fromView.pivot) * 0.3f + turn * 0.02f,
                                      kMinTravelSeconds, kMaxTravelSeconds);
            return true;
        }
    }
    return false;
}
