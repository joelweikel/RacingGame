#pragma once

#include <cmath>
#include <glm/glm.hpp>

class CampWorld;

enum class Course { TestGrid, DustlineOval, DerelictCamp, Autobahn, MmorpZone, DragStrip = 5 };
enum class GroundSurface { Asphalt, Dirt, Gravel, Sand };

inline constexpr float ovalStraightHalfLength = 46.0f;
inline constexpr float ovalTurnRadius = 26.0f;
inline constexpr float ovalRoadHalfWidth = 5.6f;
inline constexpr float dragFinish = 402.336f;

inline constexpr float autobahnRepeat = 2048.0f;
inline constexpr float autobahnFrequency = 6.28318530718f / autobahnRepeat;
inline constexpr float autobahnBend = 96.0f;
inline constexpr float autobahnLaneWidth = 3.75f;
inline constexpr float autobahnMedianHalfWidth = 0.85f;
inline constexpr float autobahnRoadHalfWidth = autobahnMedianHalfWidth + 2.60f * autobahnLaneWidth;
inline constexpr float autobahnSpawnLane = autobahnMedianHalfWidth + 1.5f * autobahnLaneWidth;
inline constexpr float autobahnGuardrailOffset = autobahnRoadHalfWidth + 0.55f;
inline constexpr float autobahnMedianBaseHalfWidth = 0.34f;
inline constexpr float autobahnGuardrailHalfWidth = 0.17f;
inline constexpr glm::vec4 autobahnShape{autobahnFrequency, autobahnBend, autobahnMedianHalfWidth, autobahnLaneWidth};

inline double autobahnPhase(double x)
{
    return std::remainder(x, autobahnRepeat) * (6.283185307179586 / autobahnRepeat);
}

inline double autobahnCenter(double x)
{
    return autobahnBend * (1.0 - std::cos(autobahnPhase(x)));
}

inline double autobahnSlope(double x)
{
    return autobahnBend * autobahnFrequency * std::sin(autobahnPhase(x));
}

inline double autobahnRoadOffset(double x, double z)
{
    return (z - autobahnCenter(x)) / std::hypot(1.0, autobahnSlope(x));
}

struct GroundContact {
    float height;
    GroundSurface surface;
    bool supported = true;
};

GroundContact groundContact(Course course, const CampWorld* camp, const glm::vec3& position, float groundHeight);

constexpr float groundGrip(GroundSurface surface)
{
    switch (surface) {
    case GroundSurface::Dirt: return 0.57f;
    case GroundSurface::Gravel: return 0.72f;
    case GroundSurface::Sand: return 0.52f;
    case GroundSurface::Asphalt: return 1.0f;
    }
    return 1.0f;
}
