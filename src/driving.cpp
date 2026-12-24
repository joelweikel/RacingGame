#include "driving.hpp"
#include "dustline.hpp"
#include "mmorp_zone.hpp"
#include "camp.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

namespace {

constexpr glm::vec3 up{0.0f, 1.0f, 0.0f};
constexpr float tau = 6.28318531f;
constexpr float gravity = 9.81f;
constexpr float wheelInertia = 1.45f;
constexpr float rpmPerRadian = 60.0f / tau;
constexpr float launchTurbineSpool = 0.68f;
constexpr std::array<float, highestGear> gearRatios{2.66f, 1.78f, 1.30f, 1.00f, 0.80f, 0.63f};
constexpr DriveMode slimModes[]{DriveMode::Street, DriveMode::Track, DriveMode::Derelict};
constexpr DriveMode galeModes[]{DriveMode::Comfort, DriveMode::Track, DriveMode::Off};
constexpr DriveMode maelstromModes[]{DriveMode::Street, DriveMode::TrackAggressive, DriveMode::Track,
                                    DriveMode::Off, DriveMode::EV};

std::pair<const DriveMode*, std::size_t> driveModes(CarModel model)
{
    if (model == CarModel::Maelstrom) return {maelstromModes, std::size(maelstromModes)};
    if (model == CarModel::Gale) return {galeModes, std::size(galeModes)};
    return {slimModes, std::size(slimModes)};
}

float approach(float current, float target, float change)
{
    return current + std::clamp(target - current, -change, change);
}

float ratioFor(int gear, float finalDrive)
{
    const float ratio = gear < 0 ? -2.90f : gearRatios[gear - 1];
    return ratio * finalDrive;
}

void selectGear(CarState& car, int gear)
{
    if (gear != car.gear) {
        car.shiftTime = gear < 0 || car.gear < 0 ? 0.0f : 0.18f;
        car.shiftFirePending = gear > 1 && car.rpm > 3300.0f;
        car.gear = gear;
    }
}

float launchRpm(CarModel model, const EngineSpec& engine, EngineChoice choice, float pedal)
{
    const float fraction = choice == EngineChoice::Joeltech ? 0.36f
                         : model == CarModel::Gale && choice == EngineChoice::Stock ? 0.43f : 0.52f;
    return idleRpm + pedal * (engine.torqueCurve.back().rpm - idleRpm) * fraction;
}

float updatePowertrain(CarState& car, const CarAsset& asset, const EngineSpec& engine,
                       float rearDriveFraction, float throttle, float pedal, float speed,
                       float intake, bool revving, bool handbrake, bool tractionControl, float dt)
{
    car.shiftTime = std::max(0.0f, car.shiftTime - dt);
    const float frontSpeed = (car.wheels[0].angularSpeed + car.wheels[1].angularSpeed) * 0.5f;
    const float rearSpeed = (car.wheels[2].angularSpeed + car.wheels[3].angularSpeed) * 0.5f;
    const float drivenSpeed = handbrake && rearDriveFraction < 1.0f
        ? frontSpeed : frontSpeed * (1.0f - rearDriveFraction) + rearSpeed * rearDriveFraction;
    const bool diesel = car.setup.isDiesel();
    const float ratio = ratioFor(car.gear, engine.finalDrive);
    const float drivenRpm = std::abs(drivenSpeed * ratio) * rpmPerRadian;
    const float roadRpm = std::abs(speed * ratio) * rpmPerRadian / asset.wheelRadius;
    const float redlineRpm = engine.torqueCurve.back().rpm;
    const float launchClutch = std::clamp(1.0f - std::abs(speed) / 7.0f, 0.0f, 1.0f);
    const float freeRpm = car.launchStaged ? launchRpm(asset.model, engine, car.setup.engine, pedal)
                                         : idleRpm + pedal * (redlineRpm - idleRpm) * 0.96f;
    const float minimumRpm = revving ? freeRpm : idleRpm + throttle * launchClutch * 1700.0f;
    const float coupledRpm = std::clamp(std::max(minimumRpm, drivenRpm), idleRpm, redlineRpm);
    const float clutchSlip = glm::smoothstep(0.0f, 0.90f, car.launchClutch);
    const float targetRpm = car.clutchDisengaged ? freeRpm : glm::mix(coupledRpm, car.launchReleaseRpm, clutchSlip);
    const float response = car.launchClutch > 0.0f ? 27.0f : 12.0f;
    car.rpm += (targetRpm - car.rpm) * (1.0f - std::exp(-response * dt));

    if (car.automatic && car.gear > 0 && car.shiftTime == 0.0f && !handbrake && !revving) {
        // Road speed keeps wheelspin and the pause between shifts out of the gear decision.
        const float shiftRpm = tractionControl ? car.rpm : roadRpm;
        const float upshiftRpm = engine.upshiftRpm * (tractionControl ? 1.0f : 0.94f);
        const bool canDownshift = car.gear > 1 && (tractionControl ||
            roadRpm * gearRatios[car.gear - 2] / gearRatios[car.gear - 1] < engine.upshiftRpm * 0.84f);
        if (shiftRpm >= upshiftRpm && speed > 10.0f && car.gear < highestGear) {
            selectGear(car, car.gear + 1);
        } else if (canDownshift && shiftRpm < engine.downshiftRpm) {
            selectGear(car, car.gear - 1);
        }
    }
    car.engineLoad = pedal;
    car.afterfire = std::max(0.0f, car.afterfire - dt);
    if (car.shiftFirePending) {
        if (!diesel && throttle > 0.48f) car.afterfire = 0.115f;
        car.shiftFirePending = false;
    }
    if (engine.boostBar > 0.0f) {
        // Turbine work follows exhaust flow. Bearing/compressor losses let it coast down.
        const float fuel = pedal * (car.shiftTime > 0.0f ? 0.08f : (revving && !car.launchStaged ? 0.61f : 1.0f));
        const float flow = std::clamp((car.rpm - idleRpm) / 1950.0f, 0.0f, 1.2f);
        const float stagingLoad = car.launchStaged && diesel ? 1.55f : 1.0f;
        const float turbineWork = fuel * (0.22f + 2.9f * flow) * stagingLoad;
        const float losses = car.turboSpeed * (0.62f + 1.95f * car.turboSpeed);
        car.turboSpeed = std::clamp(car.turboSpeed + (turbineWork - losses) * dt, 0.0f, 1.05f);
        const float compressorPressure = 2.1f * car.turboSpeed * car.turboSpeed;
        const float pressure = compressorPressure * (0.26f + 0.74f * fuel) * (engine.boostBar / 1.65f);
        car.boost += (pressure - car.boost) * (1.0f - std::exp(-8.0f * dt));
        const float excessFuel = std::max(0.0f, fuel - (0.40f + 0.29f * car.boost));
        car.soot = diesel ? glm::smoothstep(0.03f, 0.57f, excessFuel) * (0.68f + 0.32f * std::min(flow, 1.0f)) : 0.0f;
    }
    if (car.shiftTime > 0.0f || handbrake || car.clutchDisengaged) {
        return 0.0f;
    }

    const float limiter = std::clamp((redlineRpm + 120.0f - drivenRpm) / 420.0f, 0.0f, 1.0f);
    const float engineBraking = std::clamp((drivenRpm - 1300.0f) * 0.017f, 0.0f, 80.0f);
    const float offBoost = diesel ? 0.48f : 0.66f;
    const float charge = engine.boostBar > 0.0f
        ? glm::mix(offBoost, 1.0f, std::clamp(car.boost / engine.boostBar, 0.0f, 1.0f)) : 1.0f;
    const float thrust = throttle * engineTorque(engine, car.rpm) * limiter * ratio * charge * intake *
                         (1.0f + 0.92f * car.launchBoost);
    const float drag = (1.0f - throttle) * std::copysign(engineBraking * std::abs(ratio), drivenSpeed);
    return (thrust - drag) * 0.90f;
}

// Torque caps model motor current and free-turbine stall torque. At speed, power limits both.
glm::vec2 updateHybrid(CarState& car, const EngineSpec& engine, bool turbine, float throttle, float pedal,
                       bool handbrake, bool aeroBraking, float dt)
{
    const bool reverse = car.gear < 0;
    const float coupling = turbine && !reverse && !car.clutchDisengaged && !handbrake && !aeroBraking ? 1.0f : 0.0f;
    car.turbineCoupling += (coupling - car.turbineCoupling) * (1.0f - std::exp(-9.0f * dt));
    const float stagedSpool = pedal * launchTurbineSpool;
    const float launchSpool = glm::mix(pedal, stagedSpool, glm::smoothstep(0.0f, 0.72f, car.launchBoost));
    const float target = aeroBraking ? 1.0f : reverse && !car.clutchDisengaged ? 0.0f
                                          : car.launchStaged ? stagedSpool : launchSpool;
    if (target > car.turbineSpool) {
        // Staging can cap the spool, but no mode can build RPM faster than full throttle.
        const float spoolDemand = car.launchStaged ? pedal : target;
        const float increase = (spoolDemand - car.turbineSpool) * (1.0f - std::exp(-0.62f * dt));
        car.turbineSpool = std::min(target, car.turbineSpool + increase);
    } else {
        car.turbineSpool += (target - car.turbineSpool) * (1.0f - std::exp(-0.29f * dt));
    }
    if (!turbine) car.turbineSpool = 0.0f;
    car.rpm = turbine ? glm::mix(maelstromIdleRpm, maelstromMaxRpm, car.turbineSpool) : 0.0f;
    const float pulseRate = glm::mix(2.4f, 36.0f, car.turbineSpool * car.turbineSpool);
    car.turbinePulsePhase = std::remainder(car.turbinePulsePhase + pulseRate * dt, tau);
    car.engineLoad = aeroBraking ? 1.0f : pedal;
    car.shiftTime = 0.0f;
    car.afterfire = 0.0f;
    car.shiftFirePending = false;
    if (car.clutchDisengaged || handbrake) return glm::vec2(0.0f);

    const float frontSpeed = std::abs((car.wheels[0].angularSpeed + car.wheels[1].angularSpeed) * 0.5f);
    const float rearSpeed = std::abs((car.wheels[2].angularSpeed + car.wheels[3].angularSpeed) * 0.5f);
    const float motorPower = maelstromMotorHp * wattsPerHorsepower;
    const float motorStallTorque = glm::mix(1700.0f, 4300.0f, car.launchBoost);
    glm::vec2 torque = glm::min(glm::vec2(motorStallTorque),
                               motorPower / glm::max(glm::vec2(frontSpeed, rearSpeed), glm::vec2(1.0f)));
    const float reverseLimit = reverse ? 1.0f - glm::smoothstep(24.0f, 38.0f, std::max(frontSpeed, rearSpeed)) : 1.0f;
    torque *= throttle * reverseLimit;
    car.electricHorsepower = glm::dot(torque, glm::vec2(frontSpeed, rearSpeed)) / wattsPerHorsepower;
    if (reverse) return -torque;
    if (!turbine) return torque;
    const float shaftPower = engineHorsepower(car.rpm, engineTorque(engine, car.rpm)) * wattsPerHorsepower;
    const float turbineTorque = std::min(7400.0f * car.turbineSpool, shaftPower * 0.90f / std::max(1.0f, rearSpeed));
    torque.y += turbineTorque * throttle * car.turbineCoupling;
    return torque;
}

float suspensionCompression(const SuspensionState& body, const glm::vec3& hub, const WheelState& wheel)
{
    return wheel.groundTravel - body.heave - body.pitch * hub.x + body.roll * hub.z;
}

float springLoad(const SuspensionState& body, const glm::vec3& hub, const WheelState& wheel,
                 float staticLoad, bool rear, float springScale, float bumpStart)
{
    const float compression = suspensionCompression(body, hub, wheel);
    const float compressionRate = -body.heaveRate - body.pitchRate * hub.x + body.rollRate * hub.z;
    const float springRate = (rear ? 37500.0f : 41500.0f) * springScale;
    const float damper = (rear ? 3150.0f : 3450.0f) * std::sqrt(springScale);
    const float bumpStop = std::max(0.0f, compression - bumpStart) * 125000.0f;
    return std::max(0.0f, staticLoad + springRate * compression + damper * compressionRate + bumpStop);
}

void limitSuspensionTravel(CarState& car, const CarAsset& asset, const CarSpec& spec, float dt)
{
    constexpr float bumpTravel = 0.045f;
    auto& body = car.suspension;
    const glm::vec3 inverseInertia{1.0f / spec.mass, 1.0f / spec.inertia.y, 1.0f / spec.inertia.z};
    for (auto& wheel : car.wheels) wheel.bumpLoad = 0.0f;

    // A fully compressed corner transfers the remaining load directly to the tire.
    for (int iteration = 0; iteration < 6; ++iteration) {
        for (std::size_t i = 0; i < car.wheels.size(); ++i) {
            const auto& hub = asset.hubs[i];
            auto& wheel = car.wheels[i];
            const float compression = suspensionCompression(body, hub, wheel);
            if (compression < bumpTravel - 0.001f) continue;
            const glm::vec3 axis{1.0f, hub.x, -hub.z};
            const glm::vec3 response = inverseInertia * axis / glm::dot(axis, inverseInertia * axis);
            const glm::vec3 correction = response * std::max(0.0f, compression - bumpTravel);
            body.heave += correction.x;
            body.pitch += correction.y;
            body.roll += correction.z;
            const float closingSpeed = -glm::dot(axis, glm::vec3(body.heaveRate, body.pitchRate, body.rollRate));
            const float impulseSpeed = std::max(0.0f, closingSpeed);
            body.heaveRate += response.x * impulseSpeed;
            body.pitchRate += response.y * impulseSpeed;
            body.rollRate += response.z * impulseSpeed;
            wheel.bumpLoad += response.x * impulseSpeed * spec.mass / dt;
        }
    }
    for (std::size_t i = 0; i < car.wheels.size(); ++i) {
        auto& wheel = car.wheels[i];
        body.heave += std::max(0.0f, suspensionCompression(body, asset.hubs[i], wheel) - bumpTravel);
        wheel.load += wheel.bumpLoad;
    }
}

glm::vec2 limitTireForce(glm::vec2 force, float magnitude, float grip, bool locked, float donut)
{
    if (magnitude > grip) {
        const float gripFraction = grip / magnitude;
        const float longitudinalShare = force.x * force.x / (magnitude * magnitude);
        const float slidingGrip = locked ? 1.0f
            : 1.0f - glm::mix(0.12f, 0.48f, donut) * (1.0f - gripFraction) * glm::mix(longitudinalShare, 1.0f, donut);
        force *= gripFraction * slidingGrip;
    }
    return force;
}

glm::vec3 tireForce(WheelState& wheel, const glm::vec3& direction, const glm::vec3& contactVelocity,
                   float radius, float load, float nominalLoad, float surfaceGrip, float lateralGrip,
                   float lateralStiffness, float driveTorque,
                   float tractionSlip, float brakeTorque, bool absEnabled, bool locked, float donut, float dt)
{
    const glm::vec3 side = glm::cross(direction, up);
    const float forwardSpeed = glm::dot(contactVelocity, direction);
    const float sideSpeed = glm::dot(contactVelocity, side);
    const float slipReference = std::max(2.5f, std::abs(forwardSpeed));
    const float loadRatio = load / nominalLoad;
    const float stiffnessScale = std::sqrt(loadRatio);
    const float longStiffness = 40000.0f * stiffnessScale / slipReference;
    // Extra load adds grip, with diminishing returns as weight shifts to the outside tires.
    const float loadSensitivity = 0.13f * (std::min(loadRatio, 2.5f) - 1.0f);
    const float longitudinalGrip = 1.34f - loadSensitivity;
    const float grip = surfaceGrip * load * (locked ? 0.78f : longitudinalGrip);
    // Scale lateral demand into the longitudinal force units used by the combined-slip limit.
    const float lateralScale = locked ? 1.0f : glm::mix((lateralGrip - loadSensitivity) / longitudinalGrip, 1.0f, donut);
    const float corneringStiffness = glm::mix(lateralStiffness * load, 7000.0f * stiffnessScale, donut);
    const float lateralForce = -corneringStiffness * std::atan2(sideSpeed, slipReference) / lateralScale;
    if (tractionSlip > 0.0f && driveTorque != 0.0f) {
        const float driveSign = std::copysign(1.0f, driveTorque);
        const float corneringForce = std::min(std::abs(lateralForce), grip) * 0.92f;
        const float forwardGrip = std::sqrt(std::max(0.0f, grip * grip - corneringForce * corneringForce));
        const float targetSlipSpeed = driveSign * std::min(tractionSlip * slipReference,
                                                            forwardGrip / std::max(1.0f, longStiffness));
        const float targetSpin = (forwardSpeed + targetSlipSpeed) / radius;
        const glm::vec2 targetDemand{longStiffness * targetSlipSpeed, lateralForce};
        const float targetForce = limitTireForce(targetDemand, glm::length(targetDemand), grip, false, donut).x;
        // Add only enough torque to reach the target slip, accounting for cornering and wheel inertia.
        const float torqueLimit = targetForce * radius + (targetSpin - wheel.angularSpeed) * wheelInertia / dt;
        driveTorque = driveSign * std::clamp(torqueLimit * driveSign, 0.0f, std::abs(driveTorque));
    }

    float freeSpin = wheel.angularSpeed + driveTorque * dt / wheelInertia;
    if (absEnabled && !locked && brakeTorque > 0.0f && std::abs(forwardSpeed) > 1.8f) {
        const float travelSign = std::copysign(1.0f, forwardSpeed);
        const float slipSpeed = -travelSign * std::min(0.16f * slipReference, grip / std::max(1.0f, longStiffness));
        const float targetSpin = (forwardSpeed + slipSpeed) / radius;
        const glm::vec2 targetDemand{longStiffness * slipSpeed, lateralForce};
        const float targetForce = limitTireForce(targetDemand, glm::length(targetDemand), grip, false, donut).x;
        const float brakeLimit = travelSign * ((freeSpin - targetSpin) * wheelInertia / dt - targetForce * radius);
        brakeTorque = std::min(brakeTorque, std::max(0.0f, brakeLimit));
    }
    freeSpin = approach(freeSpin, 0.0f, brakeTorque * dt / wheelInertia);

    // Solve longitudinal tire and wheel inertia coupling implicitly to stay stable near zero speed.
    const float coupling = 1.0f + longStiffness * radius * radius * dt / wheelInertia;
    const glm::vec2 demand = locked ? -glm::vec2(forwardSpeed, sideSpeed) * longStiffness
        : glm::vec2(longStiffness * (radius * freeSpin - forwardSpeed) / coupling, lateralForce);
    const float magnitude = glm::length(demand);
    const glm::vec2 force = limitTireForce(demand, magnitude, grip, locked, donut);

    wheel.angularSpeed = locked ? 0.0f : freeSpin - force.x * radius * dt / wheelInertia;
    wheel.angle = std::remainder(wheel.angle - wheel.angularSpeed * dt, tau);
    const float slipSpeed = glm::length(glm::vec2(radius * wheel.angularSpeed - forwardSpeed, sideSpeed));
    const float sliding = std::clamp((slipSpeed - 0.65f) / 4.0f, 0.0f, 1.0f);
    const float gripUse = magnitude / std::max(1.0f, grip);
    const float loaded = std::clamp((gripUse - 0.85f) * 3.6f, 0.0f, 1.0f) *
                         std::clamp(load / 900.0f, 0.0f, 1.0f);
    wheel.slip = sliding * loaded;
    return direction * force.x + side * (force.y * lateralScale);
}

} // namespace

DriveMode driveMode(CarModel model, const CarState& car)
{
    const auto [modes, count] = driveModes(model);
    return modes[car.driveModeIndex < count ? car.driveModeIndex : 0];
}

std::string_view driveModeName(DriveMode mode)
{
    switch (mode) {
    case DriveMode::Street: return "Street";
    case DriveMode::Comfort: return "Comfort";
    case DriveMode::Track: return "Track";
    case DriveMode::Derelict: return u8"derel\u00edct";
    case DriveMode::Off: return "Off";
    case DriveMode::EV: return "EV";
    case DriveMode::TrackAggressive: return "Track (Aggressive)";
    }
    return {};
}

void cycleDriveMode(CarModel model, CarState& car)
{
    car.driveModeIndex = (car.driveModeIndex + 1) % driveModes(model).second;
}

bool electricOnly(CarModel model, const CarState& car)
{
    return model == CarModel::Maelstrom && driveMode(model, car) == DriveMode::EV;
}

glm::vec3 forward(float heading)
{
    return {std::cos(heading), 0.0f, -std::sin(heading)};
}

float frontWheelSteering(const CarAsset& asset, std::size_t wheel, float steering)
{
    // The inside front wheel follows a tighter arc than the outside wheel.
    const float wheelbase = asset.hubs[0].x - asset.hubs[2].x;
    const float steerSin = std::sin(steering);
    return std::atan2(wheelbase * steerSin,
                      wheelbase * std::cos(steering) + asset.hubs[wheel].z * steerSin);
}

void shiftGear(CarState& car, int direction)
{
    car.automatic = false;
    if (car.gear > 0) {
        selectGear(car, std::clamp(car.gear + direction, 1, highestGear));
    }
}

glm::mat3 campGroundFrame(const CarState& car)
{
    const glm::vec3 direction = forward(car.heading);
    const glm::vec3 side = glm::cross(direction, up);
    const glm::vec3 groundUp = glm::normalize(up - direction * car.groundSlope.x - side * car.groundSlope.y);
    const glm::vec3 groundForward = glm::normalize(direction + up * car.groundSlope.x);
    return {groundForward, groundUp, glm::cross(groundForward, groundUp)};
}

void placeOnCampSurface(CarState& car, const CarAsset& asset, const CampWorld& camp)
{
    const auto direction = forward(car.heading);
    const auto side = glm::cross(direction, up);
    std::array<float, 4> heights{};
    for (std::size_t i = 0; i < heights.size(); ++i) {
        const auto& hub = asset.hubs[i];
        heights[i] = camp.surface(car.position + direction * hub.x + side * hub.z).height;
    }
    const float front = (heights[0] + heights[1]) * 0.5f;
    const float rear = (heights[2] + heights[3]) * 0.5f;
    const float wheelbase = asset.hubs[0].x - asset.hubs[2].x;
    const float track = std::abs(asset.hubs[0].z) + std::abs(asset.hubs[2].z);
    car.position.y = glm::mix(rear, front, -asset.hubs[2].x / wheelbase);
    car.groundSlope = {(front - rear) / wheelbase,
                       (heights[0] + heights[2] - heights[1] - heights[3]) * 0.5f / track};

    const glm::mat3 frame = campGroundFrame(car);
    const glm::vec3 groundUp = frame[1];
    for (std::size_t i = 0; i < car.wheels.size(); ++i) {
        const auto& hub = asset.hubs[i];
        const glm::vec3 rest = car.position + frame[0] * hub.x + frame[2] * hub.z;
        float travel = 0.0f;
        // Each wheel travels along the same axis as its suspension on uneven terrain.
        for (int iteration = 0; iteration < 6; ++iteration) {
            const glm::vec3 contact = rest + groundUp * travel;
            const float correction = (camp.surface(contact).height - contact.y) * groundUp.y;
            const float next = std::clamp(travel + correction, -asset.wheelRadius, asset.wheelRadius);
            if (std::abs(next - travel) < 0.001f) break;
            travel = next;
        }
        car.wheels[i].groundTravel = travel;
    }
}

namespace {

void alignToZoneSurface(CarState& car, const CarAsset& asset, float height, const glm::vec3& normal)
{
    const auto direction = forward(car.heading);
    const auto side = glm::cross(direction, up);
    car.position.y = height;
    car.groundSlope = -glm::vec2(glm::dot(normal, direction), glm::dot(normal, side)) / normal.y;
    car.velocity.y = car.groundSlope.x * glm::dot(car.velocity, direction) +
                     car.groundSlope.y * glm::dot(car.velocity, side);
    const auto frame = campGroundFrame(car);
    for (std::size_t i = 0; i < car.wheels.size(); ++i) {
        const auto& hub = asset.hubs[i];
        const auto rest = car.position + frame[0] * hub.x + frame[2] * hub.z;
        const auto contact = zoneSurface(rest);
        car.wheels[i].groundTravel = contact.supported
            ? std::clamp((contact.height - rest.y) * frame[1].y, -0.15f, 0.15f) : -0.15f;
    }
}

} // namespace

void placeOnZoneRoad(CarState& car, const CarAsset& asset, float distance)
{
    const auto point = zoneRoadAt(distance);
    car.position = point.center;
    car.heading = std::atan2(point.side.x, point.side.z);
    car.grounded = true;
    glm::vec3 normal;
    const auto contact = zoneSurface(car.position, &normal);
    alignToZoneSurface(car, asset, contact.height, normal);
}

glm::mat4 vehicleTransform(const CarAsset& asset, const CarState& car, bool camp)
{
    const auto base = glm::translate(glm::mat4(1.0f), car.position);
    if (camp) return glm::translate(base * glm::mat4(campGroundFrame(car)), -up * asset.groundHeight);
    return glm::rotate(base, car.heading, up);
}

glm::mat4 bodyTransform(const CarAsset& asset, const CarState& car, const glm::mat4& base)
{
    const float pivot = asset.groundHeight + carSpec(asset.model).centerOfGravityHeight;
    auto model = glm::translate(base, up * (pivot + car.suspension.heave));
    model = glm::rotate(model, car.suspension.pitch, glm::vec3(0, 0, 1));
    model = glm::rotate(model, car.suspension.roll, glm::vec3(1, 0, 0));
    return glm::translate(model, -up * pivot);
}

CarAsset::Exhaust transformExhaust(const CarAsset::Exhaust& outlet, const glm::mat4& body)
{
    return {glm::vec3(body * glm::vec4(outlet.position, 1.0f)),
            glm::normalize(glm::mat3(body) * outlet.direction)};
}

namespace {
// Use the exact rendered segments, including the exposed ends at sand exits.
void collideOval(CarState& car, const CarAsset& asset, glm::vec3 from)
{
    using namespace dustline;
    struct Rail { glm::vec3 a, delta; float inverseLengthSquared, radius; };
    static const auto rails = [] {
        std::vector<Rail> list;
        const auto append = [&](glm::vec3 a, glm::vec3 b, float radius) {
            const auto d = b-a;
            list.push_back({a,d,1.f/glm::dot(d,d),radius});
        };
        for (float edge : {outer,inner}) {
            for (int i=0; i<count; ++i) {
                if (!opening(i,edge))
                    append(road(i*step,edge,0),road((i+1)*step,edge,0),.12f);
            }
        }
        for (float z : {-7.f,7.f}) append({start,0,z},{start+.65f,0,z},.36f);
        return list;
    }();
    const float radius = glm::clamp(std::abs(asset.hubs[0].z)+.18f,.86f,1.12f);
    const auto axis = forward(car.heading);
    // Advance by less than one contact radius, even at turbine speeds.
    const int steps = std::max(1,int(std::ceil(glm::distance(from,car.position)/.65f)));
    const auto travel = (car.position-from)/float(steps);
    car.position = from;
    for (int n=0;n<steps;++n) {
        car.position += travel;
        for (const auto& rail : rails) {
            if (std::abs(car.position.x-rail.a.x)>6.f || std::abs(car.position.z-rail.a.z)>6.f) continue;
            for (float offset : {asset.hubs[0].x,0.f,asset.hubs[2].x}) {
                const auto relative = car.position+axis*offset-rail.a;
                const float t = glm::clamp(glm::dot(relative,rail.delta)*rail.inverseLengthSquared,0.f,1.f);
                const auto delta = relative-rail.delta*t;
                const float d2 = glm::dot(delta,delta);
                const float limit = radius+rail.radius;
                if (d2>=limit*limit || d2<1.e-10f) continue;
                const float d = std::sqrt(d2);
                const auto normal = delta/d;
                car.position += normal*(limit-d);
                const float approach = glm::dot(car.velocity,normal);
                if (approach<0) {
                    car.velocity -= 1.12f*approach*normal;
                    car.yawRate *= .85f;
                }
            }
        }
    }
}
} // namespace

void drive(CarState& car, const CarAsset& asset, const DriveInput& input, float dt, const CampWorld* camp, Course course)
{
    const bool zone = course == Course::MmorpZone;
    const bool onGround = !zone || car.grounded;
    const CarSpec& spec = carSpec(asset.model);
    const EngineSpec& engine = engineSpec(asset.model, car.setup.engine);
    const bool maelstrom = asset.model == CarModel::Maelstrom;
    const DriveMode mode = driveMode(asset.model, car);
    const bool assists = tractionControlEnabled(mode);
    const bool absEnabled = assists || mode == DriveMode::Track || mode == DriveMode::TrackAggressive;
    const bool ev = mode == DriveMode::EV;
    const bool turbine = isTurbine(asset.model, car.setup.engine) && !ev;
    const bool hybridDrive = turbine || ev;
    const glm::vec3 direction = forward(car.heading);
    const glm::vec3 side = glm::cross(direction, up);
    const float forwardSpeed = glm::dot(car.velocity, direction);
    const float speed = glm::length(car.velocity);
    const float wheelbase = asset.hubs[0].x - asset.hubs[2].x;

    constexpr float reverseThreshold = 0.6f;
    const bool clutchWasOpen = car.clutchDisengaged;
    const bool wasLaunchStaged = car.launchStaged;
    car.launchStaged = input.launch && speed < 1.5f;
    car.clutchDisengaged = input.clutch || car.launchStaged;
    const float requestedThrottle = input.launch && !car.launchStaged ? 0.0f : input.throttle;
    if (car.launchStaged && speed < reverseThreshold) selectGear(car, 1);
    const bool oppositeGear = !car.clutchDisengaged && requestedThrottle * static_cast<float>(car.gear) < 0.0f;
    const bool directionBrake = oppositeGear && std::abs(forwardSpeed) >= reverseThreshold &&
                                requestedThrottle * forwardSpeed < 0.0f;
    const bool serviceBrake = input.serviceBrake || directionBrake || car.launchStaged;
    car.brakeLights = serviceBrake || input.handbrake;
    if (oppositeGear && !serviceBrake) {
        selectGear(car, requestedThrottle < 0.0f ? -1 : 1);
    }
    const bool gearMatches = requestedThrottle * static_cast<float>(car.gear) > 0.0f;
    const float throttle = !car.clutchDisengaged && !serviceBrake && gearMatches ? std::abs(requestedThrottle) : 0.0f;
    const bool revving = car.clutchDisengaged || (speed < 2.0f && (input.serviceBrake || input.handbrake));
    const float pedal = revving ? std::max(0.0f, requestedThrottle) : throttle;
    if (throttle == 0.0f || input.handbrake || car.gear < 0) {
        car.launchBoost = 0.0f;
        car.launchClutch = 0.0f;
    } else if (clutchWasOpen && (wasLaunchStaged || (turbine && speed < 4.0f && car.turbineSpool > 0.68f))) {
        const float readiness = turbine ? glm::smoothstep(0.10f, launchTurbineSpool * 0.95f, car.turbineSpool)
            : ev ? 1.0f : glm::smoothstep(idleRpm,
                launchRpm(asset.model, engine, car.setup.engine, throttle) * 0.95f, car.rpm);
        car.launchBoost = throttle * readiness;
        if (!hybridDrive) {
            car.launchReleaseRpm = car.rpm;
            car.launchClutch = readiness;
        }
        car.shiftTime = 0.0f;
    } else {
        car.launchBoost *= std::exp((hybridDrive ? -3.4f : -1.8f) * dt);
        const float engagementTime = asset.model == CarModel::Gale && car.setup.engine == EngineChoice::Stock ? 0.18f : 0.32f;
        car.launchClutch = std::max(0.0f, car.launchClutch - dt / engagementTime);
    }
    glm::vec3 jetForce(0.0f);
    float jetPitch = 0.0f;
    float jetRoll = 0.0f;
    float jetYaw = 0.0f;
    glm::vec2 hybridTorque(0.0f);
    car.electricHorsepower = 0.0f;
    if (hybridDrive) {
        if (turbine && clutchWasOpen && !car.clutchDisengaged && !input.handbrake && car.gear > 0 &&
            car.turbineCoupling < 0.75f && (wasLaunchStaged || car.turbineSpool > 0.68f)) {
            ++car.turbineEngagements;
        }
        const bool aeroBraking = turbine && mode == DriveMode::TrackAggressive && serviceBrake && forwardSpeed > 2.0f;
        hybridTorque = updateHybrid(car, engine, turbine, throttle, pedal, input.handbrake, aeroBraking, dt);
        if (turbine && !asset.gasolineExhaust.empty()) {
            const glm::vec3 thrustScale = glm::vec3(1900.0f, 22000.0f, 1900.0f) *
                                         (car.turbineExhaustFlow() / static_cast<float>(asset.gasolineExhaust.size()));
            for (const auto& outlet : asset.gasolineExhaust) {
                const glm::vec3 force = -outlet.direction * thrustScale;
                const glm::vec3 pivot{0.0f, asset.groundHeight + spec.centerOfGravityHeight, 0.0f};
                const glm::vec3 moment = glm::cross(outlet.position - pivot, force);
                jetForce += force;
                jetPitch += moment.z;
                jetRoll += moment.x;
                jetYaw += moment.y;
            }
        }
    }

    // Near-full throttle and steering in first gear request a low-speed donut.
    const float donut = !assists && !maelstrom && spec.rearDriveFraction == 1.0f && car.gear == 1 &&
                        input.steering * car.yawRate >= 0.0f
        ? std::clamp((throttle - 0.82f) / 0.18f, 0.0f, 1.0f) *
          std::clamp((std::abs(input.steering) - 0.82f) / 0.18f, 0.0f, 1.0f) *
          std::clamp((10.0f - speed) / 4.0f, 0.0f, 1.0f)
        : 0.0f;
    const float donutHandling = std::min(1.0f, 2.0f * donut);
    const float speedMph = speed * metersPerSecondToMph;
    // Add steering lock and cornering grip for tight turns, fading the gain during deliberate slides.
    const float lowSpeedSteering = input.handbrake ? 0.0f
        : (1.0f - glm::smoothstep(28.0f, 45.0f, speedMph)) * (1.0f - donutHandling);
    const float lateralGripScale = 1.0f + 0.22f * lowSpeedSteering;
    // Bound cornering demand at speed and give the driver more steering toward the travel direction.
    const float airflowSquared = forwardSpeed * forwardSpeed;
    const float frontDownforce = ((maelstrom ? 2.6f : 0.0f) + (car.setup.splitter ? 0.42f : 0.0f)) * airflowSquared;
    const float rearDownforce = ((maelstrom ? 3.3f : 0.0f) + (car.setup.wing ? 0.69f : 0.0f)) * airflowSquared;
    const float frontJetLoad = (asset.hubs[2].x * jetForce.y - jetPitch) / wheelbase;
    const float aeroGrip = (frontDownforce + rearDownforce + 2.0f * frontJetLoad) / spec.mass;
    const float corneringAcceleration = spec.frontLateralGrip * lateralGripScale * gravity + aeroGrip;
    const float turnLimit = std::atan2(wheelbase * corneringAcceleration, speed * speed);
    const float rearSideSpeed = glm::dot(car.velocity, side) - car.yawRate * asset.hubs[2].x;
    const float rearTravelAngle = std::atan2(-rearSideSpeed * std::copysign(1.0f, forwardSpeed),
                                            std::abs(forwardSpeed));
    const float countersteer = std::max(0.0f, rearTravelAngle * std::copysign(1.0f, input.steering) - 0.06f);
    // The front tires need extra steer angle to build force through tire slip.
    const float slipAllowance = 0.008f * airflowSquared / (airflowSquared + 25.0f);
    const float normalLimit = std::min(0.54f + 0.12f * lowSpeedSteering, turnLimit + slipAllowance + countersteer);
    float steeringTarget = input.steering * normalLimit;
    if (donut > 0.0f) {
        // Ease off the front lock as the rear swings out to keep the circle steady.
        const float outwardSpeed = glm::dot(car.velocity, side) * std::copysign(1.0f, input.steering);
        const float slideAngle = std::atan2(outwardSpeed, std::max(0.5f, forwardSpeed));
        const float donutLock = std::max(-0.35f, 0.54f - 2.18f * std::max(0.0f, slideAngle - 0.15f));
        steeringTarget += (input.steering * donutLock - steeringTarget) * donut;
    }
    car.steering = approach(car.steering, steeringTarget, (2.5f + 0.9f * lowSpeedSteering) * dt);

    const float launchSlip = hybridDrive ? 0.085f : 0.14f;
    const float tractionSlip = throttle > 0.0f && (assists || car.launchClutch > 0.0f)
        ? 0.085f + launchSlip * car.launchBoost : 0.0f;
    // Correct yaw with an outside front brake during oversteer or an inside rear brake during understeer.
    float stabilityBrake = 0.0f;
    bool stabilizeRear = false;
    if (assists && !input.handbrake && std::abs(forwardSpeed) > 3.0f) {
        const float expectedYaw = forwardSpeed * std::tan(steeringTarget) / wheelbase;
        const float yawError = car.yawRate - expectedYaw;
        const float slideError = approach(rearTravelAngle, 0.0f, 0.055f);
        const float yawCorrection = 2.7f * slideError - 1.6f * approach(yawError, 0.0f, 0.20f);
        stabilityBrake = std::clamp(yawCorrection, -1.0f, 1.0f) * glm::smoothstep(3.0f, 8.0f, std::abs(forwardSpeed));
        stabilizeRear = yawError * expectedYaw < 0.0f && std::abs(rearTravelAngle) < 0.12f;
    }
    float rearDriveFraction = spec.rearDriveFraction;
    if (spec.onDemandAwd) {
        const float frontSpeed = (car.wheels[0].angularSpeed + car.wheels[1].angularSpeed) * 0.5f;
        const float rearSpeed = (car.wheels[2].angularSpeed + car.wheels[3].angularSpeed) * 0.5f;
        const float frontOverspeed = (frontSpeed - rearSpeed) * asset.wheelRadius *
                                     std::copysign(1.0f, input.throttle);
        const float demand = glm::smoothstep(0.45f, 1.0f, car.launchStaged ? pedal : throttle);
        const float slip = glm::smoothstep(0.15f, 1.4f, frontOverspeed) * glm::smoothstep(0.0f, 0.4f, throttle);
        const float target = std::max(demand, slip) * spec.rearDriveFraction;
        car.rearDriveFraction = approach(car.rearDriveFraction, target, dt * 3.5f);
        rearDriveFraction = car.rearDriveFraction;
    }
    const float driveTorque = hybridDrive ? 0.0f :
        updatePowertrain(car, asset, engine, rearDriveFraction, throttle, pedal, forwardSpeed,
                         intakeMultiplier(asset.model, car.setup), revving, input.handbrake, assists, dt);

    const float weight = spec.mass * gravity;
    const float frontStaticLoad = -asset.hubs[2].x / wheelbase * weight;
    const float nominalLoad = weight * 0.25f;

    glm::vec3 tireForces(0.0f);
    const glm::mat3 ground = camp || zone ? campGroundFrame(car) : glm::mat3(direction, up, side);
    float verticalForce = -weight - frontDownforce - rearDownforce + jetForce.y;
    float pitchTorque = -asset.hubs[0].x * frontDownforce - asset.hubs[2].x * rearDownforce + jetPitch;
    float rollTorque = jetRoll;
    float yawTorque = jetYaw - car.yawRate * 70.0f;
    for (std::size_t i = 0; i < car.wheels.size(); ++i) {
        const bool rear = i >= 2;
        const glm::vec3& hub = asset.hubs[i];
        const glm::vec3 offset = direction * hub.x + side * hub.z;
        const glm::vec3 contactVelocity = car.velocity + glm::cross(up * car.yawRate, offset);
        const auto patch = ground * glm::vec3(hub.x, car.wheels[i].groundTravel, hub.z);
        const auto contact = groundContact(course, camp, car.position + patch, asset.groundHeight);
        const glm::vec3 wheelDirection = rear ? direction : forward(car.heading + frontWheelSteering(asset, i, car.steering));
        const float staticLoad = (rear ? weight - frontStaticLoad : frontStaticLoad) * 0.5f;
        auto& wheel = car.wheels[i];
        const bool supported = onGround && contact.supported;
        const float springForce = supported ? springLoad(car.suspension, hub, wheel, staticLoad, rear, spec.springScale,
                                                          maelstrom ? 0.030f : 0.065f) : 0.0f;
        if (!supported) wheel.bumpLoad = 0.0f;
        float brakeTorque = serviceBrake ? (rear ? 880.0f : 1560.0f) * (maelstrom ? 1.65f : 1.0f) : 0.0f;
        if (rear == stabilizeRear && stabilityBrake != 0.0f) {
            const float correction = std::abs(stabilityBrake);
            if (hub.z * stabilityBrake * forwardSpeed < 0.0f) {
                brakeTorque = std::max(brakeTorque, correction * 850.0f);
            } else {
                brakeTorque *= 1.0f - 0.70f * correction;
            }
        }
        const float axleDriveFraction = rear ? rearDriveFraction : 1.0f - rearDriveFraction;
        const float axleTorque = hybridDrive ? hybridTorque[static_cast<int>(rear)] : driveTorque * axleDriveFraction;
        // Give the rear tires reserve so the front starts to push before the rear steps out.
        const float lateralGrip = (spec.frontLateralGrip + (rear ? 0.17f : 0.0f)) * lateralGripScale;
        const float wheelTorque = axleTorque * 0.5f * (1.0f - 0.50f * std::abs(stabilityBrake));
        const glm::vec3 force = tireForce(wheel, wheelDirection, contactVelocity, asset.wheelRadius,
                                        springForce + wheel.bumpLoad, nominalLoad, groundGrip(contact.surface), lateralGrip,
                                        rear ? 21.0f : 18.0f, wheelTorque, supported ? tractionSlip : 0.0f,
                                        brakeTorque, supported && absEnabled,
                                        rear && input.handbrake, rear ? donutHandling : 0.0f, dt);
        wheel.load = springForce;
        tireForces += force;
        yawTorque += glm::cross(offset, force).y;
        verticalForce += springForce;
        pitchTorque += hub.x * springForce;
        rollTorque -= hub.z * springForce;
    }

    // Forces at the contact patches also pitch and roll the sprung body about its center of gravity.
    pitchTorque += spec.centerOfGravityHeight * glm::dot(tireForces, direction);
    rollTorque -= spec.centerOfGravityHeight * glm::dot(tireForces, side);
    SuspensionState& body = car.suspension;
    if (onGround) {
        body.heaveRate += verticalForce / spec.mass * dt;
        body.pitchRate += pitchTorque / spec.inertia.y * dt;
        body.rollRate += rollTorque / spec.inertia.z * dt;
    } else {
        const float blend = std::min(1.0f, 7.0f * dt);
        body.heaveRate = glm::mix(body.heaveRate, (-0.06f - body.heave) * 6.0f, blend);
        body.pitchRate = glm::mix(body.pitchRate, (-0.12f - body.pitch) * 2.0f, blend);
        body.rollRate = glm::mix(body.rollRate, -body.roll * 4.0f, blend);
    }
    body.heave += body.heaveRate * dt;
    body.pitch += body.pitchRate * dt;
    body.roll += body.rollRate * dt;

    const float aeroDrag = (maelstrom ? 0.88f : 0.44f) + (car.setup.wing ? 0.16f : 0.0f) +
                          (car.setup.splitter ? 0.085f : 0.0f);
    const glm::vec3 drag = car.velocity * (14.0f + aeroDrag * speed);
    glm::vec3 acceleration = (tireForces - drag + direction * jetForce.x + side * jetForce.z) / spec.mass;
    if (camp || (zone && onGround)) {
        const glm::vec3 slope = direction * car.groundSlope.x + side * car.groundSlope.y;
        acceleration -= slope * (gravity / (1.0f + glm::dot(slope, slope)));
    }
    if (zone) acceleration.y = -gravity;
    car.velocity += acceleration * dt;
    car.yawRate += yawTorque / spec.inertia.x * dt;
    const bool levelGround = (!camp && !zone) || glm::dot(car.groundSlope, car.groundSlope) < 0.0001f;
    if (onGround && throttle == 0.0f && (serviceBrake || input.handbrake ||
        (levelGround && glm::length(glm::vec2(jetForce.x, jetForce.z)) < 25.0f)) &&
        glm::dot(car.velocity, car.velocity) < 0.0025f && std::abs(car.yawRate) < 0.025f) {
        car.velocity = glm::vec3(0.0f);
        car.yawRate = 0.0f;
    }
    const auto previousPosition = car.position;
    const float previousHeight = car.position.y;
    car.position += car.velocity * dt;
    car.heading = std::remainder(car.heading + car.yawRate * dt, tau);
    if (camp) {
        camp->collide(car.position, car.velocity, dt);
        placeOnCampSurface(car, asset, *camp);
    } else if (course==Course::DustlineOval) {
        collideOval(car,asset,previousPosition);
    } else if (zone) {
        glm::vec3 normal;
        const auto contact = zoneSurface(car.position, &normal);
        constexpr float contactTolerance = 0.085f;
        car.grounded = contact.supported && car.position.y <= contact.height + contactTolerance &&
                       (onGround || (car.velocity.y <= 0.0f && previousHeight >= contact.height - contactTolerance));
        if (car.grounded) {
            alignToZoneSurface(car, asset, contact.height, normal);
        } else {
            for (auto& wheel : car.wheels) wheel.groundTravel = glm::mix(wheel.groundTravel, -0.15f, 8.0f * dt);
        }
    }
    if (maelstrom) limitSuspensionTravel(car, asset, spec, dt);
}
