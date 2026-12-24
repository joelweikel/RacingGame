#pragma once

#include "car.hpp"
#include <algorithm>
#include <array>

// The garage belongs to this pair of drivers. It never writes the solo presets.
struct LocalGarage {
    struct Driver {
        CarModel model{};
        CarSetup setup;
        std::array<CarSetup, carModelCount> saved{};
        std::array<bool, 3> parts{true, true, true};
        bool diesel = true;
        bool ready = false;
        int row = 0;
        float repeat = 0;

        void inspect(const CarAsset& asset) {
            constexpr std::array ids{CarPart::HoodIntake, CarPart::Wing, CarPart::Splitter};
            const auto has = [&](CarPart id) {
                return std::any_of(asset.body.begin(), asset.body.end(),
                    [id](const MeshPart& m){ return m.carPart == id; });
            };
            for (int i = 0; i < 3; ++i) parts[i] = has(ids[i]);
            diesel = has(CarPart::Diesel);
        }
    };
    std::array<Driver, 2> players;
    std::vector<CarModel> models;

    void begin(const std::vector<CarModel>& available) {
        models = available;
        if (models.empty()) models.push_back(CarModel::SlimRider);
        for (int i = 0; i < 2; ++i) {
            auto& p = players[i];
            p = Driver{};
            p.model = models[i % models.size()];
            for (auto& config : p.saved)
                config.paint = i ? glm::ivec3(255, 80, 23) : glm::ivec3(24, 140, 255);
            p.setup = p.saved[int(p.model)];
        }
    }

    bool complete() const { return players[0].ready && players[1].ready; }
    std::array<CarSetup, 2> setups() const { return {players[0].setup, players[1].setup}; }

    // Returns true when the host backs out of an unlocked garage.
    bool update(int driver, int dx, int dy, bool confirm, bool back, float dt, int heldX = 0) {
        auto& p = players[driver];
        if (back) {
            if (!p.ready && driver == 0) return true;
            p.ready = false;
            p.row = 0;
        }
        if (p.ready || back) return false;
        if (dy) {
            p.row = (p.row + dy + 9) % 9;
            p.repeat = 0;
        }
        if (confirm) {
            if (p.row == 8) p.ready = true;
            else ++p.row;
            return false;
        }
        if (p.row >= 1 && p.row <= 3) {
            if (!heldX) p.repeat = 0;
            else p.repeat -= dt;
            if (dx || (heldX && p.repeat <= 0)) {
                auto& channel = p.setup.paint[p.row - 1];
                channel = std::clamp(channel + (dx ? dx : heldX * 3), 0, 255);
                p.repeat = dx ? .24f : .025f;
            }
        } else if (dx && p.row == 0) {
            const int n = static_cast<int>(models.size());
            const int current = int(std::find(models.begin(), models.end(), p.model) - models.begin());
            p.saved[int(p.model)] = p.setup;
            p.model = models[(current + n + dx) % n];
            p.setup = p.saved[int(p.model)];
        } else if (dx && p.row >= 4 && p.row <= 6 && p.parts[p.row - 4]) {
            constexpr std::array fields{&CarSetup::hoodIntake, &CarSetup::wing, &CarSetup::splitter};
            p.setup.*fields[p.row - 4] = dx > 0;
        } else if (dx && p.row == 7) {
            auto engines = engineChoices(p.model);
            if (!p.diesel) engines.erase(std::remove(engines.begin(), engines.end(), EngineChoice::Diesel), engines.end());
            const int n = static_cast<int>(engines.size());
            const int current = int(std::find(engines.begin(), engines.end(), p.setup.engine) - engines.begin());
            p.setup.engine = engines[(current + n + dx) % n];
        }
        return false;
    }
};
