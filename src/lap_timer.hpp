#pragma once

#include "course.hpp"

#include <array>
#include <vector>

struct LapTimes {
    double last = 0.0;
    double fastest = 0.0;
};

struct LapGate {
    glm::vec3 center;
    glm::vec2 forward;
    float halfWidth;
};

const std::vector<LapGate>& lapGates(Course course);

class LapTimer {
public:
    void load();
    void save() const;
    void startSession(Course course);
    bool update(glm::vec3 before, glm::vec3 after, float dt);
    void recovered() { clean_ = false; }
    const LapTimes* times() const;
    double elapsed() const { return elapsed_; }
    bool running() const { return running_; }
    bool clean() const { return clean_; }

private:
    std::array<LapTimes, 2> records_{};
    Course course_ = Course::TestGrid;
    std::size_t nextGate_ = 0;
    double elapsed_ = 0.0;
    bool running_ = false;
    bool clean_ = true;
};
