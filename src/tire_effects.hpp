#pragma once

#include "driving.hpp"

#include <deque>

#include "graphics.hpp"

class TireEffects {
public:
    explicit TireEffects(std::size_t markLimit = 3072, float smokeDensity = 1.0f);
    ~TireEffects();

    TireEffects(const TireEffects&) = delete;
    TireEffects& operator=(const TireEffects&) = delete;

    void update(const CarAsset& asset, const CarState& car, float dt, const CampWorld* camp = nullptr,
                Course course = Course::TestGrid);
    void clear();
    void shiftOrigin(const glm::vec3& shift);
    void renderContactShadow(const CarAsset& asset, const CarState& car, const glm::mat4& viewProjection);
    void renderMarks(const glm::mat4& viewProjection, std::size_t fadeTail = 0, bool groundDepth = false);
    void renderSmoke(const glm::mat4& viewProjection, const glm::mat4& view, const glm::vec3& eye, bool night);
    glm::vec4 renderJet(const CarAsset& asset, const CarState& car, const glm::mat4& body,
                       const glm::mat4& viewProjection, const glm::vec3& eye, bool night);

    std::size_t markCount() const { return marks_.size(); }
    std::size_t smokeCount() const { return smoke_.size(); }

private:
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

    struct EffectVertex {
        glm::vec3 position;
        glm::vec2 uv;
        float opacity;
        float kind = 0.0f;
    };

    enum class Pass { Marks, Smoke, Shadow };
    float random();
    void beginBatch(const glm::mat4& viewProjection, bool night);
    void drawBatch(Pass pass);

    std::array<Emitter, 4> emitters_{};
    std::deque<Mark> marks_;
    std::vector<Smoke> smoke_;
    std::vector<const Smoke*> sortedSmoke_;
    std::vector<EffectVertex> vertices_;
    const std::size_t markLimit_;
    const float smokeDensity_;
    std::uint32_t randomState_ = 1234567u;
    float exhaustCredit_ = 0.0f;
    GLuint program_ = 0;
    GLuint vertexArray_ = 0;
    GLuint buffer_ = 0;
    GLint viewProjection_ = -1;
    GLint effectPass_ = -1;
    GLint night_ = -1;
    GLuint jetProgram_ = 0;
    GLuint jetArray_ = 0;
    GLint jetToClip_ = -1;
    GLint jetEye_ = -1;
    GLint jetState_ = -1;
};
