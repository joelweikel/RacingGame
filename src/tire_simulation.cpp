#include "tire_simulation.hpp"
#include "camp.hpp"

#include <algorithm>
#include <cmath>

namespace {
constexpr glm::vec3 up{0.0f, 1.0f, 0.0f};
}

TireSimulation::TireSimulation(std::size_t markLimit, float smokeDensity)
    : markLimit_(std::max<std::size_t>(1, markLimit)), smokeDensity_(smokeDensity)
{
    smoke_.reserve(maxSmoke);
}

float TireSimulation::random()
{
    randomState_ = randomState_ * 1664525u + 1013904223u;
    return static_cast<float>(randomState_ >> 8) / 16777216.0f;
}

void TireSimulation::clear()
{
    emitters_ = {};
    marks_.clear();
    smoke_.clear();
    exhaustCredit_ = 0.0f;
}

void TireSimulation::shiftOrigin(const glm::vec3& shift)
{
    for (auto& emitter : emitters_) emitter.lastMark -= shift;
    for (auto& mark : marks_) {
        mark.start -= shift;
        mark.end -= shift;
    }
    for (auto& puff : smoke_) puff.position -= shift;
}

void TireSimulation::update(const CarAsset& asset, const CarState& car, float dt, const CampWorld* camp, Course course)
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
