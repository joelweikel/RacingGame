#pragma once

#include "tire_simulation.hpp"
#include "graphics.hpp"

class TireEffects : public TireSimulation {
public:
    explicit TireEffects(std::size_t markLimit = 3072, float smokeDensity = 1.0f);
    ~TireEffects();

    TireEffects(const TireEffects&) = delete;
    TireEffects& operator=(const TireEffects&) = delete;

    void renderContactShadow(const CarAsset& asset, const CarState& car, const glm::mat4& viewProjection);
    void renderMarks(const glm::mat4& viewProjection, std::size_t fadeTail = 0);
    void renderSmoke(const glm::mat4& viewProjection, const glm::mat4& view, const glm::vec3& eye, bool night);
    glm::vec4 renderJet(const CarAsset& asset, const CarState& car, const glm::mat4& body,
                       const glm::mat4& viewProjection, const glm::vec3& eye, bool night);

private:
    struct EffectVertex {
        glm::vec3 position;
        glm::vec2 uv;
        float opacity;
        float kind = 0.0f;
    };

    enum class Pass { Marks, Smoke, Shadow };
    void beginBatch(const glm::mat4& viewProjection, bool night);
    void drawBatch(Pass pass);

    std::vector<const Smoke*> sortedSmoke_;
    std::vector<EffectVertex> vertices_;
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
