#pragma once

#include "car.hpp"
#include "camp_lights.hpp"
#include "course.hpp"
#include "vehicle_lights.hpp"

inline constexpr unsigned pathZoneRoad = 4;

struct PathInstance {
    const std::shared_ptr<const MeshPart>* mesh = nullptr;
    glm::mat4 model{1.0f};
    glm::vec3 color{1.0f};
    glm::vec3 emission{0.0f};
    unsigned kind = 0;
    unsigned movingSlot = 0;
    bool ghost = false;
};

struct PathView {
    glm::mat4 viewProjection{1.0f};
    glm::vec3 eye{0.0f};
    glm::vec3 sun{0.0f, 1.0f, 0.0f};
    VehicleLights lights;
    CampLights streetlights{};
    glm::dvec2 origin{0.0};
    glm::vec3 oval{0.0f};
    glm::vec3 zone{0.0f}; // Length, half-width, animation time.
    float distance = 0.0f;
    unsigned scene = 0;
    Course course = Course::TestGrid;
    bool night = false;
    bool studio = false;
    unsigned samples = 1;
    CarSetup setup;
    float ghostCoverage = 1.f;
    bool detailedTrack = false;
};

class PathTracer {
public:
    static std::shared_ptr<PathTracer> acquire(bool secondView);
    static bool available();
    ~PathTracer();

    bool trace(const PathView& view, const std::vector<PathInstance>& instances, int width, int height);
    void composite();
    void resetHistory();

private:
    class State;
    PathTracer();
    std::unique_ptr<State> state_;
};
