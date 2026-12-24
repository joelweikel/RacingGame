#pragma once

#include "driving.hpp"

#include <algorithm>
#include <cmath>

// Time the launch at the physics rate, independently of frame rate and pause.
struct DragRace {
    enum class Phase { Waiting, Countdown, Racing, Finished, Fouled };
    Phase phase = Phase::Waiting;
    float elapsed = 0, reaction = -1, elapsedTime = 0, trapMph = 0;
    float zeroToSixty = -1, eighthMile = -1;
    bool leftLane = false, timedOut = false;

    bool done() const { return phase==Phase::Finished || phase==Phase::Fouled; }
    float total() const { return reaction+elapsedTime; }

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

    void step(CarState& car, const CarAsset& asset, DriveInput input, float dt, bool shared = false) {
        // Hold the car on its marks while the two launch inputs are being pressed.
        if (phase == Phase::Waiting) {
            if (input.launch) phase = Phase::Countdown;
            else input = {0, 0, true};
        }
        if (phase == Phase::Countdown && !input.launch) phase = Phase::Fouled;
        // Once the beam is broken only the brakes control the car.
        if (done()) input = {0,0,true,false,true};
        const float previous = car.position.x;
        const float beforeSpeed = glm::length(car.velocity);
        drive(car, asset, input, dt, nullptr, Course::DragStrip);

        if (done()) {
            // Guarantee enough stopping distance even with a very fast or sliding car.
            const float remaining = std::max(1.f,805.f-previous);
            const float decel = std::max(7.f,beforeSpeed*beforeSpeed/(2.f*remaining));
            const float speed = glm::length(car.velocity);
            const float limit = std::max(0.f,beforeSpeed-dt*decel);
            if (speed>limit) car.velocity *= limit/speed;
            if (limit<.25f || speed<.25f) {
                car.velocity = {};
                car.yawRate = 0;
                for (auto& wheel : car.wheels) wheel.angularSpeed = 0;
            }
        }
        if (shared) {
            if (std::abs(car.position.z)>8.f) {
                car.position.z = std::copysign(8.f,car.position.z);
                if (car.position.z*car.velocity.z>0) car.velocity.z *= -.15f;
            }
        } else if (car.position.z < 1.35f || car.position.z > 8.f || car.position.x < -2.f) {
            if (phase != Phase::Finished && phase != Phase::Fouled) {
                phase = Phase::Fouled;
                leftLane = true;
            }
            car.position.z = std::clamp(car.position.z, 1.35f, 8.f);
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
            const float speed = glm::length(car.velocity);
            const auto fraction = [](float start,float end,float beam) {
                return end>start ? std::clamp((beam-start)/(end-start),0.f,1.f) : 0.f;
            };
            const float finish = fraction(previous,car.position.x,dragFinish);
            constexpr float sixty = 60.f/metersPerSecondToMph;
            if (zeroToSixty<0 && speed>=sixty) {
                const float t = fraction(beforeSpeed,speed,sixty);
                if (car.position.x<dragFinish || t<=finish) zeroToSixty = elapsedTime-dt*(1-t);
            }
            if (eighthMile<0 && car.position.x>=dragFinish*.5f)
                eighthMile = elapsedTime-dt*(1-fraction(previous,car.position.x,dragFinish*.5f));
            if (car.position.x >= dragFinish) {
                elapsedTime -= dt*(1-finish);
                phase = Phase::Finished;
                trapMph = glm::mix(beforeSpeed,speed,finish)*metersPerSecondToMph;
                car.brakeLights = true;
            }
        }
    }
};
