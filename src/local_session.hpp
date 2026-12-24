#pragma once

#include "drag_race.hpp"

#include <array>
#include <cmath>

// Shared state and race tree for a shared-screen drag race at Orange Autos Test Track.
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

    // Separate the two oriented car footprints on their shallowest overlap axis.
    void contact(const std::array<const CarAsset*,2>& assets) {
        const auto separation=players[1].position-players[0].position;
        if (glm::dot(separation,separation)>49.f) return;
        struct Footprint {
            glm::vec3 front, side;
            float halfLength, halfWidth, inverseMass;
            float extent(glm::vec3 axis) const {
                return halfLength*std::abs(glm::dot(front,axis))+halfWidth*std::abs(glm::dot(side,axis));
            }
        };
        Footprint boxes[2];
        for (int i=0;i<2;++i) {
            const auto f=forward(players[i].heading);
            const auto& hubs=assets[i]->hubs;
            boxes[i]={f,{-f.z,0,f.x},.5f*std::abs(hubs[0].x-hubs[2].x)+.78f,
                      std::abs(hubs[0].z)+.16f,1.f/carSpec(assets[i]->model).mass};
        }
        float depth=100;
        glm::vec3 normal{};
        for (const auto& box : boxes) for (const auto axis : {box.front,box.side}) {
            const float distance=glm::dot(separation,axis);
            const float overlap=boxes[0].extent(axis)+boxes[1].extent(axis)-std::abs(distance);
            if (overlap<=0) return;
            if (overlap<depth) {
                depth=overlap;
                normal=distance<0 ? -axis : axis;
            }
        }
        const float closing=glm::dot(players[0].velocity-players[1].velocity,normal);
        const float inverseMass=boxes[0].inverseMass+boxes[1].inverseMass;
        for (int i=0;i<2;++i) {
            const auto push=normal*((i?1.f:-1.f)*boxes[i].inverseMass/inverseMass);
            players[i].position+=push*depth;
            if (closing>0) players[i].velocity+=push*(1.22f*closing);
        }
        // Transfer any correction blocked by a side wall back to the other car.
        for (int i=0;i<2;++i) {
            auto& z=players[i].position.z;
            const float limit=9.06f-boxes[i].extent({0,0,1});
            const float clamped=std::clamp(z,-limit,limit);
            players[1-i].position.z+=clamped-z;
            z=clamped;
        }
    }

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
            auto& lane = lanes[i];
            lane.step(players[i], *assets[i], inputs[i], dt, true);
            if (!lane.done() && raceElapsed>=61.5f) {
                lane.timedOut=true;
                lane.phase=Phase::Fouled;
            }
        }
        if (result >= 0) return;
        if (lanes[0].phase==Phase::Racing && lanes[1].phase==Phase::Racing)
            contact(assets);
        if (!lanes[0].done() || !lanes[1].done()) return;
        const bool first = lanes[0].phase == Phase::Finished;
        const bool second = lanes[1].phase == Phase::Finished;
        if (first && second) {
            const float delta = lanes[0].total() - lanes[1].total();
            result = std::abs(delta) < .0005f ? 2 : delta < 0 ? 0 : 1;
        } else if (first || second) result = first ? 0 : 1;
        else result = 3;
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
