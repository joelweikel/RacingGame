#include "driving.hpp"
#include "camp.hpp"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

namespace {

constexpr glm::vec3 up{0.0f, 1.0f, 0.0f};
constexpr float tau = 6.28318531f;
constexpr float gravity = 9.81f;
constexpr float wheelInertia = 1.45f;
constexpr float rpmPerRadian = 60.0f / tau;
constexpr std::array<float, highestGear> gearRatios{2.66f, 1.78f, 1.30f, 1.00f, 0.80f, 0.63f};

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
        car.gear = gear;
        car.shiftTime = 0.18f;
        car.shiftFirePending = gear > 1 && car.rpm > 3300.0f;
    }
}

float updatePowertrain(CarState& car, const EngineSpec& engine, float rearDriveFraction, float throttle, float pedal, float speed,
                       float intake, bool revving, bool handbrake, float dt)
{
    car.shiftTime = std::max(0.0f, car.shiftTime - dt);
    const float frontSpeed = (car.wheels[0].angularSpeed + car.wheels[1].angularSpeed) * 0.5f;
    const float rearSpeed = (car.wheels[2].angularSpeed + car.wheels[3].angularSpeed) * 0.5f;
    const float drivenSpeed = handbrake && rearDriveFraction < 1.0f
        ? frontSpeed : frontSpeed * (1.0f - rearDriveFraction) + rearSpeed * rearDriveFraction;
    const bool diesel = car.setup.isDiesel();
    const float drivenRpm = std::abs(drivenSpeed * ratioFor(car.gear, engine.finalDrive)) * rpmPerRadian;
    const float redlineRpm = engine.torqueCurve.back().rpm;
    const float launchClutch = std::clamp(1.0f - std::abs(speed) / 7.0f, 0.0f, 1.0f);
    const float launchRpm = revving ? idleRpm + pedal * (redlineRpm - idleRpm) * 0.96f
                                   : idleRpm + throttle * launchClutch * 1700.0f;
    const float targetRpm = car.clutchDisengaged ? launchRpm : std::clamp(std::max(launchRpm, drivenRpm), idleRpm, redlineRpm);
    car.rpm += (targetRpm - car.rpm) * (1.0f - std::exp(-12.0f * dt));

    if (car.automatic && car.gear > 0 && car.shiftTime == 0.0f && !handbrake && !revving) {
        if (car.rpm >= engine.upshiftRpm && speed > 10.0f && car.gear < highestGear) {
            selectGear(car, car.gear + 1);
        } else if (car.rpm < engine.downshiftRpm && car.gear > 1) {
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
        const float fuel = pedal * (car.shiftTime > 0.0f ? 0.08f : (revving ? 0.61f : 1.0f));
        const float flow = std::clamp((car.rpm - idleRpm) / 1950.0f, 0.0f, 1.2f);
        const float turbineWork = fuel * (0.22f + 2.9f * flow);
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
    const float ratio = ratioFor(car.gear, engine.finalDrive);
    const float offBoost = diesel ? 0.48f : 0.66f;
    const float charge = engine.boostBar > 0.0f
        ? glm::mix(offBoost, 1.0f, std::clamp(car.boost / engine.boostBar, 0.0f, 1.0f)) : 1.0f;
    const float thrust = throttle * engineTorque(engine, car.rpm) * limiter * ratio * charge * intake;
    const float drag = (1.0f - throttle) * std::copysign(engineBraking * std::abs(ratio), drivenSpeed);
    return (thrust - drag) * 0.90f;
}

// Torque caps model motor current and free-turbine stall torque. At speed, power limits both.
glm::vec2 updateTurbine(CarState& car, const EngineSpec& engine, float throttle, float pedal, bool handbrake, float dt)
{
    const bool reverse = car.gear < 0;
    const float coupling = !reverse && !car.clutchDisengaged && !handbrake ? 1.0f : 0.0f;
    car.turbineCoupling += (coupling - car.turbineCoupling) * (1.0f - std::exp(-9.0f * dt));
    const float target = reverse && !car.clutchDisengaged ? 0.0f : pedal;
    const float rate = target > car.turbineSpool ? 0.62f : 0.29f;
    car.turbineSpool += (target - car.turbineSpool) * (1.0f - std::exp(-rate * dt));
    car.rpm = glm::mix(maelstromIdleRpm, maelstromMaxRpm, car.turbineSpool);
    const float pulseRate = glm::mix(2.4f, 36.0f, car.turbineSpool * car.turbineSpool);
    car.turbinePulsePhase = std::remainder(car.turbinePulsePhase + pulseRate * dt, tau);
    car.engineLoad = pedal;
    car.shiftTime = 0.0f;
    car.afterfire = 0.0f;
    car.shiftFirePending = false;
    if (car.clutchDisengaged || handbrake) return glm::vec2(0.0f);

    const float frontSpeed = std::abs((car.wheels[0].angularSpeed + car.wheels[1].angularSpeed) * 0.5f);
    const float rearSpeed = std::abs((car.wheels[2].angularSpeed + car.wheels[3].angularSpeed) * 0.5f);
    const float motorPower = maelstromMotorHp * wattsPerHorsepower;
    const float motorStallTorque = glm::mix(1700.0f, 3150.0f, car.turbineLaunch);
    glm::vec2 torque = glm::min(glm::vec2(motorStallTorque),
                               motorPower / glm::max(glm::vec2(frontSpeed, rearSpeed), glm::vec2(1.0f)));
    const float reverseLimit = reverse ? 1.0f - glm::smoothstep(24.0f, 38.0f, std::max(frontSpeed, rearSpeed)) : 1.0f;
    torque *= throttle * reverseLimit;
    car.electricHorsepower = glm::dot(torque, glm::vec2(frontSpeed, rearSpeed)) / wattsPerHorsepower;
    if (reverse) return -torque;
    const float shaftPower = engineHorsepower(car.rpm, engineTorque(engine, car.rpm)) * wattsPerHorsepower;
    const float turbineTorque = std::min(7400.0f * car.turbineSpool, shaftPower * 0.90f / std::max(1.0f, rearSpeed));
    torque.y += turbineTorque * throttle;
    return torque;
}

float springLoad(const SuspensionState& body, const glm::vec3& hub, float staticLoad, bool rear, float springScale)
{
    const float compression = -body.heave - body.pitch * hub.x + body.roll * hub.z;
    const float compressionRate = -body.heaveRate - body.pitchRate * hub.x + body.rollRate * hub.z;
    const float springRate = (rear ? 37500.0f : 41500.0f) * springScale;
    const float damper = (rear ? 3150.0f : 3450.0f) * std::sqrt(springScale);
    const float bumpStop = std::max(0.0f, compression - 0.065f) * 125000.0f;
    return std::max(0.0f, staticLoad + springRate * compression + damper * compressionRate + bumpStop);
}

glm::vec2 limitTireForce(glm::vec2 force, float magnitude, float grip, bool locked, float donut)
{
    if (magnitude > grip) {
        const float gripFraction = grip / magnitude;
        const float longitudinalShare = force.x * force.x / (magnitude * magnitude);
        const float slidingGrip = locked ? 1.0f
            : 1.0f - 0.22f * (1.0f - gripFraction) * glm::mix(longitudinalShare, 1.0f, donut);
        force *= gripFraction * slidingGrip;
    }
    return force;
}

glm::vec3 tireForce(WheelState& wheel, const glm::vec3& direction, const glm::vec3& contactVelocity,
                   float radius, float load, float nominalLoad, float surfaceGrip, float lateralGrip,
                   float lateralStiffness, float driveTorque,
                   float tractionSlip, float extraSlipSpeed, float brakeTorque, bool locked, float donut, float dt)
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
    const float corneringStiffness = glm::mix(lateralStiffness * load, 38000.0f * stiffnessScale, donut);
    const float lateralForce = -corneringStiffness * std::atan2(sideSpeed, slipReference) / lateralScale;
    if (tractionSlip > 0.0f && driveTorque != 0.0f) {
        const float driveSign = std::copysign(1.0f, driveTorque);
        const float targetSlipSpeed = driveSign * (tractionSlip * slipReference + extraSlipSpeed);
        const float targetSpin = (forwardSpeed + targetSlipSpeed) / radius;
        const glm::vec2 targetDemand{longStiffness * targetSlipSpeed, lateralForce};
        const float targetForce = limitTireForce(targetDemand, glm::length(targetDemand), grip, false, donut).x;
        // Add only enough torque to reach the target slip, accounting for cornering and wheel inertia.
        const float torqueLimit = targetForce * radius + (targetSpin - wheel.angularSpeed) * wheelInertia / dt;
        driveTorque = driveSign * std::clamp(torqueLimit * driveSign, 0.0f, std::abs(driveTorque));
    }

    float freeSpin = wheel.angularSpeed + driveTorque * dt / wheelInertia;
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

void drive(CarState& car, const CarAsset& asset, const DriveInput& input, float dt, const CampWorld* camp, Course course)
{
    const CarSpec& spec = carSpec(asset.model);
    const EngineSpec& engine = engineSpec(asset.model, car.setup.engine);
    const bool maelstrom = asset.model == CarModel::Maelstrom;
    const bool turbine = isTurbine(asset.model, car.setup.engine);
    const glm::vec3 direction = forward(car.heading);
    const glm::vec3 side = glm::cross(direction, up);
    const float forwardSpeed = glm::dot(car.velocity, direction);
    const float speed = glm::length(car.velocity);
    const float wheelbase = asset.hubs[0].x - asset.hubs[2].x;

    constexpr float reverseThreshold = 0.6f;
    const bool clutchWasOpen = car.clutchDisengaged;
    car.launchStaged = input.launch && speed < 1.5f;
    car.clutchDisengaged = input.clutch || car.launchStaged;
    const float requestedThrottle = input.launch && !car.launchStaged ? 0.0f : input.throttle;
    if (car.launchStaged && speed < reverseThreshold) selectGear(car, 1);
    const bool oppositeGear = !car.clutchDisengaged && requestedThrottle * static_cast<float>(car.gear) < 0.0f;
    const bool directionBrake = !car.clutchDisengaged && (requestedThrottle * forwardSpeed < -reverseThreshold ||
                                (oppositeGear && speed >= reverseThreshold));
    const bool serviceBrake = input.serviceBrake || directionBrake || car.launchStaged;
    car.brakeLights = serviceBrake || input.handbrake;
    if (oppositeGear && !serviceBrake) {
        selectGear(car, requestedThrottle < 0.0f ? -1 : 1);
    }
    const bool gearMatches = requestedThrottle * static_cast<float>(car.gear) > 0.0f;
    const float throttle = !car.clutchDisengaged && !serviceBrake && gearMatches ? std::abs(requestedThrottle) : 0.0f;
    const bool revving = car.clutchDisengaged || (speed < 2.0f && (input.serviceBrake || input.handbrake));
    const float pedal = revving ? std::max(0.0f, requestedThrottle) : throttle;
    glm::vec3 jetForce(0.0f);
    float jetPitch = 0.0f;
    float jetRoll = 0.0f;
    float jetYaw = 0.0f;
    glm::vec2 turbineDrive(0.0f);
    car.electricHorsepower = 0.0f;
    if (turbine) {
        car.turbineLaunch = (throttle > 0.0f && !input.handbrake)
            ? car.turbineLaunch * std::exp(-5.0f * dt) : 0.0f;
        if (clutchWasOpen && !car.clutchDisengaged && !input.handbrake && car.gear > 0 &&
            car.turbineCoupling < 0.75f && car.turbineSpool > 0.68f) {
            ++car.turbineEngagements;
            if (speed < 4.0f) {
                car.turbineLaunch = throttle * glm::smoothstep(0.68f, 0.93f, car.turbineSpool);
            }
        }
        turbineDrive = updateTurbine(car, engine, throttle, pedal, input.handbrake, dt);
        if (!asset.gasolineExhaust.empty()) {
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
    const float donut = !maelstrom && spec.rearDriveFraction == 1.0f && car.gear == 1 && input.steering * car.yawRate >= 0.0f
        ? std::clamp((throttle - 0.82f) / 0.18f, 0.0f, 1.0f) *
          std::clamp((std::abs(input.steering) - 0.82f) / 0.18f, 0.0f, 1.0f) *
          std::clamp((10.0f - speed) / 4.0f, 0.0f, 1.0f)
        : 0.0f;
    // Bound cornering demand at speed and give the driver more steering toward the travel direction.
    const float airflowSquared = forwardSpeed * forwardSpeed;
    const float frontDownforce = ((maelstrom ? 2.6f : 0.0f) + (car.setup.splitter ? 0.42f : 0.0f)) * airflowSquared;
    const float rearDownforce = ((maelstrom ? 3.3f : 0.0f) + (car.setup.wing ? 0.69f : 0.0f)) * airflowSquared;
    const float frontJetLoad = (asset.hubs[2].x * jetForce.y - jetPitch) / wheelbase;
    const float aeroGrip = (frontDownforce + rearDownforce + 2.0f * frontJetLoad) / spec.mass;
    const float turnLimit = std::atan2(wheelbase * (spec.frontLateralGrip * gravity + aeroGrip), speed * speed);
    const float rearSideSpeed = glm::dot(car.velocity, side) - car.yawRate * asset.hubs[2].x;
    const float rearTravelAngle = std::atan2(-rearSideSpeed * std::copysign(1.0f, forwardSpeed),
                                            std::abs(forwardSpeed));
    const float countersteer = std::max(0.0f, rearTravelAngle * std::copysign(1.0f, input.steering) - 0.06f);
    // The front tires need extra steer angle to build force through tire slip.
    const float slipAllowance = 0.008f * airflowSquared / (airflowSquared + 25.0f);
    const float normalLimit = std::min(0.54f, turnLimit + slipAllowance + countersteer);
    float steeringTarget = input.steering * normalLimit;
    if (donut > 0.0f) {
        // Ease off the front lock as the rear swings out to keep the circle steady.
        const float outwardSpeed = glm::dot(car.velocity, side) * std::copysign(1.0f, input.steering);
        const float slideAngle = std::atan2(outwardSpeed, std::max(0.5f, forwardSpeed));
        const float donutLock = std::max(-0.35f, 0.54f - 2.0f * std::max(0.0f, slideAngle - 0.15f));
        steeringTarget += (input.steering * donutLock - steeringTarget) * donut;
    }
    car.steering = approach(car.steering, steeringTarget, 2.5f * dt);

    const float driftAllowance = !maelstrom && spec.rearDriveFraction == 1.0f && car.gear > 0
        ? std::clamp((throttle - 0.75f) * 4.0f, 0.0f, 1.0f) *
          std::clamp((std::abs(input.steering) - 0.35f) * 2.0f, 0.0f, 1.0f) *
          std::clamp((speed - 3.0f) / 4.0f, 0.0f, 1.0f)
        : 0.0f;
    const float tractionSlip = throttle > 0.0f ? 0.10f + 0.18f * driftAllowance + 0.07f * car.turbineLaunch : 0.0f;
    const float donutSlipSpeed = 12.0f * donut;
    // Blend into the high-slip tire response for the existing low-speed donut control.
    const float donutHandling = std::min(1.0f, 2.0f * donut);
    float rearDriveFraction = spec.rearDriveFraction;
    if (spec.onDemandAwd) {
        const float frontSpeed = (car.wheels[0].angularSpeed + car.wheels[1].angularSpeed) * 0.5f;
        const float rearSpeed = (car.wheels[2].angularSpeed + car.wheels[3].angularSpeed) * 0.5f;
        const float frontOverspeed = (frontSpeed - rearSpeed) * asset.wheelRadius *
                                     std::copysign(1.0f, input.throttle);
        const float demand = glm::smoothstep(0.45f, 1.0f, throttle);
        const float slip = glm::smoothstep(0.15f, 1.4f, frontOverspeed) * glm::smoothstep(0.0f, 0.4f, throttle);
        const float target = std::max(demand, slip) * spec.rearDriveFraction;
        car.rearDriveFraction = approach(car.rearDriveFraction, target, dt * 3.5f);
        rearDriveFraction = car.rearDriveFraction;
    }
    const float driveTorque = turbine ? 0.0f :
        updatePowertrain(car, engine, rearDriveFraction, throttle, pedal, forwardSpeed,
                         intakeMultiplier(asset.model, car.setup), revving, input.handbrake, dt);

    const float weight = spec.mass * gravity;
    const float frontStaticLoad = -asset.hubs[2].x / wheelbase * weight;
    const float nominalLoad = weight * 0.25f;

    glm::vec3 tireForces(0.0f);
    const glm::mat3 ground = camp ? campGroundFrame(car) : glm::mat3(direction, up, side);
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
        const float surfaceGrip = groundGrip(groundContact(course, camp, car.position + patch, asset.groundHeight).surface);
        const glm::vec3 wheelDirection = rear ? direction : forward(car.heading + frontWheelSteering(asset, i, car.steering));
        const float staticLoad = (rear ? weight - frontStaticLoad : frontStaticLoad) * 0.5f;
        const float load = springLoad(car.suspension, hub, staticLoad, rear, spec.springScale);
        car.wheels[i].load = load;
        const float brakeTorque = serviceBrake ? (rear ? 880.0f : 1500.0f) * (maelstrom ? 1.65f : 1.0f) : 0.0f;
        const float axleDriveFraction = rear ? rearDriveFraction : 1.0f - rearDriveFraction;
        const float axleTorque = turbine ? turbineDrive[static_cast<int>(rear)] : driveTorque * axleDriveFraction;
        // Give the rear tires reserve so the front starts to push before the rear steps out.
        const float lateralGrip = spec.frontLateralGrip + (rear ? 0.17f : 0.0f);
        const glm::vec3 force = tireForce(car.wheels[i], wheelDirection, contactVelocity, asset.wheelRadius,
                                        load, nominalLoad, surfaceGrip, lateralGrip,
                                        rear ? 18.0f : 16.0f, axleTorque * 0.5f,
                                        tractionSlip, rear ? donutSlipSpeed : 0.0f,
                                        brakeTorque, rear && input.handbrake, donutHandling, dt);
        tireForces += force;
        yawTorque += glm::cross(offset, force).y;
        verticalForce += load;
        pitchTorque += hub.x * load;
        rollTorque -= hub.z * load;
    }

    // Forces at the contact patches also pitch and roll the sprung body about its center of gravity.
    pitchTorque += spec.centerOfGravityHeight * glm::dot(tireForces, direction);
    rollTorque -= spec.centerOfGravityHeight * glm::dot(tireForces, side);
    SuspensionState& body = car.suspension;
    body.heaveRate += verticalForce / spec.mass * dt;
    body.pitchRate += pitchTorque / spec.inertia.y * dt;
    body.rollRate += rollTorque / spec.inertia.z * dt;
    body.heave += body.heaveRate * dt;
    body.pitch += body.pitchRate * dt;
    body.roll += body.rollRate * dt;

    const float aeroDrag = (maelstrom ? 0.88f : 0.44f) + (car.setup.wing ? 0.16f : 0.0f) +
                          (car.setup.splitter ? 0.085f : 0.0f);
    const glm::vec3 drag = car.velocity * (14.0f + aeroDrag * speed);
    glm::vec3 acceleration = (tireForces - drag + direction * jetForce.x + side * jetForce.z) / spec.mass;
    if (camp) {
        const glm::vec3 slope = direction * car.groundSlope.x + side * car.groundSlope.y;
        acceleration -= slope * (gravity / (1.0f + glm::dot(slope, slope)));
    }
    car.velocity += acceleration * dt;
    car.yawRate += yawTorque / spec.inertia.x * dt;
    if (throttle == 0.0f && (serviceBrake || glm::length(glm::vec2(jetForce.x, jetForce.z)) < 25.0f) &&
        glm::dot(car.velocity, car.velocity) < 0.0025f && std::abs(car.yawRate) < 0.025f) {
        car.velocity = glm::vec3(0.0f);
        car.yawRate = 0.0f;
    }
    car.position += car.velocity * dt;
    car.heading = std::remainder(car.heading + car.yawRate * dt, tau);
    if (camp) {
        camp->collide(car.position, car.velocity);
        placeOnCampSurface(car, asset, *camp);
    }
}
