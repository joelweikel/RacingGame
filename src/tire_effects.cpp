#include "tire_effects.hpp"
#include "camp.hpp"
#include "shader.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include <glm/gtc/type_ptr.hpp>

namespace {

constexpr glm::vec3 up{0.0f, 1.0f, 0.0f};
constexpr std::size_t maxSmoke = 256;

constexpr const char* vertexShader = R"glsl(
layout (location = 0) in vec3 position;
layout (location = 1) in vec2 uv;
layout (location = 2) in float opacity;
layout (location = 3) in float kind;
uniform mat4 uViewProjection;
out vec2 shape;
out float strength;
flat out float particle;
void main() {
    gl_Position = uViewProjection * vec4(position, 1.0);
    shape = uv;
    strength = opacity;
    particle = kind;
}
)glsl";

constexpr const char* fragmentShader = R"glsl(
in vec2 shape;
in float strength;
flat in float particle;
uniform int uEffectPass;
uniform bool uNight;
out vec4 pixelColor;

float lobe(vec2 center, float radius) {
    return 1.0 - smoothstep(radius * 0.15, radius, length(shape - center));
}

void main() {
    if (uEffectPass == 2) {
        float radius = dot(shape, shape);
        float opacity = exp(-radius * 2.4) * (1.0 - smoothstep(0.6, 1.0, radius));
        pixelColor = vec4(vec3(0.05), opacity * strength);
    } else if (uEffectPass == 1) {
        if (particle == 2.0) {
            float core = lobe(vec2(0.0), 0.75);
            float edge = max(core, 0.52 * lobe(vec2(0.22, -0.18), 0.67));
            vec3 heat = mix(vec3(2.8, 0.19, 0.025), vec3(6.1, 3.5, 0.65), core * core);
            pixelColor = vec4(heat, edge * strength);
            return;
        }
        float cloud = max(lobe(vec2(0.02, -0.08), 0.83), lobe(vec2(-0.33, 0.17), 0.52));
        cloud = max(cloud, 0.87 * lobe(vec2(0.29, 0.28), 0.57));
        cloud *= 0.91 + 0.09 * sin(shape.x * 13.0 + shape.y * 10.0) * cos(shape.y * 16.0);
        if (particle == 6.0) {
            vec3 tint = uNight ? vec3(0.10, 0.17, 0.29) : vec3(0.61, 0.66, 0.73);
            pixelColor = vec4(tint, cloud * strength);
            return;
        }
        vec3 dark = vec3(0.37, 0.46, 0.50);
        vec3 light = vec3(0.80, 0.84, 0.88);
        if (particle == 3.0) {
            dark = vec3(0.26, 0.16, 0.08);
            light = vec3(0.54, 0.36, 0.20);
        } else if (particle == 4.0) {
            dark = vec3(0.33, 0.29, 0.23);
            light = vec3(0.59, 0.53, 0.42);
        } else if (particle == 5.0) {
            dark = vec3(0.48, 0.27, 0.11);
            light = vec3(0.77, 0.54, 0.30);
        }
        vec3 tint = mix(dark, light, clamp(shape.y + 0.55, 0.0, 1.0));
        if (uNight) {
            tint *= vec3(0.15, 0.20, 0.29);
        }
        if (particle == 1.0) tint = uNight ? vec3(0.008, 0.009, 0.011) : vec3(0.023, 0.022, 0.020);
        pixelColor = vec4(tint, cloud * strength);
    } else {
        float edge = 1.0 - smoothstep(0.64, 1.0, abs(shape.x));
        float tread = 0.87 + 0.13 * cos(shape.x * 19.0);
        pixelColor = vec4(0.003, 0.004, 0.005, edge * tread * strength);
    }
}
)glsl";

constexpr const char* jetVertexShader = R"glsl(
uniform mat4 uJetToClip;
out vec3 jetEntry;
void main() {
    const vec2 corners[6] = vec2[6](vec2(0, 0), vec2(1, 0), vec2(1, 1),
                                   vec2(0, 0), vec2(1, 1), vec2(0, 1));
    int face = gl_VertexID / 6;
    vec2 p = corners[gl_VertexID % 6];
    vec3 box;
    if (face == 0) box = vec3(1, p.x, p.y);
    else if (face == 1) box = vec3(0, p.y, p.x);
    else if (face == 2) box = vec3(p.y, 1, p.x);
    else if (face == 3) box = vec3(p.x, 0, p.y);
    else if (face == 4) box = vec3(p.x, p.y, 1);
    else box = vec3(p.y, p.x, 0);
    jetEntry = vec3(box.x, box.yz * 2.0 - 1.0);
    gl_Position = uJetToClip * vec4(jetEntry, 1.0);
}
)glsl";

constexpr const char* jetFragmentShader = R"glsl(
uniform mat4 uJetToClip;
uniform vec3 uJetEye;
uniform vec4 uJetState; // Spool, shock-cell strength, pulse phase, brightness.
in vec3 jetEntry;
out vec4 pixelColor;

void main() {
    vec3 ray = normalize(jetEntry - uJetEye);
    vec3 positive = step(vec3(0.0), ray);
    vec3 bounds = mix(vec3(0.0, -1.0, -1.0), vec3(1.0), positive);
    vec3 farPlane = (bounds - jetEntry) * (2.0 * positive - 1.0) / max(abs(ray), vec3(0.00001));
    const int samples = 40;
    float stepSize = min(farPlane.x, min(farPlane.y, farPlane.z)) / float(samples);
    if (stepSize <= 0.0) discard;

    float spool = uJetState.x;
    float phase = uJetState.z;
    vec3 tint = mix(vec3(2.10, 0.53, 0.12), vec3(0.13, 0.52, 2.40), smoothstep(0.05, 0.78, spool));
    vec3 light = vec3(0.0);
    float transmission = 1.0;
    float front = -1.0;
    for (int i = 0; i < samples; ++i) {
        float distance = (float(i) + 0.5) * stepSize;
        vec3 point = jetEntry + ray * distance;
        float along = clamp(point.x, 0.0, 1.0);
        float width = mix(0.58, 0.88, smoothstep(0.0, 0.22, along)) *
                      (1.0 - 0.98 * smoothstep(0.18, 1.0, along));
        vec2 sway = vec2(sin(along * 28.0 - phase * 2.0), cos(along * 24.0 - phase)) *
                    (0.09 * along);
        float radius = length(point.yz - sway) / width;
        float density = (1.0 - smoothstep(0.2, 1.0, radius)) *
                        (1.0 - smoothstep(0.53, 1.0, along));
        if (density < 0.005) continue;
        if (front < 0.0) front = distance;

        float cell = abs(fract(along * 6.0) - 0.5) * 2.0;
        float diamond = (1.0 - smoothstep(0.58, 1.0, cell + radius * 1.55)) *
                        (1.0 - smoothstep(0.66, 0.98, along)) * uJetState.y;
        float ripple = 0.9 + 0.1 * sin(along * 70.0 - phase * 3.0 + point.y * 15.0 + point.z * 11.0);
        float layer = 1.0 - exp(-density * stepSize * 2.2);
        vec3 heat = tint * (0.38 + 1.08 * spool) * ripple +
                    vec3(0.43, 1.24, 1.6) * (4.6 * diamond + 0.38 * (1.0 - min(radius, 1.0))) * spool;
        light += transmission * layer * heat;
        transmission *= 1.0 - layer;
    }
    if (front < 0.0) discard;
    vec4 clip = uJetToClip * vec4(jetEntry + ray * front, 1.0);
    gl_FragDepth = clip.z / clip.w * 0.5 + 0.5;
    pixelColor = vec4(light * uJetState.w, 0.0);
}
)glsl";

} // namespace

TireEffects::TireEffects(std::size_t markLimit, float smokeDensity)
    : markLimit_(std::max<std::size_t>(1, markLimit)), smokeDensity_(smokeDensity)
{
    smoke_.reserve(maxSmoke);
    sortedSmoke_.reserve(maxSmoke);
    vertices_.reserve(std::max(markLimit_, maxSmoke) * 6);
    program_ = createShaderProgram(vertexShader, fragmentShader);
    viewProjection_ = glGetUniformLocation(program_, "uViewProjection");
    effectPass_ = glGetUniformLocation(program_, "uEffectPass");
    night_ = glGetUniformLocation(program_, "uNight");

    jetProgram_ = createShaderProgram(jetVertexShader, jetFragmentShader);
    jetToClip_ = glGetUniformLocation(jetProgram_, "uJetToClip");
    jetEye_ = glGetUniformLocation(jetProgram_, "uJetEye");
    jetState_ = glGetUniformLocation(jetProgram_, "uJetState");
    glGenVertexArrays(1, &jetArray_);

    glGenVertexArrays(1, &vertexArray_);
    glGenBuffers(1, &buffer_);
    glBindVertexArray(vertexArray_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(EffectVertex), reinterpret_cast<const void*>(offsetof(EffectVertex, position)));
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(EffectVertex), reinterpret_cast<const void*>(offsetof(EffectVertex, uv)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, sizeof(EffectVertex), reinterpret_cast<const void*>(offsetof(EffectVertex, opacity)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(EffectVertex), reinterpret_cast<const void*>(offsetof(EffectVertex, kind)));
    glEnableVertexAttribArray(3);
    glBindVertexArray(0);
}

TireEffects::~TireEffects()
{
    glDeleteVertexArrays(1, &vertexArray_);
    glDeleteBuffers(1, &buffer_);
    glDeleteProgram(program_);
    glDeleteVertexArrays(1, &jetArray_);
    glDeleteProgram(jetProgram_);
}

float TireEffects::random()
{
    randomState_ = randomState_ * 1664525u + 1013904223u;
    return static_cast<float>(randomState_ >> 8) / 16777216.0f;
}

void TireEffects::clear()
{
    emitters_ = {};
    marks_.clear();
    smoke_.clear();
    exhaustCredit_ = 0.0f;
}

void TireEffects::shiftOrigin(const glm::vec3& shift)
{
    for (auto& emitter : emitters_) emitter.lastMark -= shift;
    for (auto& mark : marks_) {
        mark.start -= shift;
        mark.end -= shift;
    }
    for (auto& puff : smoke_) puff.position -= shift;
}

void TireEffects::update(const CarAsset& asset, const CarState& car, float dt, const CampWorld* camp, Course course)
{
    const bool zone = course == Course::MmorpZone;
    const glm::vec3 front = forward(car.heading);
    const glm::vec3 side = glm::cross(front, up);
    const glm::mat3 ground = camp || zone ? campGroundFrame(car) : glm::mat3(front, up, side);
    const float markWidth = std::max(0.065f, asset.wheelHalfWidth * 0.95f);

    for (Smoke& puff : smoke_) {
        puff.time += dt;
        puff.position += puff.velocity * dt;
        puff.velocity *= 1.0f - 0.95f * dt;
    }
    smoke_.erase(std::remove_if(smoke_.begin(), smoke_.end(), [](const Smoke& puff) {
        return puff.time >= puff.lifetime;
    }), smoke_.end());

    const bool jet = isTurbine(asset.model, car.setup.engine);
    const bool diesel = car.setup.isDiesel();
    const float exhaust = electricOnly(asset.model, car) ? 0.0f
                        : jet ? glm::smoothstep(0.20f, 0.90f, car.turbineSpool) * glm::mix(1.0f, 0.55f, car.turbineCoupling)
                              : diesel ? car.soot
                              : (car.afterfire > 0.0f && asset.model != CarModel::Maelstrom ? 1.0f : 0.0f);
    const auto& outlets = car.setup.isDiesel() ? asset.dieselExhaust : asset.gasolineExhaust;
    if (exhaust > 0.0f && !outlets.empty()) {
        const auto model = bodyTransform(asset, car, vehicleTransform(asset, car, camp || zone));
        exhaustCredit_ += exhaust * (jet ? 23.0f : diesel ? 56.0f : 110.0f) * dt;
        while (exhaustCredit_ >= 1.0f) {
            exhaustCredit_ -= 1.0f;
            for (const auto& local : outlets) {
                if (smoke_.size() >= maxSmoke + 128) break;
                const auto outlet = transformExhaust(local, model);
                const glm::vec3 scatter{random() - 0.5f, random() - 0.5f, random() - 0.5f};
                Smoke puff;
                if (jet) {
                    puff.position = outlet.position + outlet.direction * (car.turbinePlumeLength() * (0.71f + random() * 0.23f)) +
                                   scatter * 0.13f;
                    puff.velocity = car.velocity * 0.94f + outlet.direction * (2.1f + random() * 1.9f) +
                                   0.36f * up + scatter * 0.85f;
                    puff.lifetime = 0.75f + random() * 0.62f;
                    puff.radius = 0.16f + random() * 0.18f;
                    puff.strength = 0.10f + exhaust * 0.25f;
                    puff.kind = ParticleKind::JetVapor;
                } else {
                    puff.position = outlet.position + outlet.direction * 0.035f + scatter * 0.04f;
                    puff.velocity = car.velocity * (diesel ? 0.24f : 0.8f) +
                                   outlet.direction * (2.6f + random() * (diesel ? 2.2f : 4.2f)) +
                                   up * (diesel ? 0.78f : 0.15f) + scatter * (diesel ? 1.35f : 0.7f);
                    puff.lifetime = diesel ? 1.35f + random() * 1.25f : 0.065f + random() * 0.105f;
                    puff.radius = diesel ? 0.16f + random() * 0.10f : 0.055f + random() * 0.055f;
                    puff.strength = diesel ? 0.68f + exhaust * 0.28f : 0.87f;
                    puff.kind = diesel ? ParticleKind::Soot : ParticleKind::Flame;
                }
                puff.angle = random() * 6.2831853f;
                smoke_.push_back(puff);
            }
        }
    } else {
        exhaustCredit_ = 0.0f;
    }

    const auto onAsphalt = [&](const glm::vec3& p) {
        const auto contact = groundContact(course, camp, p, asset.groundHeight);
        return contact.supported && contact.surface == GroundSurface::Asphalt;
    };
    for (std::size_t i = 0; i < car.wheels.size(); ++i) {
        Emitter& emitter = emitters_[i];
        const float slip = car.wheels[i].slip;
        const glm::vec3 offset = ground * glm::vec3(asset.hubs[i].x, car.wheels[i].groundTravel, asset.hubs[i].z);
        glm::vec3 contact = car.position + offset;
        const auto groundPatch = groundContact(course, camp, contact, asset.groundHeight);
        if (!groundPatch.supported || (zone && !car.grounded)) {
            emitter.marking = false;
            emitter.smokeCredit = 0.0f;
            continue;
        }
        contact.y = groundPatch.height + (camp || zone ? 0.022f : 0.004f);
        const bool paved = groundPatch.surface == GroundSurface::Asphalt;
        const glm::vec3 hubVelocity = car.velocity + glm::cross(up * car.yawRate, offset);
        const float rollingDust = glm::smoothstep(1.5f, 22.0f, glm::length(hubVelocity));
        if (paved && slip < 0.12f) {
            emitter.marking = false;
            emitter.smokeCredit = 0.0f;
            continue;
        }

        const float opacity = 0.24f + 0.58f * slip;
        if (!paved) {
            emitter.marking = false;
        } else if (!emitter.marking) {
            emitter.lastMark = contact;
            emitter.markSide = ground[2] * markWidth;
            emitter.markOpacity = opacity;
            emitter.marking = true;
        } else {
            const glm::vec3 movement = contact - emitter.lastMark;
            const float distance = glm::length(movement);
            if (distance >= 0.075f) {
                glm::vec3 markSide = glm::cross(movement / distance, ground[1]) * markWidth;
                if (glm::dot(emitter.markSide, markSide) < 0.0f) {
                    markSide = -markSide;
                }
                const bool stripOnAsphalt = (!camp && course == Course::TestGrid) ||
                    (onAsphalt(emitter.lastMark - emitter.markSide) && onAsphalt(emitter.lastMark + emitter.markSide) &&
                     onAsphalt(contact - markSide) && onAsphalt(contact + markSide) &&
                     onAsphalt((contact + emitter.lastMark) * 0.5f));
                if (stripOnAsphalt) {
                    if (marks_.size() == markLimit_) marks_.pop_front();
                    marks_.push_back({emitter.lastMark, contact, emitter.markSide, markSide, emitter.markOpacity, opacity});
                }
                emitter.lastMark = contact;
                emitter.markSide = markSide;
                emitter.markOpacity = opacity;
            }
        }

        const float rate = paved ? 7.0f + 34.0f * slip : 19.0f * rollingDust + 27.0f * slip;
        if (rate <= 0.0f) emitter.smokeCredit = 0.0f;
        emitter.smokeCredit += rate * smokeDensity_ * dt;
        while (emitter.smokeCredit >= 1.0f) {
            emitter.smokeCredit -= 1.0f;
            if (smoke_.size() < maxSmoke) {
                Smoke puff;
                puff.position = contact + up * 0.13f + side * (random() - 0.5f) * 0.22f;
                puff.velocity = hubVelocity * 0.12f + side * (random() - 0.5f) * 1.6f + up * (0.60f + random() * 0.80f);
                puff.lifetime = 1.10f + random() * 0.90f;
                puff.radius = 0.23f + random() * 0.17f;
                puff.strength = (0.15f + 0.31f * slip) * (0.75f + random() * 0.25f);
                puff.angle = random() * 6.2831853f;
                if (!paved) {
                    puff.radius *= 1.2f;
                    puff.strength = 0.23f + 0.22f * rollingDust + 0.24f * slip;
                    puff.kind = groundPatch.surface == GroundSurface::Sand ? ParticleKind::SandDust :
                               groundPatch.surface == GroundSurface::Gravel ? ParticleKind::GravelDust : ParticleKind::DirtDust;
                }
                smoke_.push_back(puff);
            }
        }
    }
}

void TireEffects::drawBatch(Pass pass)
{
    if (vertices_.empty()) {
        return;
    }
    glUniform1i(effectPass_, static_cast<GLint>(pass));
    glBufferData(GL_ARRAY_BUFFER, vertices_.size() * sizeof(EffectVertex), vertices_.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices_.size()));
}

void TireEffects::beginBatch(const glm::mat4& viewProjection, bool night)
{
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glUseProgram(program_);
    glUniformMatrix4fv(viewProjection_, 1, GL_FALSE, glm::value_ptr(viewProjection));
    glUniform1i(night_, night ? GL_TRUE : GL_FALSE);
    glBindVertexArray(vertexArray_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
}

void TireEffects::renderContactShadow(const CarAsset& asset, const CarState& car, const glm::mat4& viewProjection)
{
    const auto front = forward(car.heading);
    const auto side = glm::cross(front, up);
    const auto wheelSpan = asset.hubs[0] - asset.hubs[2];
    const auto center = glm::vec3(car.position.x, asset.groundHeight, car.position.z) +
                        front * (asset.hubs[0].x + asset.hubs[2].x) * 0.5f;
    const auto x = front * (wheelSpan.x * 0.5f + 0.94f);
    const auto y = side * (std::abs(asset.hubs[0].z) + 0.52f);
    const EffectVertex a{center - x - y, {-1, -1}, 0.67f};
    const EffectVertex b{center + x - y, {1, -1}, 0.67f};
    const EffectVertex c{center + x + y, {1, 1}, 0.67f};
    const EffectVertex d{center - x + y, {-1, 1}, 0.67f};
    beginBatch(viewProjection, false);
    vertices_.assign({a, b, c, a, c, d});
    drawBatch(Pass::Shadow);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void TireEffects::renderMarks(const glm::mat4& viewProjection, std::size_t fadeTail)
{
    if (marks_.empty()) {
        return;
    }
    beginBatch(viewProjection, false);
    glDepthFunc(GL_LEQUAL);
    vertices_.clear();
    const float fadeStep = fadeTail == 0 ? 0.0f : 1.0f / static_cast<float>(fadeTail);
    float fade = fadeTail == 0 ? 1.0f : 0.0f;
    for (const Mark& mark : marks_) {
        const float from = mark.startOpacity * fade;
        fade = std::min(1.0f, fade + fadeStep);
        const float to = mark.endOpacity * fade;
        const EffectVertex startLeft{mark.start - mark.startSide, {-1.0f, 0.0f}, from};
        const EffectVertex startRight{mark.start + mark.startSide, {1.0f, 0.0f}, from};
        const EffectVertex endLeft{mark.end - mark.endSide, {-1.0f, 0.0f}, to};
        const EffectVertex endRight{mark.end + mark.endSide, {1.0f, 0.0f}, to};
        vertices_.insert(vertices_.end(), {startLeft, startRight, endRight, startLeft, endRight, endLeft});
    }
    drawBatch(Pass::Marks);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void TireEffects::renderSmoke(const glm::mat4& viewProjection, const glm::mat4& view,
                              const glm::vec3& eye, bool night)
{
    if (smoke_.empty()) {
        return;
    }
    beginBatch(viewProjection, night);

    const glm::vec3 cameraSide{view[0][0], view[1][0], view[2][0]};
    const glm::vec3 cameraUp{view[0][1], view[1][1], view[2][1]};
    const glm::vec3 cameraBack{view[0][2], view[1][2], view[2][2]};
    sortedSmoke_.clear();
    for (const Smoke& puff : smoke_) {
        sortedSmoke_.push_back(&puff);
    }
    std::sort(sortedSmoke_.begin(), sortedSmoke_.end(), [&](const Smoke* a, const Smoke* b) {
        return glm::dot(a->position - eye, cameraBack) < glm::dot(b->position - eye, cameraBack);
    });

    vertices_.clear();
    for (const Smoke* puff : sortedSmoke_) {
        const float progress = puff->time / puff->lifetime;
        const bool flame = puff->kind == ParticleKind::Flame;
        const float growth = flame ? 0.09f : puff->kind == ParticleKind::JetVapor ? 0.63f : 1.15f;
        const float radius = puff->radius + growth * progress;
        const float fade = 1.0f - progress;
        const float opacity = puff->strength * fade * fade *
            (flame ? 1.0f : std::clamp(puff->time * 18.0f, 0.0f, 1.0f));
        const float angle = puff->angle + progress * 0.55f;
        const glm::vec3 x = (cameraSide * std::cos(angle) + cameraUp * std::sin(angle)) * radius;
        const glm::vec3 y = (cameraUp * std::cos(angle) - cameraSide * std::sin(angle)) * radius;
        const float kind = static_cast<float>(puff->kind);
        const EffectVertex bottomLeft{puff->position - x - y, {-1.0f, -1.0f}, opacity, kind};
        const EffectVertex bottomRight{puff->position + x - y, {1.0f, -1.0f}, opacity, kind};
        const EffectVertex topLeft{puff->position - x + y, {-1.0f, 1.0f}, opacity, kind};
        const EffectVertex topRight{puff->position + x + y, {1.0f, 1.0f}, opacity, kind};
        vertices_.insert(vertices_.end(), {bottomLeft, bottomRight, topRight, bottomLeft, topRight, topLeft});
    }
    drawBatch(Pass::Smoke);

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

glm::vec4 TireEffects::renderJet(const CarAsset& asset, const CarState& car, const glm::mat4& body,
                                const glm::mat4& viewProjection, const glm::vec3& eye, bool night)
{
    if (!isTurbine(asset.model, car.setup.engine) || electricOnly(asset.model, car) || asset.gasolineExhaust.empty()) {
        return glm::vec4(0.0f);
    }
    const float spool = car.turbineSpool;
    const float open = 1.0f - car.turbineCoupling;
    const float diamonds = open * glm::smoothstep(0.52f, 0.86f, spool);
    const float phase = car.turbinePulsePhase;
    const float flicker = 1.0f + 0.025f * std::sin(phase * 2.0f) + 0.02f * std::sin(phase * 3.0f);
    const float length = car.turbinePlumeLength() * flicker;
    const float width = 0.12f + 0.045f * spool + 0.095f * diamonds;
    const float flare = glm::smoothstep(0.56f, 0.96f, spool);
    const float brightness = glm::mix(1.0f, night ? 2.4f : 1.35f, flare);
    glm::vec4 flareSource(0.0f);

    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_FALSE);
    glUseProgram(jetProgram_);
    glUniform4f(jetState_, spool, diamonds, phase, brightness);
    glBindVertexArray(jetArray_);
    for (const auto& local : asset.gasolineExhaust) {
        const auto outlet = transformExhaust(local, body);
        const auto basis = std::abs(outlet.direction.y) < 0.9f ? up : glm::vec3(1, 0, 0);
        const auto side = glm::normalize(glm::cross(outlet.direction, basis));
        const auto vertical = glm::cross(outlet.direction, side);
        const glm::mat4 model{
            glm::vec4(outlet.direction * length, 0.0f), glm::vec4(side * width, 0.0f),
            glm::vec4(vertical * width, 0.0f), glm::vec4(outlet.position, 1.0f),
        };
        const auto toClip = viewProjection * model;
        const auto relativeEye = eye - outlet.position;
        glUniformMatrix4fv(jetToClip_, 1, GL_FALSE, glm::value_ptr(toClip));
        glUniform3f(jetEye_, glm::dot(relativeEye, outlet.direction) / length,
                    glm::dot(relativeEye, side) / width, glm::dot(relativeEye, vertical) / width);
        glDrawArrays(GL_TRIANGLES, 0, 36);
        const auto projected = toClip * glm::vec4(0.34f, 0.0f, 0.0f, 1.0f);
        const float facing = glm::smoothstep(-0.4f, 0.93f, glm::dot(glm::normalize(relativeEye), outlet.direction));
        const float intensity = (night ? 1.0f : 0.23f) * flare * glm::mix(0.5f, 1.0f, facing);
        if (projected.w > 0.0f && intensity > flareSource.w) {
            flareSource = glm::vec4(glm::vec3(projected) * (0.5f / projected.w) + 0.5f, intensity);
        }
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    return flareSource;
}
