#include "lap_timer.hpp"
#include "dustline.hpp"
#include "mmorp_zone.hpp"

#include <optional>

namespace {

constexpr float pi = 3.14159265359f;

std::vector<LapGate> ovalGates()
{
    constexpr float r = ovalTurnRadius;
    constexpr float l = ovalStraightHalfLength;
    constexpr float straight = 2.0f * l;
    constexpr float bend = r * pi;
    constexpr float length = 2.0f * (straight + bend);
    constexpr int count = 26;
    std::vector<LapGate> gates;
    gates.reserve(count);
    for (int i = 0; i < count; ++i) {
        const float s = std::fmod(l + dustline::start + i * length / count, length);
        glm::vec2 point, forward;
        if (s < straight) {
            point = {s - l, 0};
            forward = {1, 0};
        } else if (s < straight + bend) {
            const float angle = (s - straight) / r;
            point = {l + r * std::sin(angle), r - r * std::cos(angle)};
            forward = {std::cos(angle), std::sin(angle)};
        } else if (s < 2.0f * straight + bend) {
            point = {l - (s - straight - bend), 2.0f * r};
            forward = {-1, 0};
        } else {
            const float angle = (s - 2.0f * straight - bend) / r;
            point = {-l - r * std::sin(angle), r + r * std::cos(angle)};
            forward = {-std::cos(angle), -std::sin(angle)};
        }
        gates.push_back({{point.x, 0, point.y}, forward, ovalRoadHalfWidth});
    }
    return gates;
}

std::vector<LapGate> zoneGates()
{
    constexpr float spacing = 13.0f;
    const float length = zoneRoad().back().distance;
    const int count = static_cast<int>(std::ceil(length / spacing));
    std::vector<LapGate> gates;
    gates.reserve(count);
    for (int i = 0; i < count; ++i) {
        const auto point = zoneRoadAt(i * length / count);
        gates.push_back({point.center, glm::normalize(glm::vec2(point.side.z, -point.side.x)), zoneRoadHalfWidth});
    }
    return gates;
}

std::optional<float> crossing(const LapGate& gate, glm::vec3 before, glm::vec3 after, bool reverse = false)
{
    const auto normal = reverse ? -gate.forward : gate.forward;
    const auto offset = before - gate.center;
    const auto end = after - gate.center;
    const float a = glm::dot(glm::vec2(offset.x, offset.z), normal);
    const float b = glm::dot(glm::vec2(end.x, end.z), normal);
    if (a > 0.0f || b <= 0.0f) return std::nullopt;
    const float fraction = -a / (b - a);
    const auto hit = glm::mix(offset, end, fraction);
    const float across = glm::dot(glm::vec2(hit.x, hit.z), glm::vec2(-normal.y, normal.x));
    // Each checkpoint is the bounded entry face of the next track section.
    if (std::abs(across) > gate.halfWidth || hit.y < -2.0f || hit.y > 5.0f) return std::nullopt;
    return fraction;
}

} // namespace

const std::vector<LapGate>& lapGates(Course course)
{
    static const auto oval = ovalGates();
    static const auto zone = zoneGates();
    static const std::vector<LapGate> none;
    if (course == Course::DustlineOval) return oval;
    if (course == Course::MmorpZone) return zone;
    return none;
}

const LapTimes* LapTimer::times() const
{
    if (course_ == Course::DustlineOval) return &records_[0];
    if (course_ == Course::MmorpZone) return &records_[1];
    return nullptr;
}

void LapTimer::startSession(Course course)
{
    course_ = course;
    nextGate_ = 1;
    elapsed_ = 0.0;
    running_ = false;
    clean_ = true;
}

bool LapTimer::update(glm::vec3 before, glm::vec3 after, float dt)
{
    const auto& gates = lapGates(course_);
    if (gates.empty()) return false;
    if (crossing(gates.front(), before, after, true)) {
        startSession(course_);
        return false;
    }
    if (const auto fraction = crossing(gates.front(), before, after)) {
        const bool completed = running_ && nextGate_ == gates.size();
        if (completed) {
            auto& record = records_[course_ == Course::DustlineOval ? 0 : 1];
            record.last = elapsed_ + dt * *fraction;
            if (clean_ && (record.fastest == 0.0 || record.last < record.fastest)) record.fastest = record.last;
        }
        startSession(course_);
        running_ = true;
        elapsed_ = dt * (1.0f - *fraction);
        return completed;
    } else if (running_) {
        elapsed_ += dt;
        if (nextGate_ < gates.size() && crossing(gates[nextGate_], before, after)) ++nextGate_;
    }
    return false;
}
