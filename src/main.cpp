#include "audio.hpp"
#include "camp.hpp"
#include "camp_trees.hpp"
#include "hud.hpp"
#include "menu.hpp"
#include "drag_race.hpp"
#include "track_flags.hpp"
#include "local_session.hpp"
#include "local_ui.hpp"
#include "local_trial.hpp"
#include "local_session_tests.hpp"
#include "mmorp_zone.hpp"
#ifdef RACING_DXR
#include "path_tracing.hpp"
#endif

#ifdef __EMSCRIPTEN__
#include <GLFW/emscripten_glfw3.h>
#include <emscripten/emscripten.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr float fixedStep = 1.0f / 120.0f;

void renderTrials(SceneView view, Renderer& first, Renderer& second, const CarAsset& asset,
                  TireEffects& effects, TireEffects& other, const std::array<LocalTrial,2>& trial,
                  int width, int height, bool night)
{
    const auto& players = view.localSession->players;
    const auto& secondAsset = *view.secondAsset;
    view.splitDriver = 0;
    view.outputY = height/2;
    first.render(asset,players[0],trial[0].camera,effects,width,height-height/2,night,view);
    view.splitDriver = 1;
    view.outputY = 0;
    view.secondAsset = &asset;
    view.secondRenderer = &first;
    view.secondEffects = &effects;
    second.render(secondAsset,players[1],trial[1].camera,other,width,std::max(1,height/2),night,view);
    glViewport(0,0,width,height);
}

struct TitleDrift {
    CarState car;
    TireEffects effects{400, 1.85f};

    void update(const CarAsset& asset, float dt)
    {
        if (!primed_) {
            // Fill the smoke trail and lay down tread before the first visible frame.
            for (int i = 0; i < 270; ++i) advance(asset, fixedStep);
            primed_ = true;
        }
        advance(asset, dt * 0.16f);
    }

    ChaseCamera camera() const
    {
        ChaseCamera view;
        view.yaw = 2.16f + 0.24f * std::sin(phase_);
        view.pitch = -0.017f + 0.035f * std::sin(phase_ * 2.0f);
        return view;
    }

private:
    void advance(const CarAsset& asset, float dt)
    {
        constexpr float radius = 14.0f;
        constexpr float turnRate = 0.68f;
        constexpr float tau = 6.283185307f;
        phase_ = std::remainder(phase_ + turnRate * dt, tau);
        car.position = radius * glm::vec3(std::sin(phase_), 0.0f, -std::cos(phase_));
        car.velocity = forward(-phase_) * (radius * turnRate);
        car.heading = -phase_ - 0.60f - 0.11f * std::sin(phase_);
        car.yawRate = -turnRate * (1.0f + 0.11f * std::cos(phase_));
        car.steering = 0.38f + 0.055f * std::sin(phase_ * 2.0f);
        car.suspension.roll = -0.041f - 0.012f * std::sin(phase_ * 2.0f);
        car.suspension.pitch = 0.014f * std::cos(phase_);
        for (std::size_t i = 0; i < car.wheels.size(); ++i) {
            auto& wheel = car.wheels[i];
            const bool rear = i >= 2;
            wheel.slip = rear ? 0.91f + 0.08f * std::sin(phase_ + static_cast<float>(i)) : 0.11f;
            const float spin = (rear ? 1.42f : 1.0f) * radius * turnRate / asset.wheelRadius;
            wheel.angle = std::remainder(wheel.angle + spin * dt, tau);
        }
        effects.update(asset, car, dt);
    }

    float phase_ = -1.52f;
    bool primed_ = false;
};

struct CameraInput {
    bool looking = false;
    glm::dvec2 previousCursor{0.0};

    void update(GLFWwindow* window, ChaseCamera& camera, float dt, glm::vec2 look)
    {
        const bool dragging = glfwGetWindowAttrib(window, GLFW_FOCUSED) &&
                              glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
        if (dragging != looking) {
#ifndef __EMSCRIPTEN__
            glfwSetInputMode(window, GLFW_CURSOR, dragging ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
#endif
            glfwGetCursorPos(window, &previousCursor.x, &previousCursor.y);
            looking = dragging;
        }
        glm::dvec2 cursor;
        glfwGetCursorPos(window, &cursor.x, &cursor.y);
        if (looking) camera.update(glm::vec2(cursor - previousCursor), true, dt);
        else camera.updateStick(look, dt);
        previousCursor = cursor;
    }
};

void smokeTestDrag(const CarAsset& asset, Renderer& renderer, TireEffects& effects)
{
    DragRace race;
    CarState state;
    DriveInput stage{1,0,false,false,false,true};
    race.reset(state);
    SceneView scene;
    scene.course = Course::DragStrip;
    const auto tree = [&](int signal) {
        scene.dragSignal = signal;
        renderer.render(asset, state, ChaseCamera{}, effects, 640, 360, false, scene);
        std::vector<unsigned char> pixels(640 * 360 * 4);
        glReadPixels(0, 0, 640, 360, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        return pixels;
    };
    // Test the pennants along both straights and around both turns.
    for (float time : {0.f,.39f,1.2f}) {
        int panel=0;
        glm::vec3 pole{};
        trackFlags(Course::DustlineOval,time,[&](auto a,auto b,auto,auto,unsigned) {
            if (panel%10==0) pole=a;
            if (++panel%10==0 && (b.x<=pole.x || b.z<=pole.z))
                throw std::runtime_error("Dustline pennant points against the wind");
        });
    }
    // With the camera and car parked, only the fabric and its shadows move.
    for (const auto course : {Course::DustlineOval,Course::DragStrip}) {
        scene.course=course;
        scene.time=0;
        const auto first=tree(0);
        scene.time=.39f;
        const auto next=tree(0);
        int motion=0;
        for (std::size_t i=0; i<first.size(); i+=4)
            if (std::abs(int(first[i])-int(next[i]))>12) ++motion;
        if (motion<12) throw std::runtime_error("Track flags did not animate");
    }
    const auto red = tree(5);
    const auto green = tree(4);
    int changed = 0;
    for (std::size_t i = 1; i < red.size(); i += 4) changed += green[i] > red[i] + 60;
    if (changed < 8 || glGetError() != GL_NO_ERROR)
        throw std::runtime_error("Drag tree lights did not render in the chase view");
    race.step(state, asset, stage, fixedStep);
    race.step(state, asset, {1}, fixedStep);
    if (race.signal() != 5) throw std::runtime_error("Early drag launch was not rejected");
    state = {};
    race.reset(state);
    for (int i=0; i<204; ++i) {
        race.step(state, asset, stage, fixedStep);
        if (i%60==0 && race.signal()!=1+i/60) throw std::runtime_error("Drag tree sequence failed");
    }
    if (std::abs(state.position.x) > .1f) throw std::runtime_error("Staged car rolled");
    for (int i=0; i<4800 && race.phase==DragRace::Phase::Racing; ++i)
        race.step(state, asset, {1}, fixedStep);
    if (race.phase!=DragRace::Phase::Finished || std::abs(race.reaction-.2f)>.001f ||
        race.elapsedTime < 2 || race.trapMph < 20)
        throw std::runtime_error("Quarter-mile run failed at "+std::to_string(state.position.x)+" m");
    const float result = race.elapsedTime;
    race.step(state, asset, {}, fixedStep);
    if (race.elapsedTime != result) throw std::runtime_error("Drag timing did not stop at the finish");
    state = {};
    race.reset(state);
    state.position.z = .9f;
    race.step(state, asset, stage, fixedStep);
    if (!race.leftLane || race.signal()!=5) throw std::runtime_error("Crossing the centerline should foul");
}

void smokeTestOvalWalls(const CarAsset& asset)
{
    const auto run = [&](float x,float z,float heading) {
        CarState car;
        car.position = {x,0,z};
        car.heading = heading;
        car.velocity = forward(heading)*105.f;
        for (int i=0;i<18;++i) drive(car,asset,{},fixedStep,nullptr,Course::DustlineOval);
        return car;
    };
    constexpr float halfPi = 1.57079633f;
    if (run(0,0,halfPi).position.z<=-9 || run(0,0,-halfPi).position.z>=10 ||
        run(0,-17,-halfPi).position.z>=-9 || run(72,26,0).position.x>=81 ||
        run(0,-7,0).position.x>=12)
        throw std::runtime_error("Dustline barrier or bridge collision failed");
    for (float x : {-30.f,30.f}) {
        if (run(x,0,halfPi).position.z>=-10 || run(x,52,-halfPi).position.z<=62 ||
            run(x,-15,-halfPi).position.z<=-8 || run(x,67,halfPi).position.z>=60)
            throw std::runtime_error("Dustline sand exit blocked");
    }
}

void smokeTestRoadGrip(const CarAsset& asset)
{
    const float roadGrip = asset.model == CarModel::Gale ? 1.10f
                         : asset.model == CarModel::SlimCruiser ? 0.99f : 1.05f;
    const std::pair<float, float> speedAndGripScale[] = {
        {20.0f, 1.14f}, {27.5f, 1.17f}, {35.0f, 1.10f}, {45.0f, 1.0f}, {56.0f, 1.0f}, {74.5f, 1.0f},
    };
    for (const auto& [mph, gripScale] : speedAndGripScale) {
        const float targetG = roadGrip * gripScale;
        const float speed = mph / metersPerSecondToMph;
        CarState car;
        car.velocity.x = speed;
        for (auto& wheel : car.wheels) wheel.angularSpeed = speed / asset.wheelRadius;
        for (int step = 0; step < 480; ++step) {
            const glm::vec3 before = car.velocity;
            drive(car, asset, {0.0f, 1.0f}, fixedStep);
            const glm::vec3 sideways = glm::normalize(glm::cross(before, glm::vec3(0, 1, 0)));
            const float lateralG = -glm::dot(car.velocity - before, sideways) / (9.81f * fixedStep);
            // Hold test speed by scaling along the car's travel direction after measuring lateral force.
            car.velocity *= speed / glm::length(car.velocity);
            if (step == 29 && !(lateralG >= 0.5f * targetG)) {
                throw std::runtime_error("Road tires built cornering force too slowly at " + std::to_string(mph) + " mph");
            }
            if (step >= 360 && !(std::abs(lateralG - targetG) <= 0.05f)) {
                throw std::runtime_error("Sustained cornering grip out of range at " + std::to_string(mph) + " mph");
            }
        }
    }
}

void smokeTestHandling(const CarAsset& asset)
{
    CarState launch;
    for (int step = 0; step < 120; ++step) {
        drive(launch, asset, {1.0f}, fixedStep);
        const float slipReference = std::max(2.5f, launch.velocity.x);
        for (const auto& wheel : launch.wheels) {
            if (wheel.angularSpeed * asset.wheelRadius - launch.velocity.x > 0.16f * slipReference) {
                throw std::runtime_error("Traction control allowed excessive wheelspin during launch");
            }
        }
    }

    const auto rolling = [&](float speed) {
        CarState car;
        car.velocity.x = speed;
        for (auto& wheel : car.wheels) {
            wheel.angularSpeed = speed / asset.wheelRadius;
        }
        return car;
    };
    CarState corner = rolling(20.0f);
    for (int step = 0; step < 120; ++step) {
        drive(corner, asset, {0.0f, 1.0f}, fixedStep);
    }
    const glm::vec3 cornerDirection = forward(corner.heading);
    const float cornerSpeed = glm::length(corner.velocity);
    if (cornerSpeed < 17.0f || glm::dot(corner.velocity, cornerDirection) < 0.99f * cornerSpeed ||
        corner.position.z > -2.0f) {
        throw std::runtime_error("Coasting turn lost grip or failed to rotate");
    }

    CarState powerTurn = rolling(10.0f);
    for (int step = 0; step < 60; ++step) {
        drive(powerTurn, asset, {1.0f, 1.0f}, fixedStep);
    }
    const float frontSlip = std::max(powerTurn.wheels[0].slip, powerTurn.wheels[1].slip);
    const float rearSlip = std::max(powerTurn.wheels[2].slip, powerTurn.wheels[3].slip);
    if (frontSlip > 0.45f || powerTurn.heading < 0.2f || rearSlip > 0.45f) {
        throw std::runtime_error("Assisted power turn lost grip or failed to rotate");
    }
}

void smokeTestDonuts(const CarAsset& asset)
{
    for (const float steering : {-1.0f, 1.0f}) {
        CarState car;
        cycleDriveMode(asset.model, car);
        cycleDriveMode(asset.model, car);
        for (int step = 0; step < 720; ++step) {
            drive(car, asset, {1.0f, steering}, fixedStep);
        }

        const glm::vec3 start = car.position;
        float rotation = 0.0f;
        for (int step = 0; step < 600; ++step) {
            drive(car, asset, {1.0f, steering}, fixedStep);
            const glm::vec3 side = glm::cross(forward(car.heading), glm::vec3{0.0f, 1.0f, 0.0f});
            const float speed = glm::length(car.velocity);
            const float lateralFraction = glm::dot(car.velocity, side) * steering / std::max(0.01f, speed);
            const float rearSlip = std::max(car.wheels[2].slip, car.wheels[3].slip);
            const float distance = glm::length(car.position - start);
            if (speed < 3.0f || speed > 8.0f || lateralFraction < 0.22f || rearSlip < 0.65f ||
                car.brakeLights || distance > 10.0f) {
                throw std::runtime_error("SlimRider failed to sustain a tight donut in Derelict mode at step " +
                    std::to_string(step) + " with speed " + std::to_string(speed) +
                    ", lateral velocity fraction " + std::to_string(lateralFraction) +
                    ", rear slip " + std::to_string(rearSlip) + ", and distance " + std::to_string(distance));
            }
            rotation += car.yawRate * steering * fixedStep;
        }
        if (rotation < 6.28318531f) {
            throw std::runtime_error("SlimRider did not complete a full donut rotation");
        }

        for (int step = 0; step < 180; ++step) {
            drive(car, asset, {0.45f}, fixedStep);
        }
        if (std::abs(car.yawRate) > 0.1f || std::max(car.wheels[2].slip, car.wheels[3].slip) > 0.2f) {
            throw std::runtime_error("SlimRider did not regain traction after exiting the donut");
        }
    }
}

void smokeTestOvalSurfaces(const CarAsset& asset, TireEffects& effects)
{
    constexpr Course course = Course::DustlineOval;
    CarState road, sand;
    sand.position.z = 18.0f;
    road.velocity.x = sand.velocity.x = 22.0f;
    for (CarState* state : {&road, &sand}) {
        for (auto& wheel : state->wheels) wheel.angularSpeed = state->velocity.x / asset.wheelRadius;
        for (int step = 0; step < 60; ++step) drive(*state, asset, {0.0f, 0.0f, true}, fixedStep, nullptr, course);
    }
    if (road.velocity.x >= sand.velocity.x - 1.5f) {
        throw std::runtime_error("Dustline Oval braking speeds on asphalt and sand: " +
            std::to_string(road.velocity.x) + " vs " + std::to_string(sand.velocity.x) + " m/s");
    }

    CarState sliding;
    sliding.velocity.x = 22.0f;
    for (auto& wheel : sliding.wheels) wheel.slip = 0.8f;
    const auto advance = [&](float z, int steps) {
        sliding.position.z = z;
        for (int step = 0; step < steps; ++step) {
            sliding.position += sliding.velocity * fixedStep;
            effects.update(asset, sliding, fixedStep, nullptr, course);
        }
    };
    const auto mixedZ = ovalRoadHalfWidth;
    advance(mixedZ, 15);
    if (effects.markCount() == 0 || effects.markCount() > 28) {
        throw std::runtime_error("Dustline Oval did not restrict marks to the paved-side tires");
    }
    const auto pavedMarks = effects.markCount();
    for (auto& wheel : sliding.wheels) wheel.slip = 0.0f;
    advance(18.0f, 20);
    if (effects.markCount() != pavedMarks) throw std::runtime_error("Dustline Oval sand added rubber");
    effects.clear();
    advance(18.0f, 20);
    if (effects.markCount() != 0 || effects.smokeCount() == 0) {
        throw std::runtime_error("Rolling on Dustline Oval sand did not kick up dust");
    }
    effects.clear();
}

void smokeTest(const CarAsset& asset, Renderer& renderer, TireEffects& effects, GLFWwindow* window,
               const std::filesystem::path& assets)
{
    smokeTestDonuts(asset);
    smokeTestOvalSurfaces(asset, effects);
    CarState car;
    effects.update(asset, car, fixedStep);
    if (effects.markCount() != 0 || effects.smokeCount() != 0) {
        throw std::runtime_error("Stationary tires produced skid effects");
    }
    CarState launch;
    for (int step = 0; step < 120; ++step) {
        drive(launch, asset, {1.0f}, fixedStep);
    }
    if (launch.suspension.pitch < 0.008f || launch.wheels[2].load <= launch.wheels[0].load + 300.0f) {
        throw std::runtime_error("Suspension squat or rear weight transfer check failed");
    }
    for (int step = 0; step < 840; ++step) {
        drive(car, asset, {1.0f}, fixedStep);
    }
    if (car.position.x < 85.0f || car.velocity.x < 25.0f || car.gear < 2 ||
        car.wheels[0].angularSpeed <= 0.0f || std::abs(car.position.z) > 0.05f) {
        throw std::runtime_error("Straight-line acceleration, wheel rotation, or automatic shifting check failed");
    }
    const int automaticGear = car.gear;
    CarState manual = car;
    shiftGear(manual, -1);
    if (manual.automatic || manual.gear != automaticGear - 1 || manual.shiftTime <= 0.0f) {
        throw std::runtime_error("Manual downshift check failed");
    }
    shiftGear(manual, 1);
    if (manual.gear != automaticGear) {
        throw std::runtime_error("Manual upshift check failed");
    }
    CarState directionChange = car;
    for (int step = 0; step < 30; ++step) {
        drive(directionChange, asset, {-1.0f}, fixedStep);
    }
    if (!directionChange.brakeLights || directionChange.gear <= 0 || directionChange.velocity.x >= car.velocity.x - 1.0f) {
        throw std::runtime_error("Brake-before-reverse check failed");
    }
    if (directionChange.suspension.pitch >= -0.008f ||
        directionChange.wheels[0].load <= directionChange.wheels[2].load + 300.0f) {
        throw std::runtime_error("Suspension dive or front weight transfer check failed");
    }

    CarState turn;
    for (int step = 0; step < 300; ++step) {
        drive(turn, asset, {1.0f}, fixedStep);
    }
    CarState slide = turn;
    for (int step = 0; step < 60; ++step) {
        drive(turn, asset, {0.0f, 1.0f}, fixedStep);
        drive(slide, asset, {0.0f, 1.0f, false, true}, fixedStep);
        effects.update(asset, slide, fixedStep);
    }
    if (turn.position.z >= -0.3f || turn.heading <= 0.1f || turn.steering <= 0.1f) {
        throw std::runtime_error("Steering check failed");
    }
    const float outsideLoad = turn.wheels[0].load + turn.wheels[2].load;
    const float insideLoad = turn.wheels[1].load + turn.wheels[3].load;
    if (turn.suspension.roll <= 0.012f || outsideLoad <= insideLoad + 800.0f) {
        throw std::runtime_error("Body roll or lateral weight transfer check failed");
    }
    if (slide.wheels[2].angularSpeed != 0.0f || slide.wheels[3].angularSpeed != 0.0f ||
        slide.wheels[0].angularSpeed <= 1.0f || slide.heading <= turn.heading + 0.05f) {
        throw std::runtime_error("Rear handbrake lock or rotation check failed");
    }
    if (effects.markCount() < 8 || effects.smokeCount() < 4) {
        throw std::runtime_error("Sliding tires did not produce trails and smoke");
    }

    for (int step = 0; step < 840; ++step) {
        drive(car, asset, {0.0f, 0.0f, true}, fixedStep);
    }
    if (glm::length(car.velocity) > 0.07f) {
        throw std::runtime_error("Braking check failed");
    }
    if (std::abs(car.suspension.pitch) > 0.002f || std::abs(car.suspension.heave) > 0.002f) {
        throw std::runtime_error("Suspension did not settle after stopping");
    }

    const glm::vec3 stop = car.position;
    for (int step = 0; step < 120; ++step) {
        drive(car, asset, {-1.0f}, fixedStep);
    }
    if (car.brakeLights || car.gear >= 0 || glm::dot(car.position - stop, forward(car.heading)) >= -0.2f) {
        throw std::runtime_error("Reverse check failed");
    }

    ChaseCamera camera;
    camera.update({100.0f, -20.0f}, true, fixedStep);
    const float orbit = camera.yaw;
    camera.update({}, false, 0.4f);
    if (std::abs(orbit) < 0.5f || camera.yaw != orbit || camera.pitch >= 0.0f) {
        throw std::runtime_error("Camera look or recenter delay check failed");
    }
    camera.update({}, false, 2.0f);
    if (std::abs(camera.yaw) > 0.005f || std::abs(camera.pitch) > 0.005f) {
        throw std::runtime_error("Camera recenter check failed");
    }
    camera.updateSpeed(12.0f, fixedStep);
    if (camera.speedEffect != 0.0f) {
        throw std::runtime_error("Speed effects active at low speed");
    }
    camera.updateSpeed(60.0f / metersPerSecondToMph, 1.0f);
    if (camera.speedEffect < 0.10f || camera.speedEffect > 0.30f) {
        throw std::runtime_error("Speed effects did not build progressively around 60 mph");
    }
    camera.updateSpeed(68.0f, 1.0f);
    if (camera.speedEffect < 0.9f) {
        throw std::runtime_error("Speed effects did not ramp in");
    }
    camera.updateSpeed(3.0f, 2.0f);
    if (camera.speedEffect > 0.005f) {
        throw std::runtime_error("Speed effects did not ramp out");
    }

    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(window, &width, &height);
    if (width <= 0 || height <= 0) {
        throw std::runtime_error("Cannot read the OpenGL framebuffer");
    }
    renderer.render(asset, car, ChaseCamera{}, effects, width, height);
    std::array<unsigned char, 4> groundPixel{};
    std::array<unsigned char, 4> skyPixel{};
    glReadPixels(12, 12, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, groundPixel.data());
    glReadPixels(12, height - 12, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, skyPixel.data());
    UiDraw ui(assets);
    ui.begin(width, height);
    drawHud(ui, car, asset.model, courseName(Course::TestGrid), "Esc", true);
    ui.finish();
    const auto view = ui.viewportBounds();
    const auto accent = ui.toScreen({view.x + view.w - 264, view.y + view.h - 121});
    std::array<unsigned char, 4> hudPixel{};
    glReadPixels(static_cast<int>(accent.x), height - static_cast<int>(accent.y),
                 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, hudPixel.data());
    if (glGetError() != GL_NO_ERROR || skyPixel[2] <= groundPixel[2] + 25 ||
        hudPixel[0] < 200 || hudPixel[1] > 120) {
        throw std::runtime_error("OpenGL scene or dashboard framebuffer check failed");
    }

    const auto readFrame = [&]() {
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * 4);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        return pixels;
    };
    const auto capture = [&](const CarState& state, const ChaseCamera& view, bool night) {
        renderer.render(asset, state, view, effects, width, height, night);
        return readFrame();
    };
    ChaseCamera effectView;
    effectView.yaw = -0.60f;
    effectView.pitch = 0.27f;
    const auto withSmoke = capture(slide, effectView, false);
    const std::size_t marks = effects.markCount();
    for (int step = 0; step < 260; ++step) {
        effects.update(asset, CarState{}, fixedStep);
    }
    if (effects.smokeCount() != 0 || effects.markCount() != marks) {
        throw std::runtime_error("Smoke or skid mark lifetime check failed");
    }
    const auto withMarks = capture(slide, effectView, false);
    glm::mat4 markView(0.0f);
    markView[0][0] = markView[2][1] = 1.0f / 15.0f;
    markView[3] = {-slide.position.x / 15.0f, -slide.position.z / 15.0f, 0.0f, 1.0f};
    const std::array<float, 4> background{1, 1, 1, 1};
    const auto testMarkDepth = [&](float depth) {
        glClearBufferfv(GL_COLOR, 0, background.data());
        glClearBufferfv(GL_DEPTH, 0, &depth);
        effects.renderMarks(markView);
        return readFrame();
    };
    const auto hiddenMarks = testMarkDepth(0.0f);
    const auto visibleMarks = testMarkDepth(1.0f);
    if (hiddenMarks == visibleMarks || !std::all_of(hiddenMarks.begin(), hiddenMarks.end(),
                                                  [](std::uint8_t channel) { return channel == 255; })) {
        throw std::runtime_error("Tire marks did not respect scene depth");
    }
    effects.clear();
    const auto withoutEffects = capture(slide, effectView, false);
    if (glGetError() != GL_NO_ERROR || withSmoke == withMarks || withMarks == withoutEffects) {
        throw std::runtime_error("Skid trail or smoke framebuffer check failed");
    }

    const CarState parked;
    CarState braking;
    drive(braking, asset, {0.0f, 0.0f, true}, fixedStep);
    const auto day = capture(parked, ChaseCamera{}, false);
    ChaseCamera fastCamera;
    fastCamera.updateSpeed(70.0f, 1.0f);
    const auto fast = capture(parked, fastCamera, false);
    const auto skyCorner = (static_cast<std::size_t>(height - 8) * width + 8) * 4;
    if (fast[skyCorner + 2] >= day[skyCorner + 2] - 12) {
        throw std::runtime_error("High-speed vignette framebuffer check failed");
    }
    const auto dayBrake = capture(braking, ChaseCamera{}, false);
    const auto night = capture(parked, ChaseCamera{}, true);
    const auto nightBrake = capture(braking, ChaseCamera{}, true);
    const auto redLightPixels = [&](const auto& dark, const auto& illuminated) {
        int pixels = 0;
        for (int y = height / 7; y < height * 3 / 5; ++y) {
            for (int x = width / 3; x < width * 2 / 3; ++x) {
                const auto i = (static_cast<std::size_t>(y) * width + x) * 4;
                const int red = illuminated[i];
                if (red >= dark[i] + 22 && red > 110 &&
                    red > illuminated[i + 1] * 1.5f && red > illuminated[i + 2] * 1.5f) {
                    ++pixels;
                }
            }
        }
        return pixels;
    };
    if (glGetError() != GL_NO_ERROR || redLightPixels(day, dayBrake) < 12 ||
        redLightPixels(day, night) < 12 || redLightPixels(night, nightBrake) < 12) {
        throw std::runtime_error("Rear running or brake lights did not illuminate in the correct modes");
    }

    CarAsset unlit = asset;
    unlit.headlights.fill(glm::vec3(1000.0f));
    renderer.render(unlit, parked, ChaseCamera{}, effects, width, height, true);
    const auto noHeadlightSpill = readFrame();
    int illuminatedRoad = 0, brakeSpill = 0;
    for (int x = width * 2 / 5; x < width * 3 / 5; ++x) {
        for (int y = height * 3 / 5; y < height * 3 / 4; ++y) {
            const auto i = (static_cast<std::size_t>(y) * width + x) * 4;
            illuminatedRoad += night[i] >= noHeadlightSpill[i] + 14;
        }
        for (int y = height / 14; y < height / 5; ++y) {
            const auto i = (static_cast<std::size_t>(y) * width + x) * 4;
            brakeSpill += nightBrake[i] >= night[i] + 14;
        }
    }
    if (illuminatedRoad < 70 || brakeSpill < 70) {
        throw std::runtime_error("Headlights or brake lights failed to illuminate the road");
    }

    SceneView highway;
    highway.course = Course::Autobahn;
    CampWorld highwayWorld(6083u, Course::Autobahn);
    highway.camp = &highwayWorld;
    const auto highwayChunk = highwayWorld.buildChunk({0, 0});
    const auto lamp = std::find_if(highwayChunk.props.begin(), highwayChunk.props.end(), [](const auto& prop) {
        return prop.kind == CampProp::Streetlight;
    });
    if (highwayChunk.structures.size() != 2 || highwayChunk.structures[0].indices.empty() ||
        highwayChunk.structures[1].indices.empty() || lamp == highwayChunk.props.end() ||
        highwayWorld.surface(highwayWorld.spawn()).surface != GroundSurface::Asphalt ||
        highwayWorld.surface({0, 0, 22}).height > highwayWorld.spawn().y - 1.9f) {
        throw std::runtime_error("Autobahn terrain, barriers, or streetlights were not generated");
    }
    for (const float barrier : {-autobahnGuardrailOffset, 0.0f, autobahnGuardrailOffset}) {
        const float direction = barrier < 0.0f ? -1.0f : 1.0f;
        glm::vec3 impact{0.0f, 0.0f, barrier + direction * 0.35f};
        glm::vec3 speed{75.0f, 0.0f, direction * 115.0f};
        highwayWorld.collide(impact, speed, 1.0f / 60.0f);
        if ((impact.z - barrier) * direction >= -0.9f || speed.z * direction > 0.0f || speed.x < 74.0f) {
            throw std::runtime_error("An Autobahn barrier let the car through");
        }
    }
    CampWorld streamedHighway = highwayWorld;
    glm::vec3 distantRoad{1300.0f, 0.0f, static_cast<float>(autobahnCenter(1300.0) + autobahnSpawnLane)};
    const auto terrainBefore = streamedHighway.surface(distantRoad);
    streamedHighway.rebase(distantRoad);
    const auto terrainAfter = streamedHighway.surface(distantRoad);
    if (terrainBefore.surface != GroundSurface::Asphalt || terrainAfter.surface != terrainBefore.surface ||
        std::abs(terrainAfter.height - terrainBefore.height) > 0.001f) {
        throw std::runtime_error("Autobahn terrain shifted across a world origin change");
    }
    CarState highwayCar;
    highwayCar.position = highwayWorld.spawn();
    placeOnCampSurface(highwayCar, asset, highwayWorld);
    renderer.render(asset, highwayCar, ChaseCamera{}, effects, width, height, true, highway);
    const auto litHighway = readFrame();
    renderer.render(unlit, highwayCar, ChaseCamera{}, effects, width, height, true, highway);
    const auto unlitHighway = readFrame();
    int litHighwayPixels = 0;
    for (std::size_t pixel = 0; pixel < litHighway.size(); pixel += 4) {
        if (litHighway[pixel] > unlitHighway[pixel] + 16) ++litHighwayPixels;
    }
    if (litHighwayPixels < 100 || glGetError() != GL_NO_ERROR) {
        throw std::runtime_error("Autobahn headlights did not illuminate the highway");
    }

    renderer.render(asset, parked, ChaseCamera{}, effects, width / 2, height / 2);
    renderer.render(asset, parked, ChaseCamera{}, effects, width, height);
    const int scanWidth = width / 2;
    const int scanHeight = height / 2;
    const int cropWidth = scanWidth / 2;
    const int cropHeight = scanHeight / 2;
    std::vector<std::uint8_t> cameraCrop(static_cast<std::size_t>(cropWidth) * cropHeight * 4);
    for (const bool scanNight : {false, true}) {
        for (const float pitch : {-0.29f, 0.19f, 0.68f}) {
            ChaseCamera scan;
            scan.pitch = pitch;
            for (int yaw = 0; yaw < 12; ++yaw) {
                scan.yaw = yaw * (6.28318531f / 12.0f);
                renderer.render(asset, slide, scan, effects, scanWidth, scanHeight, scanNight);
                glReadPixels(scanWidth / 4, scanHeight / 4, cropWidth, cropHeight, GL_RGBA,
                             GL_UNSIGNED_BYTE, cameraCrop.data());
                int blackPixels = 0;
                for (std::size_t i = 0; i < cameraCrop.size(); i += 4) {
                    blackPixels += cameraCrop[i] <= 2 && cameraCrop[i + 1] <= 2 && cameraCrop[i + 2] <= 2;
                }
                if (blackPixels > 16) {
                    throw std::runtime_error("Unexpected black pixels near the car during camera orbit");
                }
            }
        }
    }
    if (glGetError() != GL_NO_ERROR) {
        throw std::runtime_error("Lighting framebuffer resize or camera orbit check failed");
    }
    std::cout << "OpenGL " << glGetString(GL_VERSION) << '\n'
              << "Loaded " << asset.body.size() << " body primitives and " << asset.wheel.size()
              << " wheel primitives; verified camera orbit, suspension, speed effects, skid effects, and rear lights.\n";
}

void smokeTestGarage(const CarAsset& asset, TireEffects& effects)
{
    if (asset.gasolineExhaust.empty()) return; // Legacy exports have no exhaust markers.
    const bool gale = asset.model == CarModel::Gale;
    if (asset.gasolineExhaust.size() != (asset.model == CarModel::SlimRider ? 1u : 2u) ||
        asset.dieselExhaust.size() != (gale ? 2u : 1u) || (gale && asset.wheel.size() < 6)) {
        throw std::runtime_error("Missing authored exhaust sockets or Gale wheel components");
    }
    for (const auto option : {CarPart::HoodIntake, CarPart::Splitter, CarPart::Wing, CarPart::Diesel}) {
        if (std::none_of(asset.body.begin(), asset.body.end(), [&](const MeshPart& part) {
            return part.carPart == option;
        })) throw std::runtime_error("Missing authored garage option");
    }
    const auto bodyPaint = std::find_if(asset.body.begin(), asset.body.end(), [](const MeshPart& part) {
        return part.surface.paint;
    });
    if (bodyPaint != asset.body.end() && !asset.brakeCaliper.empty() &&
        std::none_of(asset.brakeCaliper.begin(), asset.brakeCaliper.end(), [&](const MeshPart& part) {
            return part.surface.paint && part.surface.color == bodyPaint->surface.color;
        })) throw std::runtime_error("Brake caliper paint does not match the body");

    CarState stock, intake;
    intake.setup.hoodIntake = true;
    stock.velocity.x = intake.velocity.x = 20.0f;
    for (CarState* variant : {&stock, &intake}) {
        for (auto& wheel : variant->wheels) wheel.angularSpeed = variant->velocity.x / asset.wheelRadius;
        for (int step = 0; step < 120; ++step) drive(*variant, asset, {0.55f}, fixedStep);
    }
    if (intake.velocity.x <= stock.velocity.x) throw std::runtime_error("Hood intake did not increase acceleration");

    CarState aero = stock;
    aero.setup.splitter = aero.setup.wing = true;
    for (int step = 0; step < 14400; ++step) {
        drive(stock, asset, {1.0f}, fixedStep);
        drive(aero, asset, {1.0f}, fixedStep);
    }
    if (aero.velocity.x >= stock.velocity.x - 1.0f || aero.suspension.heave >= stock.suspension.heave - 0.008f) {
        throw std::runtime_error("Aero kit did not reduce top speed and load the suspension");
    }

    CarState diesel;
    diesel.setup.engine = EngineChoice::Diesel;
    const DriveInput rev{1.0f, 0.0f, true};
    for (int step = 0; step < 20; ++step) {
        drive(diesel, asset, rev, fixedStep);
        effects.update(asset, diesel, fixedStep);
    }
    const float initialBoost = diesel.boost;
    if (diesel.soot <= 0.2f || effects.smokeCount() == 0 || initialBoost >= 0.4f) {
        throw std::runtime_error("Diesel failed to roll coal before the turbo spooled");
    }
    for (int step = 0; step < 220; ++step) drive(diesel, asset, rev, fixedStep);
    if (diesel.boost <= initialBoost + 0.35f) throw std::runtime_error("Diesel turbo failed to build boost under load");
    const float speed = diesel.turboSpeed;
    drive(diesel, asset, {}, fixedStep);
    if (diesel.turboSpeed >= speed || diesel.turboSpeed <= speed * 0.8f) {
        throw std::runtime_error("Diesel turbine failed to coast down");
    }

    effects.clear();
    CarState gasoline;
    gasoline.rpm = 4300.0f;
    shiftGear(gasoline, 1);
    for (int step = 0; step < 8; ++step) {
        drive(gasoline, asset, {1.0f}, fixedStep);
        effects.update(asset, gasoline, fixedStep);
    }
    if (effects.smokeCount() == 0) throw std::runtime_error("Gasoline shift failed to emit exhaust flame");
    effects.clear();
}

void smokeTestCruiser(const CarAsset& asset, Renderer& renderer, TireEffects& effects, GLFWwindow* window)
{
    const auto stockWing = std::find_if(asset.body.begin(), asset.body.end(), [](const MeshPart& part) {
        return part.carPart == CarPart::StockWing;
    });
    const CarSetup stock{};
    CarSetup upgraded;
    upgraded.wing = true;
    if (stockWing == asset.body.end() || !stock.shows(CarPart::StockWing) || stock.shows(CarPart::Wing) ||
        upgraded.shows(CarPart::StockWing) || !upgraded.shows(CarPart::Wing)) {
        throw std::runtime_error("Stock and upgraded wing visibility check failed");
    }

    CarState car;
    for (int step = 0; step < 60; ++step) drive(car, asset, {0.2f}, fixedStep);
    if (car.rearDriveFraction != 0.0f || car.velocity.x <= 0.0f) {
        throw std::runtime_error("Slim Cruiser failed to drive the front axle at part throttle");
    }
    for (int step = 0; step < 60; ++step) drive(car, asset, {1.0f}, fixedStep);
    if (car.rearDriveFraction < 0.40f || car.rearDriveFraction >= 0.50f || car.boost <= 0.0f) {
        throw std::runtime_error("Slim Cruiser failed to engage front-biased AWD or build gasoline boost");
    }
    for (int step = 0; step < 60; ++step) drive(car, asset, {}, fixedStep);
    if (car.rearDriveFraction != 0.0f) throw std::runtime_error("Slim Cruiser failed to disengage the rear axle");

    const auto& base = engineSpec(asset.model);
    const auto& swap = engineSpec(asset.model, EngineChoice::Joeltech);
    if (peakHorsepower(swap) <= peakHorsepower(base) || swap.torqueCurve.back().rpm <= base.torqueCurve.back().rpm) {
        throw std::runtime_error("Slim Cruiser inline-five upgrade failed its power and redline checks");
    }
    car.setup.engine = EngineChoice::Joeltech;
    renderer.render(asset, car, ChaseCamera{}, effects, 320, 240, false);
    glfwSwapBuffers(window);
}

void smokeTestGale(const CarAsset& asset, Renderer& renderer, TireEffects& effects, GLFWwindow* window)
{
    // Equal axle loads isolate the torque split from the weight-dependent tire response.
    CarAsset centered;
    centered.model = asset.model;
    centered.wheelRadius = asset.wheelRadius;
    centered.hubs = asset.hubs;
    const float halfWheelbase = (asset.hubs[0].x - asset.hubs[2].x) * 0.5f;
    for (auto& hub : centered.hubs) {
        hub.x = std::copysign(halfWheelbase, hub.x);
    }
    CarState torqueCheck;
    drive(torqueCheck, centered, {1.0f}, fixedStep);
    const float frontSpin = torqueCheck.wheels[0].angularSpeed;
    const float rearSpin = torqueCheck.wheels[2].angularSpeed;
    if (frontSpin <= 0.0f || std::abs(frontSpin / (frontSpin + rearSpin) - 0.30f) > 0.01f) {
        throw std::runtime_error("Gale AWD torque split check failed");
    }
    CarState car;
    for (int step = 0; step < 1440; ++step) {
        drive(car, asset, {1.0f}, fixedStep);
    }
    if (car.gear < 2 || car.velocity.x < 30.0f || std::abs(car.position.z) > 0.05f) {
        throw std::runtime_error("Gale acceleration or automatic upshift check failed");
    }
    int width = 0;
    int height = 0;
    glfwGetFramebufferSize(window, &width, &height);
    renderer.render(asset, car, ChaseCamera{}, effects, width, height);
    if (glGetError() != GL_NO_ERROR) {
        throw std::runtime_error("Gale framebuffer check failed");
    }
    std::cout << "Loaded Gale with " << asset.body.size() << " body primitives and "
              << asset.wheel.size() << " wheel primitives. AWD and automatic upshift verified.\n";
}

void smokeTestLaunchControls(const CarAsset& asset, EngineChoice choice = EngineChoice::Stock, bool track = false)
{
    CarState car;
    car.setup.engine = choice;
    if (track) cycleDriveMode(asset.model, car);
    const auto& engine = engineSpec(asset.model, choice);
    const DriveInput staging{1.0f, 0.0f, false, false, false, true};
    const int stagingSteps = choice == EngineChoice::Diesel ? 120 : 480;
    for (int i = 0; i < stagingSteps; ++i) drive(car, asset, staging, fixedStep);
    const float stagedRpm = car.rpm;
    const float redline = engine.torqueCurve.back().rpm;
    if (!car.launchStaged || !car.clutchDisengaged || !car.brakeLights || car.rpm < 2450.0f ||
        car.rpm > redline * 0.78f ||
        glm::length(car.position) > 0.10f) {
        throw std::runtime_error("Launch control failed to hold the car and build revs");
    }
    CarState ordinary;
    ordinary.setup.engine = choice;
    ordinary.driveModeIndex = car.driveModeIndex;
    for (int i = 0; i < 36; ++i) {
        drive(car, asset, {1.0f}, fixedStep);
        drive(ordinary, asset, {1.0f}, fixedStep);
        if (i < 3 && std::abs(car.rpm - stagedRpm) > stagedRpm * 0.03f) {
            throw std::runtime_error("Engine RPM jumped when launch control released");
        }
        if (choice == EngineChoice::Joeltech && car.rpm >= engine.upshiftRpm) {
            throw std::runtime_error("Joeltech I5 reached the limiter during launch");
        }
        if (i == 23 && choice == EngineChoice::Stock && asset.model == CarModel::Gale && car.rpm > stagedRpm - 700.0f) {
            throw std::runtime_error("Gale launch clutch took too long to bring RPM down");
        }
    }
    const float minimumGain = isTurbine(asset.model, choice) ? 0.22f : 0.48f;
    if (car.launchStaged || car.clutchDisengaged || car.velocity.x < ordinary.velocity.x + minimumGain) {
        throw std::runtime_error("Staged launch failed to accelerate harder than a normal start: " +
                                 std::to_string(car.velocity.x) + " vs " + std::to_string(ordinary.velocity.x) + " m/s");
    }
    const DriveInput clutch{1.0f, 0.0f, false, false, true};
    for (int i = 0; i < 60; ++i) drive(car, asset, clutch, fixedStep);
    if (!car.clutchDisengaged || car.rpm < 3000.0f) {
        throw std::runtime_error("Disengaging the clutch failed to free-rev while moving");
    }
}

void smokeTestTrackShifts(const CarAsset& asset, EngineChoice choice)
{
    CarState car;
    car.setup.engine = choice;
    cycleDriveMode(asset.model, car);
    // Seed wheelspin with enough road speed to expose an RPM-only upshift.
    car.velocity.x = 11.0f;
    car.rpm = engineSpec(asset.model, choice).torqueCurve.back().rpm;
    for (auto& wheel : car.wheels) wheel.angularSpeed = 60.0f / asset.wheelRadius;
    drive(car, asset, {1.0f}, fixedStep);
    if (car.gear != 1) throw std::runtime_error("Track mode upshifted on wheelspin");
    for (auto& wheel : car.wheels) wheel.angularSpeed = car.velocity.x / asset.wheelRadius;
    for (int i = 0; i < 1200; ++i) {
        const int gear = car.gear;
        drive(car, asset, {1.0f}, fixedStep);
        if (car.gear < gear) throw std::runtime_error("Track mode hunted between gears under acceleration");
    }
    if (car.gear < 2) throw std::runtime_error("Track mode did not upshift as road speed increased");
}

void smokeTestDriveModes(const CarAsset& asset)
{
    using Mode = DriveMode;
    const auto model = asset.model;
    const auto modes = model == CarModel::Maelstrom ? std::vector{Mode::Street, Mode::TrackAggressive, Mode::Track, Mode::Off, Mode::EV}
        : model == CarModel::Gale ? std::vector{Mode::Comfort, Mode::Track, Mode::Off}
        : std::vector{Mode::Street, Mode::Track, Mode::Derelict};
    CarState selected;
    for (const auto mode : modes) {
        if (driveMode(model, selected) != mode) throw std::runtime_error("Drive mode cycle order is incorrect");
        cycleDriveMode(model, selected);
    }
    if (driveMode(model, selected) != modes.front()) throw std::runtime_error("Drive mode cycle did not wrap");

    CarState street;
    street.position.z = 18.0f;
    street.velocity.x = 28.0f;
    for (auto& wheel : street.wheels) wheel.angularSpeed = street.velocity.x / asset.wheelRadius;
    CarState track = street;
    do { cycleDriveMode(model, track); } while (driveMode(model, track) != Mode::Track);
    CarState off = track;
    cycleDriveMode(model, off);
    for (int i = 0; i < 36; ++i) {
        for (auto* state : {&street, &track, &off}) {
            drive(*state, asset, {0.0f, 0.0f, true}, fixedStep, nullptr, Course::DustlineOval);
        }
    }
    if (street.wheels[0].angularSpeed * asset.wheelRadius < 0.75f * street.velocity.x ||
        track.wheels[0].angularSpeed * asset.wheelRadius < 0.75f * track.velocity.x ||
        off.wheels[0].angularSpeed * asset.wheelRadius > 0.5f * off.velocity.x) {
        throw std::runtime_error("ABS did not prevent front wheel lock in the assisted modes");
    }

    street = {};
    street.velocity = {18.0f, 0.0f, 2.0f};
    street.yawRate = 1.3f;
    for (auto& wheel : street.wheels) wheel.angularSpeed = street.velocity.x / asset.wheelRadius;
    CarState trackSlide = street;
    trackSlide.driveModeIndex = track.driveModeIndex;
    for (int i = 0; i < 18; ++i) {
        drive(street, asset, {}, fixedStep);
        drive(trackSlide, asset, {}, fixedStep);
    }
    if (std::abs(street.yawRate) >= std::abs(trackSlide.yawRate) - 0.025f) {
        throw std::runtime_error("Stability control did not help arrest a slide");
    }

    if (model == CarModel::SlimRider) {
        CarState assistedStart;
        assistedStart.position.z = 18.0f;
        CarState trackStart = assistedStart;
        cycleDriveMode(model, trackStart);
        for (int i = 0; i < 30; ++i) {
            drive(assistedStart, asset, {1.0f}, fixedStep, nullptr, Course::DustlineOval);
            drive(trackStart, asset, {1.0f}, fixedStep, nullptr, Course::DustlineOval);
        }
        const auto excessSpin = [&](const CarState& car) {
            return car.wheels[2].angularSpeed * asset.wheelRadius - car.velocity.x;
        };
        if (excessSpin(trackStart) < excessSpin(assistedStart) + 3.0f) {
            throw std::runtime_error("Traction control did not limit wheelspin on a loose surface");
        }
    }
}

void smokeTestMaelstrom(const CarAsset& asset, Renderer& renderer, TireEffects& effects)
{
    for (bool zone : {false,true}) {
        CarState parked;
        const auto camera = chaseView({},parked,asset.model,nullptr,zone);
        if (std::abs(camera.eye.z) > .001f || std::abs(camera.target.z) > .001f)
            throw std::runtime_error("Maelstrom chase camera is off center");
    }
    if (asset.gasolineExhaust.empty() || asset.gasolineExhaust.front().direction.y < 0.25f ||
        asset.wheel.size() < 6 || std::lround(peakHorsepower(engineSpec(asset.model))) != 2009 ||
        std::lround(peakHorsepower(engineSpec(asset.model, EngineChoice::MorrisMinor))) != 67) {
        throw std::runtime_error("Maelstrom export or rated power is incorrect");
    }
    const float weight = carSpec(asset.model).mass * 9.81f;
    const auto wheelLoad = [](const CarState& car) {
        float load = 0.0f;
        for (const auto& wheel : car.wheels) load += wheel.load;
        return load;
    };
    CarState idle;
    drive(idle, asset, {}, fixedStep);
    CarState open;
    const DriveInput clutch{1.0f, 0.0f, false, false, true};
    for (int i = 0; i < 120; ++i) drive(open, asset, clutch, fixedStep);
    if (open.turbineSpool < 0.40f || open.turbineSpool > 0.52f) {
        throw std::runtime_error("Maelstrom did not spool up progressively");
    }
    for (int i = 120; i < 960; ++i) drive(open, asset, clutch, fixedStep);
    if (open.turbineCoupling > 0.01f || open.electricHorsepower != 0.0f || open.turbineSpool < 0.99f ||
        open.velocity.x < 2.0f || open.velocity.x > 8.5f || wheelLoad(open) < 1.5f * weight) {
        throw std::runtime_error("Free-spooling turbine failed to produce downforce and residual thrust");
    }
    CarState coasting = open;
    for (int i = 0; i < 120; ++i) drive(coasting, asset, {}, fixedStep);
    if (coasting.turbineSpool < 0.69f || coasting.turbineSpool > 0.82f) {
        throw std::runtime_error("Maelstrom did not retain turbine speed on lift");
    }
    CarState braking = open;
    braking.velocity.x = 24.0f;
    for (auto& wheel : braking.wheels) wheel.angularSpeed = braking.velocity.x / asset.wheelRadius;
    for (int i = 0; i < 90; ++i) drive(braking, asset, {1.0f, 0.0f, true, false, true}, fixedStep);
    if (braking.velocity.x >= 20.0f || braking.turbineSpool < 0.99f || wheelLoad(braking) < 1.5f * weight) {
        throw std::runtime_error("Maelstrom failed to maintain jet downforce under braking");
    }
    CarState engaged = open;
    drive(engaged, asset, {1.0f}, fixedStep);
    if (engaged.turbineCoupling <= open.turbineCoupling || engaged.turbineCoupling > 0.20f) {
        throw std::runtime_error("Power turbine engagement changed exhaust length abruptly");
    }
    const float launchPower = engaged.electricHorsepower;
    for (int i = 1; i < 90; ++i) drive(engaged, asset, {1.0f}, fixedStep);
    if (engaged.turbineCoupling < 0.99f || engaged.velocity.x < open.velocity.x + 7.0f ||
        engaged.wheels[0].angularSpeed * asset.wheelRadius <= engaged.velocity.x ||
        engaged.wheels[2].angularSpeed * asset.wheelRadius <= engaged.velocity.x) {
        throw std::runtime_error("Engaged Maelstrom failed to drive both axles");
    }
    if (engaged.electricHorsepower <= launchPower || engaged.electricHorsepower >= 2.0f * maelstromMotorHp) {
        throw std::runtime_error("Electric power did not rise with wheel speed");
    }
    CarState highSpeed = engaged;
    for (int i = 0; i < 720; ++i) drive(highSpeed, asset, {1.0f}, fixedStep);
    if (std::abs(highSpeed.electricHorsepower - 2.0f * maelstromMotorHp) > 0.1f) {
        throw std::runtime_error("Electric power did not level off at the motors' rated output");
    }
    for (std::size_t i = 0; i < highSpeed.wheels.size(); ++i) {
        const auto& hub = asset.hubs[i];
        const auto& body = highSpeed.suspension;
        const float compression = -body.heave - body.pitch * hub.x + body.roll * hub.z;
        if (compression > 0.046f) throw std::runtime_error("Maelstrom suspension passed its bump stops at speed");
    }

    CarState aggressive;
    cycleDriveMode(asset.model, aggressive);
    aggressive.velocity.x = 45.0f;
    for (auto& wheel : aggressive.wheels) wheel.angularSpeed = aggressive.velocity.x / asset.wheelRadius;
    CarState track = aggressive;
    cycleDriveMode(asset.model, track);
    CarState fullThrottle = aggressive;
    for (int i = 0; i < 120; ++i) {
        const DriveInput braking = i < 60 ? DriveInput{0.0f, 0.0f, true} : DriveInput{-1.0f};
        drive(aggressive, asset, braking, fixedStep);
        drive(track, asset, braking, fixedStep);
        drive(fullThrottle, asset, {1.0f}, fixedStep);
        if (aggressive.turbineSpool > fullThrottle.turbineSpool + 0.0001f) {
            throw std::runtime_error("Brake-induced turbine spool exceeded the full-throttle rate");
        }
    }
    if (aggressive.turbineSpool < 0.44f || track.turbineSpool > 0.01f || wheelLoad(aggressive) < wheelLoad(track) * 1.07f) {
        throw std::runtime_error("Only Track (Aggressive) should spool the turbine for downforce under braking");
    }
    CarState ev = aggressive;
    while (driveMode(asset.model, ev) != DriveMode::EV) cycleDriveMode(asset.model, ev);
    for (int i = 0; i < 120; ++i) drive(ev, asset, {1.0f}, fixedStep);
    if (ev.turbineSpool != 0.0f || ev.rpm != 0.0f || ev.electricHorsepower < 200.0f || ev.velocity.x <= aggressive.velocity.x) {
        throw std::runtime_error("EV mode did not shut off the turbine and maintain electric drive");
    }

    CarState launch;
    const DriveInput staged{1.0f, 0.0f, false, false, false, true};
    for (int i = 0; i < 960; ++i) drive(launch, asset, staged, fixedStep);
    for (int i = 0; i < 120; ++i) effects.update(asset, launch, fixedStep);
    if (effects.smokeCount() == 0) throw std::runtime_error("Full turbine spool produced no exhaust vapor");
    effects.clear();
    CarState normalLaunch = launch;
    normalLaunch.clutchDisengaged = false;
    for (int i = 0; i < 18; ++i) {
        drive(launch, asset, {1.0f}, fixedStep);
        drive(normalLaunch, asset, {1.0f}, fixedStep);
    }
    if (launch.turbineEngagements != 1 || launch.velocity.x < normalLaunch.velocity.x + 0.15f) {
        throw std::runtime_error("High-spool launch did not engage with a torque surge");
    }

    // Freeze the chassis and compare the exhaust at idle, at full spool, and with the engine swap.
    CarState preview;
    ChaseCamera camera;
    camera.yaw = 0.65f;
    constexpr int width = 480, height = 270;
    const auto frame = [&](const CarState& state) {
        std::vector<unsigned char> rgba(width * height * 4);
        renderer.render(asset, state, camera, effects, width, height, true);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        return rgba;
    };
    preview.turbineSpool = 1.0f;
    preview.turbineCoupling = 0.0f;
    const auto longPlume = frame(preview);
    preview.turbineCoupling = 1.0f;
    const auto shortPlume = frame(preview);
    preview.turbineSpool = 0.0f;
    const auto idlePlume = frame(preview);
    CarState swapped;
    swapped.setup.engine = EngineChoice::MorrisMinor;
    const auto noPlume = frame(swapped);
    const auto changedPixels = [&](const auto& pixels) {
        int changed = 0;
        for (std::size_t i = 0; i < pixels.size(); i += 4) {
            const int difference = std::abs(pixels[i] - noPlume[i]) +
                                   std::abs(pixels[i + 1] - noPlume[i + 1]) +
                                   std::abs(pixels[i + 2] - noPlume[i + 2]);
            if (difference > 20) ++changed;
        }
        return changed;
    };
    const int longPixels = changedPixels(longPlume), shortPixels = changedPixels(shortPlume);
    if (changedPixels(idlePlume) == 0 || shortPixels <= 10 || longPixels < shortPixels * 2) {
        throw std::runtime_error("Maelstrom exhaust plume did not render at all spool levels");
    }
    for (int i = 0; i < 480; ++i) drive(swapped, asset, {1.0f}, fixedStep);
    if (swapped.turbineSpool != 0.0f || swapped.velocity.x < 4.0f || swapped.velocity.x > engaged.velocity.x + 4.0f) {
        throw std::runtime_error("Morris Minor swap failed to drive as a piston engine");
    }
}

void smokeTestCampTrees(const CampWorld& camp)
{
    const auto full = camp.buildChunk({0, 1});
    const auto coarse = camp.buildChunk({0, 1}, 4);
    std::size_t trees = 0;
    for (const auto& tree : coarse.props) {
        if (tree.kind != CampProp::Tree) continue;
        ++trees;
        const auto sameTree = [&](const CampPlacement& other) {
            return other.kind == CampProp::Tree && other.center.x == tree.center.x && other.center.z == tree.center.z &&
                   other.size == tree.size && other.treeVariant == tree.treeVariant && other.rotation == tree.rotation;
        };
        if (tree.treeVariant >= campTreeVariantCount || std::none_of(full.props.begin(), full.props.end(), sameTree)) {
            throw std::runtime_error("Camp tree identity changed across terrain detail levels");
        }
    }
    if (full.props.size() < 260 || trees == 0 || trees >= full.props.size() / 3) {
        throw std::runtime_error("Camp forest density or distance thinning is out of range");
    }

    const auto detailed = buildCampTrees(0);
    const auto simple = buildCampTrees(1);
    for (std::size_t variant = 0; variant < detailed.size(); ++variant) {
        const auto& levels = detailed[variant];
        if (!simple[variant][0].foliage.vertices.empty() ||
            levels[0].foliage.indices.size() < 10 * levels[1].foliage.indices.size() ||
            levels[1].foliage.indices.size() <= levels[2].foliage.indices.size() ||
            levels[0].foliage.alphaCutoff >= 0.0f) {
            throw std::runtime_error("Camp tree meshes did not simplify by detail level");
        }
        const auto crownTop = [](const MeshPart& foliage) {
            float top = 0.0f;
            for (const auto& vertex : foliage.vertices) top = std::max(top, vertex.position.y);
            return top;
        };
        for (std::size_t lod = 1; lod < levels.size(); ++lod) {
            const auto& a = levels[lod].foliage;
            const auto& b = simple[variant][lod].foliage;
            if (a.vertices.empty() || a.vertices.size() != b.vertices.size() || a.indices != b.indices ||
                a.alphaCutoff <= 0.0f || std::abs(crownTop(a) - crownTop(levels[0].foliage)) > 0.075f ||
                !std::equal(a.vertices.begin(), a.vertices.end(), b.vertices.begin(),
                            [](const auto& x, const auto& y) { return x.position == y.position && x.uv == y.uv; })) {
                throw std::runtime_error("Camp canopy shapes changed between desktop and web trees");
            }
        }
    }
}

void smokeTestCamp(const CarAsset& asset, Renderer& renderer, TireEffects& effects, GLFWwindow* window)
{
    CampWorld camp;
    smokeTestCampTrees(camp);
    {
        CampWorld grass;
        const CampTile grassTile{0, 1};
        const auto plants = grass.buildGrass(grassTile, 23, GrassBand::Near);
        const auto repeat = grass.buildGrass(grassTile, 23, GrassBand::Near);
        const auto middle = grass.buildGrass(grassTile, 23, GrassBand::Middle);
        const auto farPlants = grass.buildGrass(grassTile, 23, GrassBand::Far);
        if (farPlants.empty() || farPlants.size() >= middle.size() || middle.size() >= plants.size() ||
            repeat.size() != plants.size() || repeat.front().root != plants.front().root) {
            throw std::runtime_error("Camp grass did not regenerate from the world seed");
        }
        const auto distant = grass.buildGrass(grassTile, 23, GrassBand::Far, true);
        const auto horizon = grass.buildGrass(grassTile, 23, GrassBand::Horizon, true);
        if (distant.size() + horizon.size() != farPlants.size()) {
            throw std::runtime_error("The horizon grass band duplicated or dropped plants");
        }
        const glm::vec3 plant = plants.front().root + glm::vec3(0.0f, 0.0f, campGrassTileSize);
        const glm::dvec2 point{plant.x, plant.z};
        if (grass.surface(plant).surface != GroundSurface::Dirt ||
            grass.surface(grass.spawn()).surface != GroundSurface::Asphalt) {
            throw std::runtime_error("Camp tire surfaces did not follow the road and grass");
        }
        CarState trampler;
        const auto& tire = asset.hubs[0];
        trampler.position = plant - glm::vec3(tire.x + 0.45f, 0.0f, tire.z);
        grass.trampleGrass(asset, trampler, fixedStep);
        trampler.position.x += 0.9f;
        grass.trampleGrass(asset, trampler, fixedStep);
        const auto pressed = grass.grassTrack(point);
        if (pressed.flattened < 0.85f || pressed.direction.x < 0.95f) {
            throw std::runtime_error("A swept tire failed to flatten grass in its direction of travel");
        }
        trampler.position.x += 4.0f;
        grass.trampleGrass(asset, trampler, fixedStep);
        glm::vec3 far{1025.0f, 0.0f, 0.0f};
        trampler.position -= grass.rebase(far);
        grass.trampleGrass(asset, trampler, 5.0f);
        const float recovering = grass.grassTrack(point).flattened;
        grass.trampleGrass(asset, trampler, 5.0f);
        if (recovering < 0.1f || recovering >= pressed.flattened || grass.grassTrack(point).flattened != 0.0f) {
            throw std::runtime_error("Camp grass failed to recover across a world origin shift");
        }
    }
    const auto first = camp.buildChunk({0, 0});
    const auto next = camp.buildChunk({1, 0});
    const auto streetlight = std::find_if(first.props.begin(), first.props.end(), [](const auto& prop) {
        return prop.kind == CampProp::Streetlight;
    });
    if (streetlight == first.props.end()) throw std::runtime_error("Camp entrance streetlight was not generated");
    const glm::vec3 pole = camp.localOrigin(first.origin) + streetlight->center;
    const glm::vec3 arm{std::sin(streetlight->rotation), 0.0f, std::cos(streetlight->rotation)};
    if (camp.surface(pole).surface == GroundSurface::Asphalt ||
        camp.surface(pole + arm * campStreetlightArm).surface != GroundSurface::Asphalt) {
        throw std::runtime_error("Camp streetlight does not extend over the road from the shoulder");
    }
    glm::vec3 lampImpact = pole - arm * 0.25f;
    glm::vec3 lampVelocity = arm * 6.0f;
    camp.collide(lampImpact, lampVelocity);
    if (glm::dot(pole - lampImpact, arm) <= 1.0f || glm::dot(lampVelocity, arm) > 0.0f) {
        throw std::runtime_error("Camp streetlight pole did not stop a collision");
    }
    const auto position = [&](const CampChunk& chunk, const Vertex& vertex) {
        return camp.localOrigin(chunk.origin) + vertex.position;
    };
    if (first.surfaces[1].indices.empty() || first.surfaces[2].indices.empty()) {
        throw std::runtime_error("Camp road or gravel pullout was not generated");
    }
    const auto& firstTerrain = first.surfaces[0].vertices;
    const auto& nextTerrain = next.surfaces[0].vertices;
    const std::size_t row = firstTerrain.size() / 33;
    for (std::size_t i = 0; i < row; ++i) {
        if (glm::length(position(first, firstTerrain[32 * row + i]) - position(next, nextTerrain[i])) > 0.001f) {
            throw std::runtime_error("Camp terrain seam did not match");
        }
    }
    const auto detailed = camp.buildChunk({0, 1});
    const auto distant = camp.buildChunk({1, 1}, 4);
    const auto& distantMesh = distant.surfaces[0];
    if (distantMesh.indices.size() >= detailed.surfaces[0].indices.size() / 4) {
        throw std::runtime_error("Distant terrain did not reduce mesh detail");
    }
    for (const auto& vertex : detailed.surfaces[0].vertices) {
        if (vertex.position.x != static_cast<float>(campTerrainTileSize)) continue;
        const auto seam = position(detailed, vertex);
        if (std::none_of(distantMesh.vertices.begin(), distantMesh.vertices.end(), [&](const Vertex& other) {
            return glm::length(seam - position(distant, other)) < 0.001f;
        })) throw std::runtime_error("Distant terrain did not match the full-detail seam");
    }
    for (std::size_t i = 0; i < 3; ++i) {
        const auto& mesh = first.surfaces[i];
        for (std::size_t j = 0; j + 2 < mesh.indices.size(); j += 21) {
            const glm::vec3 point = (position(first, mesh.vertices[mesh.indices[j]]) +
                position(first, mesh.vertices[mesh.indices[j + 1]]) + position(first, mesh.vertices[mesh.indices[j + 2]])) / 3.0f;
            if (std::abs(camp.surface(point).height - point.y) > 0.001f) {
                throw std::runtime_error("Camp wheel contact did not match the rendered terrain");
            }
        }
    }
    const auto shelter = std::find_if(first.props.begin(), first.props.end(), [](const auto& prop) {
        return prop.kind == CampProp::Shelter;
    });
    if (shelter == first.props.end()) throw std::runtime_error("Camp shelter was not generated");
    glm::vec3 obstacle = camp.localOrigin(first.origin) + shelter->center;
    glm::vec3 impact = obstacle + glm::vec3(shelter->size.x * 0.5f + 0.2f, 0.0f, 0.0f);
    glm::vec3 velocity{-10.0f, 0.0f, 0.0f};
    camp.collide(impact, velocity);
    if (impact.x < obstacle.x + shelter->size.x * 0.5f + 0.8f || velocity.x < 0.0f) {
        throw std::runtime_error("Camp shelter collision did not stop the car");
    }

    CarState car;
    car.position = camp.spawn();
    car.heading = camp.spawnHeading();
    placeOnCampSurface(car, asset, camp);
    for (int step = 0; step < 240; ++step) drive(car, asset, {1.0f}, fixedStep, &camp);
    if (car.position.x < 4.0f || !std::isfinite(car.groundSlope.x) ||
        std::abs(car.position.y - camp.surface(car.position).height) > 0.6f) {
        throw std::runtime_error("Camp driving did not follow the terrain");
    }

    CarState banked;
    bool foundBank = false, foundUneven = false;
    for (int x = 15; x < 105; x += 7) {
        for (int z = -42; z < 43; z += 5) {
            CarState slope;
            slope.position = {static_cast<float>(x), 0.0f, static_cast<float>(z)};
            slope.heading = 0.7f;
            placeOnCampSurface(slope, asset, camp);
            if (std::abs(slope.groundSlope.x) < 0.12f || std::abs(slope.groundSlope.y) < 0.22f) continue;
            const auto frame = campGroundFrame(slope);
            for (std::size_t i = 0; i < slope.wheels.size(); ++i) {
                const auto& hub = asset.hubs[i];
                const float travel = slope.wheels[i].groundTravel;
                if (std::abs(travel) >= asset.wheelRadius - 0.001f) continue;
                const auto contact = slope.position + frame * glm::vec3(hub.x, travel, hub.z);
                if (std::abs(contact.y - camp.surface(contact).height) > 0.016f) {
                    throw std::runtime_error("Camp wheel lost contact on a banked slope");
                }
                foundUneven |= std::abs(travel) > 0.035f;
            }
            if (!foundBank) banked = slope;
            foundBank = true;
        }
    }
    if (!foundBank || !foundUneven) throw std::runtime_error("Camp slope check did not exercise suspension travel");

    CarState hill;
    hill.position = camp.spawn();
    for (int i = 0; i < 12; ++i) {
        hill.heading = camp.spawnHeading() + i * 0.523599f;
        placeOnCampSurface(hill, asset, camp);
        if (hill.groundSlope.x < -0.10f) break;
    }
    if (hill.groundSlope.x >= -0.10f) throw std::runtime_error("Reverse test did not find an uphill grade");
    const auto downslope = forward(hill.heading);
    hill.gear = -1;
    hill.velocity = downslope;
    for (auto& wheel : hill.wheels) wheel.angularSpeed = 1.0f / asset.wheelRadius;
    for (int step = 0; step < 120; ++step) {
        drive(hill, asset, {-0.5f}, fixedStep, &camp);
        if (hill.brakeLights || hill.gear != -1) throw std::runtime_error("Reverse reapplied the brakes during uphill rollback");
    }
    if (glm::dot(hill.velocity, downslope) >= -0.5f) throw std::runtime_error("Reverse failed to climb the hill after rollback");

    SceneView scene;
    scene.course = Course::DerelictCamp;
    scene.camp = &camp;
    int width = 0, height = 0;
    glfwGetFramebufferSize(window, &width, &height);
    for (int frame = 0; frame < 8; ++frame) {
        renderer.render(asset, car, ChaseCamera{}, effects, width / 2, height / 2, true, scene);
    }
    std::array<unsigned char, 4> night{}, day{};
    glReadPixels(width / 8, height / 8, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, night.data());
    renderer.render(asset, car, ChaseCamera{}, effects, width, height, false, scene);
    glReadPixels(width / 4, height / 4, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, day.data());
    if (night == day || night[2] < 30 || glGetError() != GL_NO_ERROR) {
        throw std::runtime_error("Camp lighting or fog framebuffer check failed");
    }

    banked.steering = 0.35f;
    renderer.render(asset, banked, ChaseCamera{}, effects, width / 2, height / 2, false, scene);
    car.position = {10993.25f, 0.0f, -1322.25f};
    const auto tile = camp.tileAt(car.position);
    const float before = camp.surface(car.position).height;
    camp.rebase(car.position);
    if (tile != camp.tileAt(car.position) || std::abs(camp.surface(car.position).height - before) > 0.001f) {
        throw std::runtime_error("Camp streaming origin changed the terrain");
    }
    placeOnCampSurface(car, asset, camp);
    renderer.render(asset, car, ChaseCamera{}, effects, width / 2, height / 2, true, scene);
    if (glGetError() != GL_NO_ERROR) throw std::runtime_error("Camp streaming render failed after a long-distance drive");

    std::optional<CampWorld> encounterWorld;
    int encounters = 0;
    for (std::uint32_t seed = 0; seed < 128; ++seed) {
        CampWorld candidate(seed);
        if (candidate.slimEncounter(candidate.spawn(), 0.0)) {
            ++encounters;
            if (!encounterWorld) encounterWorld = candidate;
        }
    }
    if (encounters < 4 || encounters > 25) throw std::runtime_error("Slim encounter frequency changed");
    auto& world = *encounterWorld;
    const auto start = world.slimEncounter(world.spawn(), 0.0);
    const auto nextStep = world.slimEncounter(world.spawn(), 1.0);
    const CampWorld highway(world.seed(), Course::Autobahn);
    if (!nextStep || glm::length(nextStep->position - start->position) < 0.5f ||
        std::abs(nextStep->position.y - world.surface(nextStep->position).height - 0.02f) > 0.002f ||
        highway.slimEncounter(highway.spawn(), 0.0)) {
        throw std::runtime_error("Slim did not wander on the camp terrain");
    }
    CampWorld shiftedWorld = world;
    glm::vec3 remote{4096.0f, 0.0f, -1024.0f};
    shiftedWorld.rebase(remote);
    const auto shiftedSlim = shiftedWorld.slimEncounter(shiftedWorld.spawn(), 0.0);
    if (!shiftedSlim || glm::length(shiftedSlim->position + glm::vec3(4096, 0, -1024) - start->position) > 0.001f) {
        throw std::runtime_error("Slim changed patrol after rebasing the world");
    }
    scene.camp = &world;
    car.position = start->position - glm::vec3(6.0f, 0.0f, 0.0f);
    car.heading = 0.0f;
    placeOnCampSurface(car, asset, world);
    renderer.render(asset, car, ChaseCamera{}, effects, width / 2, height / 2, true, scene);
    scene.campSeconds = 0.7;
    renderer.render(asset, car, ChaseCamera{}, effects, width / 2, height / 2, true, scene);
    if (glGetError() != GL_NO_ERROR) throw std::runtime_error("Slim walk failed to render");
    std::cout << "Camp terrain, wheel contact, collisions, fog, streaming, and Slim encounter verified.\n";
}

using Window = std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)>;

#ifdef RACING_DXR
void smokeTestPathTracing(const CarAsset& asset, const std::filesystem::path& assets)
{
    Renderer renderer(asset, assets);
    TireEffects effects;
    CampWorld camp;
    CampWorld highwayWorld(6083u, Course::Autobahn);
    CarState car;
    ChaseCamera camera;
    GraphicsSettings settings;
    settings.bloom = false;

    const auto draw = [&](const SceneView& scene, bool night, int width, int height) {
        renderer.setGraphics(settings);
        renderer.render(asset, car, camera, effects, width, height, night, scene);
        if (renderer.pathTracingActive() != settings.pathTracing || glGetError() != GL_NO_ERROR) {
            throw std::runtime_error("The requested path tracing mode failed to render");
        }
    };
    const auto capture = [&](const SceneView& scene, bool night) {
        constexpr int width = 640, height = 360;
        draw(scene, night, width, height);
        std::vector<unsigned char> pixels(4 * width * height);
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        return pixels;
    };

    for (const auto course : {Course::TestGrid, Course::DustlineOval, Course::DerelictCamp, Course::Autobahn}) {
        SceneView scene;
        scene.course = course;
        car = {};
        if (course == Course::DerelictCamp) {
            scene.camp = &camp;
            car.position = camp.spawn();
            car.heading = camp.spawnHeading();
            placeOnCampSurface(car, asset, camp);
        } else if (course == Course::Autobahn) {
            scene.camp = &highwayWorld;
            const float x = 1023.6f;
            car.position = {x, 0.0f, static_cast<float>(autobahnCenter(x) + autobahnSpawnLane)};
            placeOnCampSurface(car, asset, highwayWorld);
        }
        settings.pathTracing = false;
        const auto raster = capture(scene, false);
        settings.pathTracing = true;
        const auto traced = capture(scene, false);
        const auto night = capture(scene, true);
        int changed = 0;
        std::uint64_t daylight = 0, nightLight = 0;
        for (std::size_t i = 0; i < traced.size(); i += 4) {
            if (std::abs(int(traced[i]) - int(raster[i])) + std::abs(int(traced[i + 1]) - int(raster[i + 1])) +
                std::abs(int(traced[i + 2]) - int(raster[i + 2])) > 12) ++changed;
            daylight += traced[i] + traced[i + 1] + traced[i + 2];
            nightLight += night[i] + night[i + 1] + night[i + 2];
        }
        if (changed < 3000) throw std::runtime_error("DXR output did not reach the game framebuffer");
        if (daylight <= nightLight * 1.2 || nightLight < traced.size() * 8) {
            throw std::runtime_error("DXR day/night framebuffer lighting is out of range");
        }
        camera.yaw += 0.2f;
        car.steering = 0.35f;
        car.position += forward(car.heading) * 0.8f;
        if (course == Course::Autobahn) highwayWorld.rebase(car.position);
        if (scene.camp) placeOnCampSurface(car, asset, *scene.camp);
        for (auto& wheel : car.wheels) wheel.angle += 0.8f;
        draw(scene, true, 640, 360);
        draw(scene, false, 640, 360);
        draw(scene, true, 800, 450);
    }
    const auto characters = loadZoneCharacters(assets / "mmorp-zone.glb");
    SceneView zone;
    zone.course = Course::MmorpZone;
    zone.zoneCharacters = &characters;
    camera = {};
    car = {};
    placeOnZoneRoad(car, asset, -9.0f);
    settings.pathTracing = false;
    const auto zoneRaster = capture(zone, true);
    settings.pathTracing = true;
    const auto zoneTraced = capture(zone, true);
    int zoneLit = 0, cloudPixels = 0;
    for (int y = 0; y < 360; ++y) {
        for (int x = 0; x < 640; ++x) {
            const int i = (y * 640 + x) * 4;
            const int difference = std::abs(int(zoneRaster[i]) - int(zoneTraced[i])) +
                std::abs(int(zoneRaster[i + 1]) - int(zoneTraced[i + 1])) +
                std::abs(int(zoneRaster[i + 2]) - int(zoneTraced[i + 2]));
            if (difference > 12) ++zoneLit;
            if (x < 128 && y >= 270 && difference <= 3 &&
                (std::abs(int(zoneTraced[i + 1]) - int(zoneTraced[i + 2])) > 12)) ++cloudPixels;
        }
    }
    if (zoneLit < 3000 || cloudPixels < 2000) {
        throw std::runtime_error("DXR Zone lighting or its volumetric clouds did not reach the framebuffer");
    }
    zone.time += 0.25f;
    placeOnZoneRoad(car, asset, 20.0f);
    draw(zone, true, 800, 450);

    SceneView garage;
    garage.menu = garage.garage = true;
    car = {};
    car.setup.paint = {230, 48, 36};
    car.setup.wing = true;
    settings.pathSampleLevel = 1;
    const auto firstPreview = capture(garage, false);
    const auto secondPreview = capture(garage, false);
    settings.pathSampleLevel = 2;
    for (int i = 0; i < 28; ++i) draw(garage, false, 640, 360);
    const auto settledPreview = capture(garage, false);
    const auto nextPreview = capture(garage, false);
    const auto frameChange = [](const auto& a, const auto& b) {
        std::uint64_t change = 0;
        for (std::size_t i = 0; i < a.size(); ++i) change += std::abs(int(a[i]) - int(b[i]));
        return change;
    };
    car.setup.paint = {28, 75, 230};
    const auto repainted = capture(garage, false);
    if (frameChange(settledPreview, nextPreview) >= frameChange(firstPreview, secondPreview) ||
        frameChange(nextPreview, repainted) < 10000) {
        throw std::runtime_error("DXR preview did not converge or refresh after repainting");
    }
    const auto maelstrom = loadGameCar(assets,CarModel::Maelstrom);
    Renderer opponent(maelstrom,assets);
    TireEffects other;
    for (const auto course : {Course::DustlineOval,Course::MmorpZone}) {
        const bool same = course == Course::DustlineOval;
        auto& second = same ? renderer : opponent;
        LocalSession pair;
        pair.active = true;
        SceneView split;
        split.course = course;
        split.localSession = &pair;
        split.secondAsset = same ? &asset : &maelstrom;
        split.secondRenderer = &second;
        split.secondEffects = &other;
        split.zoneCharacters = &characters;
        std::array<LocalTrial,2> trials{};
        for (int p=0; p<2; ++p) {
            trials[p].spawn(pair.players[p],p?*split.secondAsset:asset,course,p);
            pair.players[p].setup.paint = p ? glm::ivec3(250,60,20) : glm::ivec3(20,110,255);
        }
        const auto splitCapture = [&](bool rt) {
            settings.pathTracing = rt;
            renderer.setGraphics(settings);
            second.setGraphics(settings);
            renderTrials(split,renderer,second,asset,effects,other,trials,1280,720,!same);
            if (renderer.pathTracingActive()!=rt || second.pathTracingActive()!=rt || glGetError()!=GL_NO_ERROR)
                throw std::runtime_error("Split-screen DXR mode failed");
            std::vector<unsigned char> pixels(1280*720*4);
            glReadPixels(0,0,1280,720,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
            return pixels;
        };
        const auto raster = splitCapture(false);
        const auto traced = splitCapture(true);
        for (int p=0;p<2;++p) {
            int changed = 0;
            for (int i=p*1280*360*4; i<(p+1)*1280*360*4; i+=4)
                if (std::abs(int(raster[i])-int(traced[i]))>8) ++changed;
            if (changed<1000) throw std::runtime_error("Missing DXR output in split screen");
        }
        pair.players[1].position = pair.players[0].position - forward(pair.players[0].heading)*1.8f;
        splitCapture(true);
        const auto overlap = splitCapture(true);
        const auto rasterOverlap = splitCapture(false);
        // Repainting the overlapping car must still affect the following camera's view.
        if (same) {
            pair.players[1].setup.paint = {35,255,80};
            const auto repaintRaster = splitCapture(false);
            const auto repaintTraced = splitCapture(true);
            const auto visible = [](const auto& before, const auto& after) {
                int changed = 0;
                for (int i=1280*360*4; i<1280*720*4; i+=4)
                    if (int(after[i+1])-int(before[i+1])>20 && int(before[i])-int(after[i])>20) ++changed;
                return changed > 50;
            };
            if (!visible(rasterOverlap,repaintRaster) || !visible(overlap,repaintTraced))
                throw std::runtime_error("Overlapping opponent disappeared from the chase view");
        }
    }
    std::cout << "DXR split screen, framebuffer, MMORP Zone clouds, motion, resize, day/night and progressive garage checks passed.\n";

    for (const auto size : {glm::ivec2{1920, 1080}, glm::ivec2{2560, 1440}}) {
        for (const int level : {-1, 0, 1, 2}) {
            settings.pathTracing = level >= 0;
            settings.pathSampleLevel = std::max(level, 0);
            for (int i = 0; i < 3; ++i) draw({}, false, size.x, size.y);
            glFinish();
            constexpr int frames = 12;
            const double start = glfwGetTime();
            for (int i = 0; i < frames; ++i) draw({}, false, size.x, size.y);
            glFinish();
            const double milliseconds = (glfwGetTime() - start) * 1000.0 / frames;
            std::cout << size.x << 'x' << size.y;
            if (settings.pathTracing) std::cout << " DXR " << settings.pathSamples() << " spp ";
            else std::cout << " raster ";
            std::cout << milliseconds << " ms/frame\n";
        }
    }
}
#endif

class Game {
public:
    Game(Window gameWindow, const std::filesystem::path& assetDirectory, CarAsset initialAsset)
        : window(std::move(gameWindow)), assets(assetDirectory), controls(window.get()),
          menu(initialAsset.model, assets),
          ui(assets), audio(assets)
    {
        const auto i = static_cast<std::size_t>(initialAsset.model);
        cars[i] = std::move(initialAsset);
        renderers[i] = std::make_unique<Renderer>(cars[i], assets);
        laps.load();
    }

    bool frame()
    {
        glfwPollEvents();
        if (glfwWindowShouldClose(window.get())) return false;

        const double now = glfwGetTime();
        const float dt = static_cast<float>(std::clamp(now - previousTime, 0.0, 0.1));
        previousTime = now;

        int width = 0, height = 0, displayWidth = 0, displayHeight = 0;
        glfwGetFramebufferSize(window.get(), &width, &height);
        glfwGetWindowSize(window.get(), &displayWidth, &displayHeight);
        if (width <= 0 || height <= 0 || displayWidth <= 0 || displayHeight <= 0) {
#ifndef __EMSCRIPTEN__
            glfwWaitEventsTimeout(0.05);
#endif
            return true;
        }

        ui.begin(width, height);
        controls.setLocalMultiplayer(menu.multiplayer());
        controls.poll();
        const auto cursor = controls.menu().cursor * glm::vec2(
            static_cast<float>(width) / displayWidth, static_cast<float>(height) / displayHeight);
        const auto uiCursor = ui.fromScreen(cursor);
        const bool wasDriving = lastScreen == Screen::Drive;
        menu.update(controls, uiCursor, dt);
        if (menu.screen() == Screen::Main && localSession.active) {
            localSession.end();
            controls.endLocalSession();
        }
        const bool startingFromMap = lastScreen == Screen::Maps;
        const bool enteringGarage = menu.screen() == Screen::Garage && lastScreen != Screen::Garage;
        if (menu.screen() != lastScreen) {
            lastScreen = menu.screen();
            updateTitle();
        }
        const bool driving = menu.screen() == Screen::Drive;
        controls.setMouseLook(driving);
        if (menu.takeRaceStart()) {
            if (startingFromMap && menu.course() == Course::DerelictCamp) {
                camp = CampWorld(static_cast<std::uint32_t>(glfwGetTimerValue()));
                campSeconds = 0.0;
            }
            reset();
            if (!menu.multiplayer()) { localSession.end(); controls.endLocalSession(); }
            night = menu.course() == Course::DerelictCamp || menu.course() == Course::Autobahn ||
                    menu.course() == Course::MmorpZone;
        }

        SceneView view = menu.scene(ui, width, height);
        if (!view.menu) {
            if (view.course == Course::DerelictCamp) view.camp = &camp;
            if (view.course == Course::Autobahn) view.camp = &autobahn;
            if (view.course == Course::MmorpZone) {
                if (zoneCharacters[0].empty()) zoneCharacters = loadZoneCharacters(assets / "mmorp-zone.glb");
                view.zoneCharacters = &zoneCharacters;
            }
        }
        LocalSession pairPreview;
        if (menu.screen() == Screen::LocalGarage) {
            localUi::preview(pairPreview,menu.local,menu.time());
            view.localSession = &pairPreview;
        } else if (localSession.active && !view.menu) view.localSession = &localSession;
        const auto model = menu.displayedCar();
        const std::size_t i = static_cast<std::size_t>(model);
        const CarAsset& asset = sceneAsset(model, i);
        if (view.localSession) {
            const auto other = menu.local.players[1].model;
            view.secondAsset = &sceneAsset(other,std::size_t(other));
            view.secondRenderer = renderers[std::size_t(other)].get();
            if (!view.menu) view.secondEffects = otherEffects.get();
            if (view.menu) {
                menu.local.players[0].inspect(asset);
                menu.local.players[1].inspect(*view.secondAsset);
            }
        }
        renderers[i]->setGraphics(menu.graphics());
        if (enteringGarage) menu.setGarageAsset(asset);
        const bool localMode = menu.multiplayer() && localSession.active;
        const bool trials = localMode && view.course != Course::DragStrip;
        const DriveInput input = driving ? (localMode
            ? (controls.localP1UsesKeyboard() ? controls.keyboardDrive() : controls.firstGamepadDrive())
            : controls.drive()) : DriveInput{};
        const bool modeHovered = driving && glfwGetInputMode(window.get(), GLFW_CURSOR) == GLFW_CURSOR_NORMAL &&
                                 driveModeButton(ui).contains(uiCursor);
        if (driving && (!localMode || (controls.localP1Connected() && controls.localP2Connected()))) {
            if (!localMode && controls.justPressed(Action::Reset)) {
                const auto mode = car.driveModeIndex;
                reset();
                car.driveModeIndex = mode;
            }
            if (localMode && !trials && (controls.menu().reset ||
                (localSession.winner() >= 0 && controls.localMenu(0).confirm))) reset();
            for (int driver=0;driver<(localMode?2:1);++driver) {
                auto& driven = localMode ? localSession.players[driver] : car;
                if (view.course==Course::DragStrip && (localMode?localSession.lanes[driver]:drag).done()) continue;
                const auto vehicle = localMode ? menu.local.players[driver].model : model;
                const auto pressed = [&](Action action) {
                    return localMode ? controls.localPressed(driver,action) : controls.justPressed(action);
                };
                if (trials && pressed(Action::Reset)) {
                    trial[driver].spawn(driven,driver?*view.secondAsset:asset,view.course,driver);
                    (driver?*otherEffects:effects).clear();
                }
                if (wasDriving && (pressed(Action::DriveMode) || (!localMode && modeHovered && controls.menu().click)))
                    cycleDriveMode(vehicle, driven);
                if (isTurbine(vehicle,driven.setup.engine) || electricOnly(vehicle,driven)) continue;
                if (pressed(Action::Automatic)) driven.automatic = !driven.automatic;
                const int shift = int(pressed(Action::GearUp))-int(pressed(Action::GearDown));
                if (shift) shiftGear(driven,shift);
            }
            if (controls.justPressed(Action::Night)) night = !night;
            if (trials) {
                cameraInput.update(window.get(),trial[0].camera,dt,controls.localLook(0));
                trial[1].camera.updateStick(controls.localLook(1),dt);
            } else cameraInput.update(window.get(),camera,dt,controls.look());
            accumulator += dt;
            while (accumulator >= fixedStep) {
                if (trials) {
                    trial[0].step(localSession.players[0],asset,view.course,input,effects,fixedStep);
                    trial[1].step(localSession.players[1],*view.secondAsset,view.course,controls.secondDrive(),*otherEffects,fixedStep);
                    car = localSession.players[0];
                } else if (localSession.active) {
                    localSession.step({input, controls.secondDrive()}, {&asset,view.secondAsset}, fixedStep);
                    car = localSession.players[0];
                    effects.update(asset, car, fixedStep, view.camp, view.course);
                    otherEffects->update(*view.secondAsset,localSession.players[1],fixedStep,nullptr,view.course);
                } else stepDrive(asset, input, view);
                accumulator -= fixedStep;
            }
            if (view.camp && (std::abs(car.position.x) >= 1024.0f || std::abs(car.position.z) >= 1024.0f)) {
                auto& world = view.course == Course::Autobahn ? autobahn : camp;
                effects.shiftOrigin(world.rebase(car.position));
            }
            if (trials) {
                for (int p=0; p<2; ++p)
                    trial[p].camera.updateSpeed(glm::length(localSession.players[p].velocity),dt);
            } else camera.updateSpeed(glm::length(car.velocity), dt);
        }
        if (driving && view.course == Course::DerelictCamp) campSeconds += dt;
        view.campSeconds = campSeconds;
        if (view.course == Course::DragStrip) view.dragSignal = localMode ? localSession.signal() : drag.signal();
        const bool results = localMode && !trials && localSession.winner()>=0;
        audio.update(model, car, driving && !results,localMode?&localSession.players[1]:nullptr,menu.local.players[1].model);

        ChaseCamera orbit;
        float orbitTime = menu.time();
#ifdef RACING_DXR
        if (menu.graphics().pathTracing && PathTracer::available()) orbitTime = 0.0f;
#endif
        orbit.yaw = 2.34f + 0.34f * std::sin(orbitTime * 0.66f);
        orbit.pitch = -0.065f + 0.04f * std::sin(orbitTime * 0.81f);
        if (menu.screen() == Screen::Garage) orbit = menu.garageCamera();
        if (trials && !view.menu) {
            auto& second = *renderers[std::size_t(view.secondAsset->model)];
            second.setGraphics(menu.graphics());
            renderTrials(view, *renderers[i], second, asset, effects, *otherEffects, trial, width, height, night);
        } else if (view.titleDrift) {
            titleDrift.update(asset, dt);
            renderers[i]->render(asset, titleDrift.car, titleDrift.camera(), titleDrift.effects, width, height, false, view);
        } else {
            CarState preview;
            preview.setup = menu.setup(model);
            renderers[i]->render(asset, view.menu ? preview : car, view.menu ? orbit : camera,
                                 effects, width, height, !view.menu && night, view);
        }
        if (localMode && !view.menu) {
            if (driving && trials) {
                for (int p=0; p<2; ++p)
                    trial[p].draw(ui,p,localSession.players[p],menu.local.players[p].model);
                const auto bounds = ui.viewportBounds();
                ui.rect({bounds.x,358,bounds.w,4},localUi::navy);
                const auto pause = controls.binding(int(Action::Pause),!controls.localP1UsesKeyboard());
                ui.rounded({555,345,170,30},6,localUi::navy);
                localUi::center(ui,pause+"   Pause",640,349,17,localUi::soft);
                if (!controls.localP1Connected() || !controls.localP2Connected()) {
                    ui.scrim({0,0,0,.55f});
                    localUi::center(ui,"PAUSED    /    Reconnect controller",640,338,34,localUi::paper);
                }
            } else if (driving) menu.drawLocalRace(ui,controls,localSession);
        } else if (!view.menu) {
            const auto pauseBinding = controls.binding(static_cast<int>(Action::Pause), controls.usingGamepad());
            drawHud(ui, car, menu.playerCar(), courseName(menu.course()), pauseBinding, driving, view.time, modeHovered);
            if (const auto* times = laps.times()) drawLapTimes(ui, *times);
            if (driving && view.course == Course::DragStrip) drawDragHud();
            if (view.course == Course::MmorpZone && recovery.falling()) ui.scrim({0, 0, 0, recovery.fade()});
        }
        menu.draw(ui, controls);
        ui.finish();
#ifndef __EMSCRIPTEN__
        glfwSwapBuffers(window.get());
#endif
        return true;
    }

private:
    void drawDragHud()
    {
        const auto key = [&](Action a) { return controls.binding(int(a), controls.usingGamepad()); };
        using Phase = DragRace::Phase;
        std::string status, hint;
        glm::vec4 accent{1,.64f,.12f,1};
        char line[96];
        if (drag.phase == Phase::Waiting) {
            status = "QUARTER MILE";
            hint = "Hold " + key(Action::Accelerate) + " + " + key(Action::Reverse) + " to stage";
        } else if (drag.phase == Phase::Countdown || (drag.phase == Phase::Racing && drag.reaction < 0)) {
            status = drag.signal()==4 ? "GO!" : "HOLD FOR GREEN";
            hint = "Release " + key(Action::Reverse) + " on green";
        } else if (drag.phase == Phase::Fouled) {
            status = drag.leftLane ? "OUT OF LANE" : "FALSE START";
            accent = {1,.29f,.17f,1};
            hint = key(Action::Reset) + " to retry";
        } else {
            std::snprintf(line,sizeof line,"%.3f s     /     %.1f mph",drag.elapsedTime,
                drag.phase==Phase::Finished ? drag.trapMph : glm::length(car.velocity)*metersPerSecondToMph);
            status = line;
            std::snprintf(line,sizeof line,"Reaction  %.3f s",drag.reaction);
            hint = line;
            if (drag.phase == Phase::Finished) hint += "     0-60  " + localUi::number(drag.zeroToSixty) +
                                                      "     " + key(Action::Reset) + " to retry";
            else hint += "     " + std::to_string(int(dragFinish-car.position.x)+1) + " m left";
        }
        if (drag.signal()==4) accent = {.23f,1,.64f,1};
        const float w = 46+std::max(ui.measure(status,30,UiFont::Display),ui.measure(hint,18));
        const float x = (uiSize.x-w)*.5f;
        ui.rounded({x,598,w,76},10,{.025f,.054f,.085f,.93f});
        ui.text(status,{640-ui.measure(status,30,UiFont::Display)*.5f,603},30,accent,UiFont::Display);
        ui.text(hint,{640-ui.measure(hint,18)*.5f,641},18,glm::vec4(1));
    }

    void updateTitle() const
    {
        const std::array<const char*, 9> sections{"", "Main Menu", "Car Select", "Map Select", "Settings", "", "Paused", "Garage","Multiplayer Garage"};
        std::string title = sections[static_cast<std::size_t>(lastScreen)];
        if (lastScreen == Screen::Drive) {
            title = std::string(carSpec(menu.playerCar()).name) + " | " + std::string(courseName(menu.course()));
        }
        if (!title.empty()) title += " | ";
        title += gameTitle;
        glfwSetWindowTitle(window.get(), title.c_str());
    }

    void stepDrive(const CarAsset& asset, const DriveInput& input, const SceneView& view)
    {
        const auto before = car.position;
        if (recovery.canDrive()) {
            if (view.course == Course::DragStrip) drag.step(car,asset,input,fixedStep);
            else drive(car, asset, input, fixedStep, view.camp, view.course);
            effects.update(asset, car, fixedStep, view.camp, view.course);
            if (view.camp) camp.trampleGrass(asset, car, fixedStep);
        }
        if (laps.times() && laps.update(before, car.position, fixedStep)) laps.save();
        if (view.course != Course::MmorpZone) return;

        if (recovery.update(car, asset, fixedStep)) {
            camera = {};
            effects.clear();
        }
        if (recovery.falling()) laps.recovered();
    }

    void reset()
    {
        car = {};
        car.setup = menu.setup(menu.playerCar());
        laps.startSession(menu.course());
        if (menu.course() == Course::DragStrip) drag.reset(car);
        if (menu.course() == Course::DerelictCamp || menu.course() == Course::Autobahn) {
            auto& world = menu.course() == Course::Autobahn ? autobahn : camp;
            world = CampWorld(world.seed(), world.course());
            const auto model = menu.playerCar();
            car.position = world.spawn();
            car.heading = world.spawnHeading();
            placeOnCampSurface(car, sceneAsset(model, static_cast<std::size_t>(model)), world);
        } else if (menu.course() == Course::MmorpZone) {
            const auto model = menu.playerCar();
            placeOnZoneRoad(car, sceneAsset(model, static_cast<std::size_t>(model)), -9.0f);
        }
        recovery.reset(car.position);
        camera = {};
        effects.clear();
        if (menu.multiplayer()) {
            if (!otherEffects) otherEffects = std::make_unique<TireEffects>();
            otherEffects->clear();
            if (menu.course() == Course::DragStrip) localSession.reset(menu.local.setups());
            else {
                localSession = {};
                localSession.active = true;
                trial = {};
                for (int p=0; p<2; ++p) {
                    const auto model = menu.local.players[p].model;
                    auto& player = localSession.players[p];
                    player.setup = menu.local.players[p].setup;
                    trial[p].spawn(player,sceneAsset(model,std::size_t(model)),menu.course(),p);
                }
            }
            car = localSession.players[0];
        }
        else localSession.end();
        accumulator = 0.0;
    }

    const CarAsset& sceneAsset(CarModel model, std::size_t i)
    {
        if (!renderers[i]) {
            cars[i] = loadGameCar(assets, model);
            renderers[i] = std::make_unique<Renderer>(cars[i], assets);
        }
        return cars[i];
    }

    Window window;
    std::filesystem::path assets;
    Controls controls;
    Menu menu;
    UiDraw ui;
    std::array<CarAsset, carModelCount> cars;
    std::array<std::unique_ptr<Renderer>, carModelCount> renderers;
    TireEffects effects;
    std::unique_ptr<TireEffects> otherEffects;
    TitleDrift titleDrift;
    GameAudio audio;
    LapTimer laps;
    DragRace drag;
    std::array<std::vector<MeshPart>, 3> zoneCharacters;
    CampWorld camp;
    CampWorld autobahn{6083u, Course::Autobahn};
    CarState car;
    LocalSession localSession;
    std::array<LocalTrial,2> trial;
    ChaseCamera camera;
    CameraInput cameraInput;
    Screen lastScreen = Screen::Splash;
    bool night = false;
    ZoneRecovery recovery;
    double previousTime = glfwGetTime();
    double accumulator = 0.0;
    double campSeconds = 0.0;
};

void smokeTestZone(const std::filesystem::path& assets, const CarAsset& asset, Renderer& renderer, TireEffects& effects)
{
    for (const auto course : {Course::DustlineOval, Course::MmorpZone}) {
        const auto& gates = lapGates(course);
        LapTimer laps;
        laps.startSession(course);
        const auto cross = [&](const LapGate& gate, float dt, bool reverse = false, float height = 0.0f) {
            const auto point = gate.center + glm::vec3(0, height, 0);
            const auto motion = glm::vec3(gate.forward.x, 0, gate.forward.y) * (reverse ? -1.0f : 1.0f);
            return laps.update(point - motion, point + motion, dt);
        };
        const auto lap = [&](float dt) {
            for (std::size_t i = 1; i < gates.size(); ++i) cross(gates[i], dt);
            return cross(gates.front(), dt);
        };
        cross(gates.front(), 1.0f);
        for (std::size_t i = 2; i < gates.size(); ++i) cross(gates[i], 1.0f);
        if (cross(gates.front(), 1.0f)) throw std::runtime_error("A skipped gate counted toward a lap");
        cross(gates.front(), 50.0f, true);
        cross(gates.front(), 1.0f);
        const float expected = static_cast<float>(gates.size());
        if (!lap(1.0f) || std::abs(laps.times()->last - expected) > 0.0001 ||
            std::abs(laps.times()->fastest - expected) > 0.0001) {
            throw std::runtime_error("Lap timing did not restart after reversing across the start line");
        }
        cross(gates[1], 1.0f, false, -8.0f);
        for (std::size_t i = 2; i < gates.size(); ++i) cross(gates[i], 1.0f);
        if (cross(gates.front(), 1.0f)) throw std::runtime_error("A crossing below a gate counted");
        laps.recovered();
        if (!lap(0.5f) || laps.times()->last >= expected || std::abs(laps.times()->fastest - expected) > 0.0001) {
            throw std::runtime_error("Recovery did not preserve the clean lap record");
        }
        if (!lap(0.5f) || laps.times()->fastest >= expected) {
            throw std::runtime_error("A subsequent clean lap did not update the record");
        }
    }

    constexpr auto course = Course::MmorpZone;
    for (const auto& joint : zoneRoad()) {
        for (const float across : {-5.0f, 0.0f, 5.0f}) {
            const auto before = zoneRoadAt(joint.distance - 0.08f).at(across);
            const auto after = zoneRoadAt(joint.distance + 0.08f).at(across);
            glm::vec3 beforeNormal, afterNormal;
            const auto a = zoneSurface(before, &beforeNormal);
            const auto b = zoneSurface(after, &afterNormal);
            if (!a.supported || !b.supported || std::abs(a.height - before.y) > 0.001f ||
                std::abs(b.height - after.y) > 0.001f || glm::dot(beforeNormal, afterNormal) < 0.9999f) {
                throw std::runtime_error("Zone road height or bank has a seam at a sampled segment");
            }
        }
    }
    CarState rolling;
    placeOnZoneRoad(rolling, asset, 4.0f);
    for (int i = 0; i < 180; ++i) {
        drive(rolling, asset, {0.60f}, fixedStep, nullptr, course);
        if (!rolling.grounded) throw std::runtime_error("Car lost contact on the opening straight");
    }
    CarState drop;
    placeOnZoneRoad(drop, asset, 34.0f);
    const auto edge = zoneRoadAt(34.0f);
    drop.velocity = glm::normalize(glm::vec3(edge.side.x, 0, edge.side.z)) * 24.0f;
    drop.automatic = false;
    ZoneRecovery recovery;
    recovery.reset(drop.position);
    bool sawAir = false, sawBlack = false, respawned = false;
    for (int i = 0; i < 360; ++i) {
        if (recovery.canDrive()) drive(drop, asset, {}, fixedStep, nullptr, course);
        if (!drop.grounded && drop.velocity.y < -2.0f) sawAir = true;
        if (recovery.update(drop, asset, fixedStep)) {
            respawned = drop.grounded && zoneSurface(drop.position).supported &&
                        glm::distance(drop.position, edge.center) < 10.0f &&
                        !drop.automatic && glm::length(drop.velocity) < 0.01f;
            sawBlack = recovery.fade() >= 0.99f;
        }
        if (respawned && !recovery.falling()) break;
    }
    if (!sawAir || !sawBlack || !respawned || recovery.fade() != 0.0f) {
        throw std::runtime_error("Zone fall, local recovery, or fade failed");
    }

    const auto characters = loadZoneCharacters(assets / "mmorp-zone.glb");
    SceneView scene;
    scene.course = course;
    scene.zoneCharacters = &characters;
    constexpr int width = 1280, height = 720;
    placeOnZoneRoad(rolling, asset, -9.0f);
    renderer.render(asset, rolling, ChaseCamera{}, effects, width, height, true, scene);
    std::vector<unsigned char> pixels(width * height * 4);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    int greens = 0, purples = 0;
    for (std::size_t i = 0; i < pixels.size(); i += 4) {
        greens += pixels[i + 1] > 75 && pixels[i + 1] > pixels[i] + 18 && pixels[i + 1] > pixels[i + 2] + 8;
        purples += pixels[i + 2] > 75 && pixels[i + 2] > pixels[i + 1] + 20;
    }
    if (glGetError() != GL_NO_ERROR || greens < 100 || purples < 100) {
        throw std::runtime_error("Zone rendering did not produce colored clouds");
    }
    std::cout << "Zone rendering, fall recovery, and both lap timers passed.\n";
}

void run(const std::filesystem::path& assets, CarModel model, bool smoke, bool campTest, bool zoneTest, bool pathTest)
{
    CarAsset asset = loadGameCar(assets, model);
#ifdef __EMSCRIPTEN__
    glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_ES_API);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 2); // The browser port takes the WebGL version.
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
#else
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif
    glfwWindowHint(GLFW_VISIBLE, smoke || pathTest ? GLFW_FALSE : GLFW_TRUE);

    Window window(glfwCreateWindow(pathTest ? 2560 : 1280, pathTest ? 1440 : 720, gameTitle, nullptr, nullptr),
                  glfwDestroyWindow);
    if (!window) {
        throw std::runtime_error("Could not create the graphics window");
    }
    glfwMakeContextCurrent(window.get());
#ifndef __EMSCRIPTEN__
    if (!gladLoadGL(glfwGetProcAddress) || !GLAD_GL_VERSION_3_3) {
        throw std::runtime_error("Could not load OpenGL 3.3");
    }
    glfwSwapInterval(smoke || pathTest ? 0 : 1);
#endif

    if (pathTest) {
#ifdef RACING_DXR
        smokeTestPathTracing(asset, assets);
        return;
#else
        throw std::runtime_error("This build does not include DXR path tracing");
#endif
    }

    if (smoke && model == CarModel::Gale) {
        const auto second = loadGameCar(assets, CarModel::SlimRider);
        Renderer firstRenderer(asset, assets), secondRenderer(second, assets);
        TireEffects effects;
        UiDraw ui(assets);
        LocalGarage garage;
        garage.begin({model, second.model});
        garage.players[0].inspect(asset);
        garage.players[1].inspect(second);
        LocalSession session;
        localUi::preview(session, garage, 2.f);
        SceneView scene;
        scene.menu = true;
        scene.localSession = &session;
        scene.secondAsset = &second;
        scene.secondRenderer = &secondRenderer;
        const localUi::Devices devices{true, {true, true}};
        auto drawPair = [&] {
            ui.begin(1280, 720);
            firstRenderer.render(asset, session.players[0], ChaseCamera{}, effects, 1280, 720, false, scene);
            if (scene.menu) localUi::garage(ui, garage, devices);
            else localUi::race(ui, garage, session, devices, {"W + S", "ZR + ZL"}, {"S", "ZL"});
            ui.finish();
            if (glGetError() != GL_NO_ERROR) throw std::runtime_error("Mixed-car rendering failed");
        };
        drawPair();
        scene.menu = false;
        scene.course = Course::DragStrip;
        session.reset(garage.setups());
        drawPair();
        const DriveInput hold{1, 0, false, false, false, true}, go{1};
        for (int j = 0; j < 3600; ++j) {
            session.step({j < 198 ? hold : go, j < 210 ? hold : go}, {&asset, &second}, fixedStep);
            if (session.lanes[0].phase == DragRace::Phase::Finished &&
                session.lanes[1].phase == DragRace::Phase::Finished) break;
        }
        if (session.winner() != 0 || session.lanes[1].phase != DragRace::Phase::Finished)
            throw std::runtime_error("Mixed-car race failed to record both finishes");
        drawPair();
        TireEffects other;
        scene.secondEffects = &other;
        const auto characters = loadZoneCharacters(assets / "mmorp-zone.glb");
        for (auto course : {Course::DustlineOval, Course::MmorpZone}) {
            scene.course = course;
            scene.zoneCharacters = &characters;
            std::array<LocalTrial,2> trials{};
            for (int p=0; p<2; ++p) {
                auto& trial = trials[p];
                auto& player = session.players[p];
                const auto& vehicle = p?second:asset;
                trial.spawn(player,vehicle,course,p);
                for (int step=0; step<480 && !trial.timer.running(); ++step)
                    trial.step(player,vehicle,course,go,p?other:effects,fixedStep);
                if (!trial.timer.running()) throw std::runtime_error("Local trial missed start line");
                trial.spawn(player,vehicle,course,p);
                const auto& gates = lapGates(course);
                const auto cross = [&](const LapGate& gate, float dt) {
                    const glm::vec3 motion{gate.forward.x,0,gate.forward.y};
                    trial.timeStep(gate.center-motion,gate.center+motion,dt);
                };
                cross(gates.front(),.1f);
                for (float dt : {.1f, p?.12f:.08f}) {
                    for (std::size_t i=1;i<gates.size();++i) cross(gates[i],dt);
                    cross(gates.front(),dt);
                }
                if (trial.completed!=2 || trial.best!=(p==0) ||
                    trial.result.find(p?'+':'-')==std::string::npos)
                    throw std::runtime_error("Local lap delta failed");
            }
            ui.begin(1280,720);
            renderTrials(scene,firstRenderer,secondRenderer,asset,effects,other,trials,1280,720,course==Course::MmorpZone);
            GLint splitViewport[4]{};
            glGetIntegerv(GL_VIEWPORT,splitViewport);
            if (splitViewport[2]!=1280 || splitViewport[3]!=720)
                throw std::runtime_error("Split-screen HUD did not restore full viewport");
            for (int p=0;p<2;++p) trials[p].draw(ui,p,session.players[p],p?second.model:model);
            ui.finish();
            if (glGetError()!=GL_NO_ERROR) throw std::runtime_error("Split-screen rendering failed");
            const auto best = trials[0].timer.times()->fastest;
            trials[0].spawn(session.players[0],asset,course,0);
            if (trials[0].timer.running() || trials[0].timer.times()->fastest!=best || !trials[1].timer.running())
                throw std::runtime_error("Local reset affected trial records or other driver");
        }
    }
    if (smoke) {
        smokeTestOvalWalls(asset);
        std::string localSessionError;
        if (!runLocalSessionTests(asset, localSessionError)) throw std::runtime_error(localSessionError);
        Renderer renderer(asset, assets);
        TireEffects effects;
        smokeTestDrag(asset, renderer, effects);
        {
            LocalSession local;
            LocalGarage garage;
            garage.begin({model});
            local.reset(garage.setups());
            SceneView localScene;
            localScene.course = Course::DragStrip;
            localScene.localSession = &local;
            constexpr int localWidth = 640, localHeight = 360;
            renderer.render(asset, local.players[0], ChaseCamera{}, effects, localWidth, localHeight, false, localScene);
            std::vector<unsigned char> pixels(localWidth * localHeight * 4);
            glReadPixels(0, 0, localWidth, localHeight, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            const bool visible = std::any_of(pixels.begin(), pixels.end(), [](unsigned char value) { return value > 8; });
            local.players[1].setup.paint = local.players[0].setup.paint;
            renderer.render(asset, local.players[0], ChaseCamera{}, effects, localWidth, localHeight, false, localScene);
            std::vector<unsigned char> sharedPaintPixels(localWidth * localHeight * 4);
            glReadPixels(0, 0, localWidth, localHeight, GL_RGBA, GL_UNSIGNED_BYTE, sharedPaintPixels.data());
            std::size_t changedPixels = 0;
            for (std::size_t i = 0; i + 3 < pixels.size(); i += 4) {
                const int colorDelta = std::abs(static_cast<int>(pixels[i]) - sharedPaintPixels[i]) +
                                       std::abs(static_cast<int>(pixels[i + 1]) - sharedPaintPixels[i + 1]) +
                                       std::abs(static_cast<int>(pixels[i + 2]) - sharedPaintPixels[i + 2]);
                changedPixels += colorDelta > 24;
            }
            if (!visible || changedPixels < 12 || glGetError() != GL_NO_ERROR)
                throw std::runtime_error("Local two-car renderer smoke check failed");
        }
        if (zoneTest) {
            smokeTestZone(assets, asset, renderer, effects);
            return;
        }
        if (campTest) {
            smokeTestCamp(asset, renderer, effects, window.get());
            return;
        }
        smokeTestLaunchControls(asset);
        if (model == CarModel::SlimRider || model == CarModel::SlimCruiser) {
            const auto swap = model == CarModel::SlimRider ? EngineChoice::Diesel : EngineChoice::Joeltech;
            smokeTestLaunchControls(asset, swap);
            if (swap == EngineChoice::Joeltech) smokeTestLaunchControls(asset, swap, true);
            smokeTestTrackShifts(asset, swap);
        }
        smokeTestDriveModes(asset);
        if (model == CarModel::Maelstrom) {
            smokeTestMaelstrom(asset, renderer, effects);
            return;
        }
        smokeTestRoadGrip(asset);
        smokeTestGarage(asset, effects);
        if (model == CarModel::SlimCruiser) {
            smokeTestCruiser(asset, renderer, effects, window.get());
            return;
        }
        smokeTestHandling(asset);
        if (model == CarModel::Gale) {
            smokeTestGale(asset, renderer, effects, window.get());
        } else {
            smokeTest(asset, renderer, effects, window.get(), assets);
        }
        return;
    }

#ifdef __EMSCRIPTEN__
    emscripten::glfw3::MakeCanvasResizable(window.get(), "#viewport");
    glfwSetMouseButtonCallback(window.get(), [](GLFWwindow* handle, int button, int action, int) {
        const auto* controls = static_cast<const Controls*>(glfwGetWindowUserPointer(handle));
        if (controls && controls->mouseLook() && button == GLFW_MOUSE_BUTTON_RIGHT) {
            glfwSetInputMode(handle, GLFW_CURSOR, action == GLFW_PRESS ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
        }
    });
    auto game = std::make_unique<Game>(std::move(window), assets, std::move(asset));
    emscripten_set_main_loop_arg([](void* argument) {
        auto* activeGame = static_cast<Game*>(argument);
        try {
            if (activeGame->frame()) {
                return;
            }
        } catch (const std::exception& error) {
            std::cerr << error.what() << '\n';
        }
        emscripten_cancel_main_loop();
        delete activeGame;
        glfwTerminate();
    }, game.release(), 0, false);
#else
    Game game(std::move(window), assets, std::move(asset));
    while (game.frame()) {
    }
#endif
}

} // namespace

int main(int argc, char** argv)
{
    glfwSetErrorCallback([](int, const char* message) { std::cerr << message << '\n'; });
    if (!glfwInit()) {
        return 1;
    }

    int result = 0;
    bool smoke = false;
    bool campTest = false;
    bool zoneTest = false;
    bool pathTest = false;
    try {
        CarModel model = CarModel::SlimRider;
        for (int i = 1; i < argc; ++i) {
            const std::string_view argument(argv[i]);
            if (argument == "--smoke-test") {
                smoke = true;
            } else if (argument == "--path-tracing-smoke") {
                pathTest = true;
            } else if (argument == "--camp") {
                campTest = true;
            } else if (argument == "--mmorp-zone") {
                zoneTest = true;
            } else if (argument == "--gale") {
                model = CarModel::Gale;
            } else if (argument == "--slim-cruiser") {
                model = CarModel::SlimCruiser;
            } else if (argument == "--maelstrom") {
                model = CarModel::Maelstrom;
            }
        }
#ifdef __EMSCRIPTEN__
        run("/assets", model, smoke, campTest, zoneTest, pathTest);
#else
        const std::filesystem::path executable = std::filesystem::absolute(argv[0]);
        run(executable.parent_path() / "assets", model, smoke, campTest, zoneTest, pathTest);
#endif
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        result = 1;
    }

#ifdef __EMSCRIPTEN__
    if (smoke || result != 0) {
        glfwTerminate();
    }
#else
    glfwTerminate();
#endif
    return result;
}
