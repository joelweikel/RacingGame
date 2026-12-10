#pragma once

#include "car.hpp"
#include "course.hpp"

struct CarState;

struct ZoneRoadPoint {
    glm::vec3 center;
    glm::vec3 side;
    float distance;
    glm::vec3 at(float lateral) const { return center + side * lateral; }
};

inline constexpr float zoneRoadHalfWidth = 6.7f;

const std::vector<ZoneRoadPoint>& zoneRoad();
ZoneRoadPoint zoneRoadAt(float distance);
GroundContact zoneSurface(const glm::vec3& position, glm::vec3* normal = nullptr);
float zoneRoadDistance(const glm::vec3& position);
MeshPart buildZoneRoad();

class ZoneRecovery {
public:
    void reset(glm::vec3 position);
    bool falling() const { return elapsed_ >= 0.0f; }
    bool canDrive() const { return elapsed_ < fadeOut; }
    bool update(CarState& car, const CarAsset& asset, float dt);
    float fade() const;

private:
    static constexpr float fadeOut = 0.33f, blackHold = 0.07f, fadeIn = 0.47f;
    glm::vec3 lastGrounded_{0.0f};
    float elapsed_ = -1.0f;
};
