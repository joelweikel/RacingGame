#include "car.hpp"

#include <algorithm>
#include <cmath>

bool CarSetup::shows(CarPart part) const
{
    switch (part) {
    case CarPart::HoodIntake: return hoodIntake;
    case CarPart::Wing: return wing;
    case CarPart::StockWing: return !wing;
    case CarPart::Splitter: return splitter;
    case CarPart::Gasoline: return !isDiesel();
    case CarPart::Diesel: return isDiesel();
    case CarPart::Always: return true;
    }
    return true;
}

const CarSpec& carSpec(CarModel model)
{
    static constexpr CarSpec slimRider{
        "SlimRider", "cars.glb", 2.51f, 0.085f, 1540.0f, {2450.0f, 2180.0f, 650.0f},
        0.48f, 0.0f, 1.0f, 1.08f,
    };
    static constexpr CarSpec gale{
        "Gale", "gale.glb", 2.65f, 0.075f, 1420.0f, {2100.0f, 1850.0f, 590.0f},
        0.43f, 0.43f, 0.70f, 1.13f,
    };
    static constexpr CarSpec slimCruiser{
        "Slim Cruiser", "gale.glb", 2.63f, 0.075f, 1520.0f, {2380.0f, 2010.0f, 700.0f},
        0.55f, 0.60f, 0.45f, 1.09f, true,
    };
    static constexpr CarSpec maelstrom{
        "Maelstrom", "gale.glb", 2.78f, 0.075f, 1450.0f, {2180.0f, 1920.0f, 600.0f},
        0.33f, 0.44f, 1.0f, 1.28f, false, 3.8f,
    };
    switch (model) {
    case CarModel::Maelstrom: return maelstrom;
    case CarModel::Gale: return gale;
    case CarModel::SlimCruiser: return slimCruiser;
    default: return slimRider;
    }
}

std::vector<EngineChoice> engineChoices(CarModel model)
{
    if (model == CarModel::Maelstrom) return {EngineChoice::Stock, EngineChoice::MorrisMinor};
    if (model == CarModel::SlimCruiser) return {EngineChoice::Stock, EngineChoice::Diesel, EngineChoice::Joeltech};
    return {EngineChoice::Stock, EngineChoice::Diesel};
}

float intakeMultiplier(CarModel model, const CarSetup& setup)
{
    return setup.hoodIntake && model != CarModel::Maelstrom ? intakeTorqueMultiplier : 1.0f;
}

const EngineSpec& engineSpec(CarModel model, EngineChoice choice)
{
    static constexpr EngineSpec slimRider{
        "Stock V10", "Slim Motorsports / 7.2 L V10 / Naturally aspirated", 3.55f, 0.0f, 6340, 2250,
        {{{850, 340}, {1750, 510}, {3000, 650}, {4750, 765}, {6100, 705}, {6700, 610}}},
    };
    static constexpr EngineSpec gale{
        "Stock V8", "Joeltech / 3.9 L flat-plane V8 / Naturally aspirated", 3.55f, 0.0f, 8400, 3300,
        {{{850, 200}, {2500, 300}, {4300, 380}, {6500, 453}, {8000, 478}, {8700, 456}}},
    };
    static constexpr EngineSpec slimCruiser{
        "Stock turbo I4", "Slim Motorsports / 2.0 L inline-four / Turbo gasoline", 4.20f, 1.25f, 6450, 2350,
        {{{850, 115}, {1750, 280}, {2200, 410}, {5500, 410}, {6250, 365}, {6750, 305}}},
    };
    static constexpr EngineSpec diesel{
        "Orange Autos diesel", "Orange Autos / Turbo diesel", 2.74f, 1.65f, 4200, 2050,
        {{{850, 420}, {1400, 640}, {2000, 1260}, {2850, 1420}, {3900, 1120}, {4600, 780}}},
    };
    static constexpr EngineSpec cruiserDiesel{
        "Orange Autos diesel", "Orange Autos / 2.0 L inline-four / Turbo diesel", 3.60f, 1.65f, 4200, 1950,
        {{{850, 145}, {1450, 265}, {1900, 450}, {2850, 450}, {4000, 355}, {4600, 255}}},
    };
    static constexpr EngineSpec joeltech{
        "Joeltech turbo I5", "Joeltech / 3.0 L inline-five / Turbo gasoline", 4.20f, 1.45f, 6850, 2700,
        {{{850, 155}, {1850, 355}, {2350, 545}, {5550, 545}, {6850, 445}, {7300, 380}}},
    };
    static constexpr float turbineTorque = maelstromTurbineHp * wattsPerHorsepower * 60.0f /
                                            (6.283185307f * maelstromMaxRpm);
    static constexpr EngineSpec turbine{
        "Free-power turbine", "Joeltech / Centrifugal gas turbine / 200 hp per axle assist", 1.0f, 0.0f,
        maelstromMaxRpm, maelstromIdleRpm,
        {{{maelstromIdleRpm, 0}, {19000, 24}, {27000, 75}, {35000, 139}, {43000, 213},
          {maelstromMaxRpm, turbineTorque}}},
    };
    static constexpr EngineSpec morrisMinor{
        "Morris Minor I4", "Morris Minor / Naturally aspirated inline-four", 4.22f, 0.0f, 5400, 2550,
        {{{850, 48}, {1700, 77}, {2650, 96}, {3850, 98}, {5200, 91.75f}, {5700, 79}}},
    };
    if (model == CarModel::Maelstrom) return choice == EngineChoice::MorrisMinor ? morrisMinor : turbine;
    if (choice == EngineChoice::Diesel) return model == CarModel::SlimCruiser ? cruiserDiesel : diesel;
    if (model == CarModel::SlimCruiser) return choice == EngineChoice::Joeltech ? joeltech : slimCruiser;
    return model == CarModel::Gale ? gale : slimRider;
}

float engineTorque(const EngineSpec& engine, float rpm)
{
    const auto& curve = engine.torqueCurve;
    for (std::size_t i = 1; i < curve.size(); ++i) {
        const auto& a = curve[i - 1];
        const auto& b = curve[i];
        if (rpm <= b.rpm) {
            const float t = std::clamp((rpm - a.rpm) / (b.rpm - a.rpm), 0.0f, 1.0f);
            return glm::mix(a.newtonMeters, b.newtonMeters, t);
        }
    }
    return curve.back().newtonMeters;
}

float engineHorsepower(float rpm, float torque)
{
    return rpm * torque * (6.283185307f / (60.0f * wattsPerHorsepower));
}

float peakHorsepower(const EngineSpec& engine)
{
    float power = 0.0f;
    for (std::size_t i = 1; i < engine.torqueCurve.size(); ++i) {
        const auto a = engine.torqueCurve[i - 1], b = engine.torqueCurve[i];
        const float slope = (b.newtonMeters - a.newtonMeters) / (b.rpm - a.rpm);
        const float intercept = a.newtonMeters - a.rpm * slope;
        const float rpm = slope < 0.0f ? std::clamp(-0.5f * intercept / slope, a.rpm, b.rpm) : b.rpm;
        power = std::max(power, engineHorsepower(rpm, engineTorque(engine, rpm)));
    }
    return power;
}
