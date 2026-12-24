#pragma once

#include "driving.hpp"

struct ChaseCamera {
    float yaw = 0.0f;
    float pitch = 0.0f;
    float recenterDelay = 0.0f;
    float speedEffect = 0.0f;
    float vibrationPhase = 0.0f;
    bool offsetForJet = false;

    void orbit(const glm::vec2& delta);
    void update(const glm::vec2& mouseDelta, bool looking, float dt);
    void updateStick(glm::vec2 look, float dt);
    void updateSpeed(float metersPerSecond, float dt);
};

struct ChaseView {
    glm::vec3 eye;
    glm::vec3 target;
    float fov;
};

ChaseView chaseView(const ChaseCamera& camera, const CarState& car, CarModel model,
                    const CampWorld* camp, bool zone, bool menu = false, bool titleDrift = false);
