#pragma once

#include "chase_camera.hpp"
#include "hud.hpp"
#include "local_ui.hpp"
#include "mmorp_zone.hpp"
#include "tire_effects.hpp"

struct LocalTrial {
    LapTimer timer;
    ZoneRecovery recovery;
    ChaseCamera camera;
    int completed = 0;
    float flash = 0;
    std::string result;
    bool best = false;

    void spawn(CarState& car, const CarAsset& asset, Course course, int driver) {
        const auto setup = car.setup;
        const auto mode = car.driveModeIndex;
        car = {};
        car.setup = setup;
        car.driveModeIndex = mode;
        const float offset = driver ? 1.8f : -1.8f;
        if (course == Course::MmorpZone) {
            placeOnZoneRoad(car, asset, -9.f);
            car.position += zoneRoadAt(-9.f).side * offset;
        } else car.position.z = offset;
        recovery.reset(car.position);
        timer.startSession(course);
        camera = {};
        flash = 0;
    }

    void timeStep(glm::vec3 before, glm::vec3 after, float dt) {
        flash = std::max(0.f, flash-dt);
        const double previous = timer.times()->fastest;
        const bool clean = timer.clean();
        const bool running = timer.running();
        if (timer.update(before, after, dt)) {
            ++completed;
            const auto last = timer.times()->last;
            best = clean && (!previous || last < previous);
            result = best ? "NEW BEST" : clean ? "VS BEST" : "INVALID";
            if (previous) {
                char delta[48];
                std::snprintf(delta, sizeof(delta), "   %+.3f s", last-previous);
                result += delta;
            }
            flash = 5;
        } else if (running && timer.running() && timer.elapsed() < dt) {
            result = "MISSED CHECKPOINT";
            best = false;
            flash = 4;
        }
    }

    void step(CarState& car, const CarAsset& asset, Course course, const DriveInput& input,
              TireEffects& effects, float dt) {
        const auto before = car.position;
        if (recovery.canDrive()) {
            drive(car, asset, input, dt, nullptr, course);
            effects.update(asset, car, dt, nullptr, course);
        }
        timeStep(before, car.position, dt);
        if (course == Course::MmorpZone) {
            if (recovery.update(car, asset, dt)) {
                camera = {};
                effects.clear();
            }
            if (recovery.falling()) timer.recovered();
        }
    }

    void draw(UiDraw& ui, int driver, const CarState& car, CarModel model) const {
        using namespace localUi;
        auto view = ui.viewportBounds();
        view.h *= .5f;
        view.y += driver * view.h;
        if (recovery.falling()) ui.rect(view, {0,0,0,recovery.fade()});
        const float x = view.x+18, y = view.y+15, right = view.x+view.w-18;
        const auto accent = accents[driver];
        const Color panel{.025f,.045f,.08f,.9f};
        ui.rounded({x,y,305,50},8,panel);
        ui.rounded({x,y,60,50},8,accent);
        center(ui,driver?"P2":"P1",x+30,y+7,30,paper,display);
        ui.text("LAP "+std::to_string(completed+1),{x+74,y+13},20,soft);
        ui.text(timer.running()?formatLapTime(timer.elapsed()):"0:00.000",{x+159,y+8},28,paper,display);
        ui.rounded({right-220,y,220,78},8,panel);
        const auto& times = *timer.times();
        for (int i=0; i<2; ++i) {
            const auto value = formatLapTime(i?times.last:times.fastest);
            ui.text(i?"LAST":"BEST",{right-205,y+10+i*34.f},19,i?soft:green);
            ui.text(value,{right-14-ui.measure(value,25,display),y+6+i*34.f},25,paper,display);
        }
        const float bottom = view.y+view.h-67;
        ui.rounded({right-265,bottom,265,52},8,panel);
        const std::string gear = car.gear<0?"R":isTurbine(model,car.setup.engine)||electricOnly(model,car)?"D":std::to_string(car.gear);
        center(ui,gear,right-238,bottom+8,30,accent,display);
        ui.text(std::to_string(std::lround(glm::length(car.velocity)*metersPerSecondToMph))+" MPH",
                {right-206,bottom+10},25,paper,display);
        const auto mode = driveMode(model,car);
        center(ui,mode==DriveMode::TrackAggressive?"Aggressive":driveModeName(mode),right-56,bottom+14,17,soft);
        if (flash>0 || !timer.running() || !timer.clean()) {
            ui.rounded({x,y+57,305,39},6,panel);
            center(ui,!timer.running()?"CROSS LINE TO START":!timer.clean()?"LAP INVALID":result,
                   x+152,y+64,20,flash>0 && best && timer.clean()?green:paper);
        }
    }
};
