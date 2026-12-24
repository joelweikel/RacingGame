#pragma once

#include "driving.hpp"
#include <deque>

class TireSimulation {
public:
    explicit TireSimulation(std::size_t markLimit, float smokeDensity);
    void update(const CarAsset& asset, const CarState& car, float dt, const CampWorld* camp = nullptr,
                Course course = Course::TestGrid);
    void clear();
    void shiftOrigin(const glm::vec3& shift);

    std::size_t markCount() const { return marks_.size(); }
    std::size_t smokeCount() const { return smoke_.size(); }

    enum class ParticleKind { TireSmoke, Soot, Flame, DirtDust, GravelDust, SandDust, JetVapor };

    struct Emitter {
        glm::vec3 lastMark{0.0f};
        glm::vec3 markSide{0.0f};
        float markOpacity = 0.0f;
        float smokeCredit = 0.0f;
        bool marking = false;
    };

    struct Mark {
        glm::vec3 start;
        glm::vec3 end;
        glm::vec3 startSide;
        glm::vec3 endSide;
        float startOpacity;
        float endOpacity;
    };

    struct Smoke {
        glm::vec3 position;
        glm::vec3 velocity;
        float time = 0.0f;
        float lifetime;
        float radius;
        float strength;
        float angle;
        ParticleKind kind = ParticleKind::TireSmoke;
    };

    const std::deque<Mark>& marks() const { return marks_; }
    const std::vector<Smoke>& particles() const { return smoke_; }

protected:
    static constexpr std::size_t maxSmoke = 256;
    std::array<Emitter, 4> emitters_{};
    std::deque<Mark> marks_;
    std::vector<Smoke> smoke_;
    const std::size_t markLimit_;
    const float smokeDensity_;
    std::uint32_t randomState_ = 1234567u;
    float exhaustCredit_ = 0.0f;
    float random();
};
