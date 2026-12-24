#pragma once

#include "driving.hpp"

#include <algorithm>
#include <cmath>

// Time the launch at the physics rate, independently of frame rate and pause.
struct DragRace {
    enum class Phase { Waiting, Countdown, Racing, Finished, Fouled };
    Phase phase = Phase::Waiting;
    float elapsed = 0, reaction = -1, elapsedTime = 0, trapMph = 0;
    bool leftLane = false;


    int signal() const {
        if (phase == Phase::Fouled) return 5;
        if (phase == Phase::Racing || phase == Phase::Finished) return 4;
        if (phase != Phase::Countdown) return 0;
        return std::min(3, 1 + int(elapsed / .5f));
    }

    void reset(CarState& car, int side = 1) {
        *this = {};
        car.position = {0, 0, 4.f * side};
        car.heading = 0;
    }

    void step(CarState& car, const CarAsset& asset, DriveInput input, float dt, int side = 1) {
        // Hold the car on its marks while the two launch inputs are being pressed.
        if (phase == Phase::Waiting) {
            if (input.launch) phase = Phase::Countdown;
            else input = {0, 0, true};
        }
        if (phase == Phase::Countdown && !input.launch) phase = Phase::Fouled;
        if (phase == Phase::Fouled) input = {0, 0, true};
        const float previous = car.position.x;
        drive(car, asset, input, dt, nullptr, Course::DragStrip);

        const float across = side * car.position.z;
        if (across < 1.35f || across > 8.f || car.position.x < -2.f) {
            if (phase != Phase::Finished && phase != Phase::Fouled) {
                phase = Phase::Fouled;
                leftLane = true;
            }
            car.position.z = side * std::clamp(across, 1.35f, 8.f);
            car.velocity.z = 0;
        }
        if (car.position.x < -35.f || car.position.x > 808.f) {
            car.position.x = std::clamp(car.position.x, -35.f, 808.f);
            car.velocity.x = 0;
        }
        if (phase == Phase::Countdown) {
            elapsed += dt;
            if (elapsed >= 1.5f - .00001f) {
                phase = Phase::Racing;
                elapsed = 0;
            }
        } else if (phase == Phase::Racing) {
            // Reaction ends when the driver releases staging. ET excludes reaction.
            if (reaction < 0 && !input.launch) reaction = elapsed;
            elapsed += dt;
            if (reaction < 0) return;
            elapsedTime = elapsed - reaction;
            if (car.position.x >= dragFinish) {
                // Interpolate within the last tick for the finish-line beam.
                elapsedTime -= dt * (car.position.x - dragFinish) / (car.position.x - previous);
                phase = Phase::Finished;
                trapMph = glm::length(car.velocity) * metersPerSecondToMph;
            }
        }
    }
};
