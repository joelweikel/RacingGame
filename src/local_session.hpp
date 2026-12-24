#pragma once

#include "drag_race.hpp"

#include <array>
#include <cmath>

// Shared state and race tree for a same-screen two-player Red Mesa drag race.
struct LocalSession {
    std::array<CarState, 2> players{};
    std::array<DragRace, 2> lanes{};
    bool active = false;
    bool treeStarted = false;
    float raceElapsed = 0;
    int result = -1;

    void reset(const std::array<CarSetup, 2>& setups) {
        *this = {};
        for (int i = 0; i < 2; ++i) {
            players[i].setup = setups[i];
            lanes[i].reset(players[i], i == 0 ? -1 : 1);
        }
        active = true;
    }

    void end() { active = false; }
    int signal() const {
        if (!active || !treeStarted) return 0;
        return lanes[0].phase == DragRace::Phase::Fouled ? lanes[1].signal() : lanes[0].signal();
    }
    // -1 while racing, 0/1 winning driver, 2 dead heat, 3 no valid finish.
    int winner() const { return result; }

    void step(const std::array<DriveInput, 2>& inputs,
              const std::array<const CarAsset*, 2>& assets, float dt) {
        using Phase = DragRace::Phase;
        if (!active || dt <= 0) return;
        if (!treeStarted) {
            treeStarted = inputs[0].launch && inputs[1].launch;
            if (!treeStarted) {
                // The early driver can build revs without starting either clock.
                for (int i = 0; i < 2; ++i) {
                    auto hold = inputs[i].launch ? inputs[i] : DriveInput{0, 0, true};
                    drive(players[i], *assets[i], hold, dt, nullptr, Course::DragStrip);
                }
                return;
            }
        }
        raceElapsed += dt;
        for (int i = 0; i < 2; ++i) {
            // Continue timing the trailing driver and let both cars brake in the runoff.
            lanes[i].step(players[i], *assets[i], inputs[i], dt, i == 0 ? -1 : 1);
        }
        if (result >= 0) return;
        const bool first = lanes[0].phase == Phase::Finished;
        const bool second = lanes[1].phase == Phase::Finished;
        if (first && second) {
            const auto time = [](const DragRace& lane) { return lane.reaction + lane.elapsedTime; };
            const float delta = time(lanes[0]) - time(lanes[1]);
            result = std::abs(delta) < .0005f ? 2 : delta < 0 ? 0 : 1;
        } else if (first || second) result = first ? 0 : 1;
        else if ((lanes[0].phase == Phase::Fouled && lanes[1].phase == Phase::Fouled) ||
                 raceElapsed >= 61.5f) result = 3;
    }
};

struct LocalCameraFrame {
    glm::vec3 target{0.0f};
    float distance = 8.0f;
    float fov = 62.0f;
};

inline LocalCameraFrame localCameraFrame(const LocalSession& session, float aspect) {
    const glm::vec3 midpoint = (session.players[0].position + session.players[1].position) * 0.5f;
    constexpr float fov = 62.0f, carRadius = 1.8f;
    const float safeAspect = glm::max(aspect, 0.01f);
    const float verticalHalfFov = glm::radians(fov * 0.5f);
    const float horizontalHalfFov = std::atan(std::tan(verticalHalfFov) * safeAspect);
    const float limitingHalfFov = glm::min(verticalHalfFov, horizontalHalfFov);
    const float radius = 0.5f * glm::distance(session.players[0].position, session.players[1].position) + carRadius;
    return {midpoint + glm::vec3(0.0f, 0.65f, 0.0f), glm::max(7.8f, radius / std::sin(limitingHalfFov) * 1.12f), fov};
}
