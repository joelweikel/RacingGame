#include "chase_camera.hpp"
#include "camp.hpp"
#include "mmorp_zone.hpp"

#include <algorithm>
#include <cmath>

namespace {
constexpr float pi = 3.14159265f;
constexpr glm::vec3 up{0.0f, 1.0f, 0.0f};
}

void ChaseCamera::orbit(const glm::vec2& delta)
{
    yaw = std::remainder(yaw - delta.x * 0.006f, 2.0f * pi);
    pitch = std::clamp(pitch + delta.y * 0.0045f, -0.29f, 0.68f);
}

void ChaseCamera::update(const glm::vec2& mouseDelta, bool looking, float dt)
{
    if (looking) {
        orbit(mouseDelta);
        recenterDelay = 0.65f;
        return;
    }
    const float settlingTime = std::max(0.0f, dt - recenterDelay);
    recenterDelay = std::max(0.0f, recenterDelay - dt);
    const float remaining = std::exp(-4.0f * settlingTime);
    yaw *= remaining;
    pitch *= remaining;
    if (recenterDelay == 0.0f && std::abs(yaw) < 0.001f && std::abs(pitch) < 0.001f) {
        yaw = 0.0f;
        pitch = 0.0f;
    }
}

void ChaseCamera::updateSpeed(float metersPerSecond, float dt)
{
    const float mph = metersPerSecond * metersPerSecondToMph;
    const float target = 0.48f * glm::smoothstep(49.0f, 80.0f, mph) +
                         0.52f * glm::smoothstep(65.0f, 145.0f, mph);
    speedEffect += (target - speedEffect) * (1.0f - std::exp(-3.4f * dt));
    vibrationPhase = std::remainder(vibrationPhase + dt * (2.0f * pi), 2.0f * pi);
}

void ChaseCamera::updateStick(glm::vec2 look, float dt)
{
    update(look * (390.0f * dt), glm::length(look) > 0.0f, dt);
}

ChaseView chaseView(const ChaseCamera& camera, const CarState& car, CarModel model,
                    const CampWorld* camp, bool zone, bool menu, bool titleDrift)
{
    const glm::vec3 direction = forward(car.heading);
    // The jet points almost directly at the standard chase camera.
    const float chaseOffset = camera.offsetForJet && !menu && model == CarModel::Maelstrom ? 0.31f : 0.0f;
    const glm::vec3 orbit = forward(car.heading + camera.yaw + chaseOffset);
    const float pitch = (zone ? 0.25f : 0.35f) + camera.pitch;
    const float launchPullback = 1.6f * car.launchBoost * (1.0f - car.launchBoost);
    const float cameraDistance = titleDrift ? 5.65f : (menu ? 6.1f : 7.2f + launchPullback);
    const glm::vec3 focus = car.position + up * (0.45f + car.suspension.heave * 0.30f);
    const glm::vec3 cameraSide = glm::cross(orbit, up);
    const float phase = camera.vibrationPhase;
    const float sideways = 0.026f * std::sin(7.0f * phase) + 0.012f * std::sin(11.0f * phase);
    const float vertical = 0.019f * std::sin(9.0f * phase + 0.6f) + 0.008f * std::sin(13.0f * phase);
    const glm::vec3 vibration = (cameraSide * sideways + up * vertical) * camera.speedEffect;
    glm::vec3 eye = focus - orbit * (cameraDistance * std::cos(pitch)) +
                   up * (cameraDistance * std::sin(pitch)) + vibration;
    if (camp) eye.y = std::max(eye.y, camp->surface(eye).height + 0.62f);
    if (zone && car.grounded) {
        const auto contact = zoneSurface(eye);
        if (contact.supported) eye.y = std::max(eye.y, contact.height + 0.62f);
    }
    const glm::vec3 target = focus + direction * 0.45f + vibration * 0.25f + up * (zone ? 0.48f : 0.0f);
    return {eye, target, 56.0f + 13.0f * camera.speedEffect};
}
