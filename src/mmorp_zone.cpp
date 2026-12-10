#include "mmorp_zone.hpp"
#include "driving.hpp"

#include <algorithm>
#include <array>
#include <limits>

namespace {

constexpr std::array<glm::vec3, 14> coursePoints{{
    {0, 4, 0}, {62, 5, 0}, {121, 17, 11}, {171, 18, 45}, {185, 10, 96},
    {158, 0, 137}, {105, 7, 145}, {56, 15, 123}, {10, 12, 141},
    {-47, 0, 164}, {-108, -8, 143}, {-128, -2, 89}, {-112, 7, 35}, {-62, 4, 4}
}};
constexpr int samplesPerCurve = 20;
constexpr int curveCount = static_cast<int>(coursePoints.size());

glm::vec2 horizontal(const glm::vec3& point) { return {point.x, point.z}; }

struct RoadCurve {
    glm::vec4 a, b, c, d, e, f;
};

const auto roadCurves = [] {
    std::array<glm::vec4, curveCount> profile;
    for (int i = 0; i < curveCount; ++i) {
        const auto a = coursePoints[(i + curveCount - 1) % curveCount];
        const auto b = coursePoints[i];
        const auto c = coursePoints[(i + 1) % curveCount];
        const auto tangent = horizontal((c - a) * 0.5f);
        const auto acceleration = horizontal(a - 2.0f * b + c);
        const float curvature = (tangent.x * acceleration.y - tangent.y * acceleration.x) /
                                std::pow(glm::dot(tangent, tangent), 1.5f);
        profile[i] = {b, std::clamp(-curvature * 8.5f, -0.23f, 0.23f)};
    }
    std::array<RoadCurve, curveCount> curves;
    for (int i = 0; i < curveCount; ++i) {
        const auto a = profile[(i + curveCount - 1) % curveCount];
        const auto b = profile[i];
        const auto c = profile[(i + 1) % curveCount];
        const auto d = profile[(i + 2) % curveCount];
        const auto velocity = (c - a) * 0.5f;
        const auto halfAcceleration = (a - 2.0f * b + c) * 0.5f;
        const auto positionError = c - b - velocity - halfAcceleration;
        const auto velocityError = (d - b) * 0.5f - velocity - 2.0f * halfAcceleration;
        const auto accelerationError = b - 2.0f * c + d - 2.0f * halfAcceleration;
        // Match position, slope and curvature at both ends, including the lap seam.
        curves[i] = {b, velocity, halfAcceleration,
            10.0f * positionError - 4.0f * velocityError + 0.5f * accelerationError,
            -15.0f * positionError + 7.0f * velocityError - accelerationError,
            6.0f * positionError - 3.0f * velocityError + 0.5f * accelerationError};
    }
    return curves;
}();

float wrapParameter(float parameter)
{
    return parameter - curveCount * std::floor(parameter / curveCount);
}

struct RoadSample {
    glm::vec3 center;
    glm::vec3 forward;
    glm::vec3 acceleration;
    glm::vec3 side;

    glm::vec3 normal(float parameter, float across) const;
};

RoadSample sampleRoad(float parameter)
{
    const float wrapped = wrapParameter(parameter);
    const int i = static_cast<int>(wrapped) % curveCount;
    const float t = wrapped - std::floor(wrapped);
    const auto& c = roadCurves[i];
    const auto point = c.a + t * (c.b + t * (c.c + t * (c.d + t * (c.e + t * c.f))));
    const auto forward = glm::vec3(c.b + t * (2.0f * c.c + t * (3.0f * c.d + t * (4.0f * c.e + t * 5.0f * c.f))));
    const auto acceleration = glm::vec3(2.0f * c.c + t * (6.0f * c.d + t * (12.0f * c.e + t * 20.0f * c.f)));
    const auto tangent = glm::normalize(horizontal(forward));
    return {glm::vec3(point), forward, acceleration, glm::normalize(glm::vec3(-tangent.y, point.w, tangent.x))};
}

glm::vec3 RoadSample::normal(float parameter, float across) const
{
    constexpr float step = 0.002f;
    const auto bankChange = (sampleRoad(parameter + step).side - sampleRoad(parameter - step).side) / (2.0f * step);
    return glm::normalize(glm::cross(side, forward + across * bankChange));
}

std::vector<ZoneRoadPoint> makeRoad()
{
    std::vector<ZoneRoadPoint> points;
    constexpr int count = curveCount * samplesPerCurve;
    points.reserve(count + 1);
    for (int i = 0; i <= count; ++i) {
        const auto point = sampleRoad(static_cast<float>(i) / samplesPerCurve);
        const float distance = points.empty() ? 0.0f : points.back().distance + glm::length(point.center - points.back().center);
        points.push_back({point.center, point.side, distance});
    }
    return points;
}

float projectRoad(glm::vec2 query, bool nearby)
{
    const auto& points = zoneRoad();
    constexpr float searchRadius = zoneRoadHalfWidth + 2.0f;
    float best = nearby ? searchRadius * searchRadius : std::numeric_limits<float>::max();
    float parameter = -1.0f;
    for (std::size_t i = 1; i < points.size(); ++i) {
        const auto offset = query - horizontal(points[i - 1].center);
        if (nearby && (std::abs(offset.x) > 13.0f || std::abs(offset.y) > 13.0f)) continue;
        const auto delta = horizontal(points[i].center - points[i - 1].center);
        const float t = std::clamp(glm::dot(offset, delta) / glm::dot(delta, delta), 0.0f, 1.0f);
        const auto error = offset - t * delta;
        const float squared = glm::dot(error, error);
        if (squared < best) {
            parameter = (static_cast<float>(i - 1) + t) / samplesPerCurve;
            best = squared;
        }
    }
    if (parameter < 0.0f) return parameter;
    // The sampled chords only seed the search. Contact height comes from the spline.
    for (int i = 0; i < 3; ++i) {
        const auto point = sampleRoad(parameter);
        const auto tangent = horizontal(point.forward);
        const auto offset = query - horizontal(point.center);
        const float denominator = glm::dot(tangent, tangent) - glm::dot(offset, horizontal(point.acceleration));
        if (std::abs(denominator) < 1.0f) break;
        parameter += std::clamp(glm::dot(offset, tangent) / denominator, -0.08f, 0.08f);
    }
    return wrapParameter(parameter);
}

} // namespace

const std::vector<ZoneRoadPoint>& zoneRoad()
{
    static const auto points = makeRoad();
    return points;
}

ZoneRoadPoint zoneRoadAt(float distance)
{
    const auto& points = zoneRoad();
    const float length = points.back().distance;
    distance = std::fmod(distance, length);
    if (distance < 0.0f) distance += length;
    if (distance >= length) distance = 0.0f;
    const auto end = std::upper_bound(points.begin(), points.end(), distance,
        [](float value, const ZoneRoadPoint& point) { return value < point.distance; });
    const auto& a = *(end - 1);
    const float t = (distance - a.distance) / (end->distance - a.distance);
    const auto point = sampleRoad((static_cast<float>(end - points.begin() - 1) + t) / samplesPerCurve);
    return {point.center, point.side, distance};
}

float zoneRoadDistance(const glm::vec3& position)
{
    const auto& points = zoneRoad();
    const float sample = projectRoad(horizontal(position), false) * samplesPerCurve;
    const auto i = std::min(static_cast<std::size_t>(sample), points.size() - 2);
    return glm::mix(points[i].distance, points[i + 1].distance, sample - static_cast<float>(i));
}

GroundContact zoneSurface(const glm::vec3& position, glm::vec3* normal)
{
    const auto query = horizontal(position);
    const float parameter = projectRoad(query, true);
    if (parameter < 0.0f) return {0.0f, GroundSurface::Asphalt, false};
    const auto road = sampleRoad(parameter);
    const auto side = horizontal(road.side);
    const float across = glm::dot(query - horizontal(road.center), side) / glm::dot(side, side);
    if (std::abs(across) > zoneRoadHalfWidth + 0.0001f) return {0.0f, GroundSurface::Asphalt, false};
    if (normal) *normal = road.normal(parameter, across);
    return {road.center.y + road.side.y * across, GroundSurface::Asphalt};
}

MeshPart buildZoneRoad()
{
    constexpr int intervals = curveCount * samplesPerCurve * 3;
    constexpr std::uint32_t row = 8;
    MeshPart deck;
    deck.surface.metallic = 0.35f;
    deck.surface.roughness = 0.46f;
    deck.surface.clearcoat = 0.12f;
    deck.surface.clearcoatRoughness = 0.28f;
    deck.vertices.reserve((intervals + 1) * row);
    deck.indices.reserve(intervals * 24);
    const auto& points = zoneRoad();
    for (int i = 0; i <= intervals; ++i) {
        const float parameter = static_cast<float>(i) / (samplesPerCurve * 3);
        const auto point = sampleRoad(parameter);
        const float distance = i == intervals ? points.back().distance :
            glm::mix(points[i / 3].distance, points[i / 3 + 1].distance, (i % 3) / 3.0f);
        const auto left = point.center - point.side * zoneRoadHalfWidth;
        const auto right = point.center + point.side * zoneRoadHalfWidth;
        const auto leftNormal = point.normal(parameter, -zoneRoadHalfWidth);
        const auto rightNormal = point.normal(parameter, zoneRoadHalfWidth);
        const auto wall = glm::normalize(glm::vec3(point.side.x, 0.0f, point.side.z));
        const glm::vec2 leftUv{distance, -zoneRoadHalfWidth}, rightUv{distance, zoneRoadHalfWidth};
        constexpr glm::vec3 bottom{0, -0.44f, 0};
        const auto start = static_cast<std::uint32_t>(deck.vertices.size());
        deck.vertices.insert(deck.vertices.end(), {
            {left, leftNormal, leftUv}, {right, rightNormal, rightUv},
            {right, wall, rightUv}, {right + bottom, wall, rightUv},
            {right + bottom, -rightNormal, rightUv}, {left + bottom, -leftNormal, leftUv},
            {left + bottom, -wall, leftUv}, {left, -wall, leftUv}
        });
        if (i == 0) continue;
        for (std::uint32_t j = 0; j < row; j += 2) {
            const std::uint32_t a = start + j, b = a + 1;
            deck.indices.insert(deck.indices.end(), {a - row, b - row, b, a - row, b, a});
        }
    }
    return deck;
}

void ZoneRecovery::reset(glm::vec3 position)
{
    lastGrounded_ = position;
    elapsed_ = -1.0f;
}

bool ZoneRecovery::update(CarState& car, const CarAsset& asset, float dt)
{
    if (!falling()) {
        if (car.grounded) {
            lastGrounded_ = car.position;
        } else if (car.position.y < lastGrounded_.y - 3.0f) {
            const auto below = zoneSurface(car.position);
            if (!below.supported || car.position.y < below.height - 0.5f) elapsed_ = 0.0f;
        }
        return false;
    }

    const float next = elapsed_ + dt;
    const bool respawned = elapsed_ < fadeOut && next >= fadeOut;
    if (respawned) {
        CarState respawn;
        respawn.setup = car.setup;
        respawn.automatic = car.automatic;
        respawn.driveModeIndex = car.driveModeIndex;
        placeOnZoneRoad(respawn, asset, zoneRoadDistance(lastGrounded_) - 3.5f);
        car = respawn;
    }
    elapsed_ = next >= fadeOut + blackHold + fadeIn ? -1.0f : next;
    return respawned;
}

float ZoneRecovery::fade() const
{
    if (!falling()) return 0.0f;
    if (elapsed_ < fadeOut) return glm::smoothstep(0.0f, fadeOut, elapsed_);
    return 1.0f - glm::smoothstep(fadeOut + blackHold, fadeOut + blackHold + fadeIn, elapsed_);
}
