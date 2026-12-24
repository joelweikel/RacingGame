#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

struct Vertex {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec2 uv{0.0f};
};

enum class LightControl { Always, Headlamp, Night, Brake };
enum class CarPart { Always, HoodIntake, Wing, StockWing, Splitter, Gasoline, Diesel };
enum class EngineChoice { Stock, Diesel, Joeltech, MorrisMinor };

struct CarSetup {
    glm::ivec3 paint{-1}; // -1 uses the authored color. Custom channels use sRGB bytes.
    bool hoodIntake = false;
    bool wing = false;
    bool splitter = false;
    EngineChoice engine = EngineChoice::Stock;

    bool isDiesel() const { return engine == EngineChoice::Diesel; }

    bool shows(CarPart part) const;
};

struct Surface {
    glm::vec3 color{0.5f};
    glm::vec3 emission{0.0f};
    float metallic = 0.0f;
    float roughness = 0.65f;
    float clearcoat = 0.0f;
    float clearcoatRoughness = 0.17f;
    float opacity = 1.0f;
    float refractionIndex = 0.0f;
    float lensTint = 0.28f;
    float foliageTransmission = 0.0f;
    LightControl lightControl = LightControl::Always;
    bool paint = false;
    bool thinLens = false;
    bool window = false;
};

struct MeshPart {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    Surface surface;
    bool mirrorAcrossBody = false;
    CarPart carPart = CarPart::Always;
    struct Image {
        int width = 0;
        int height = 0;
        std::vector<unsigned char> rgba;
    };
    std::shared_ptr<const Image> baseColor;
    float alphaFactor = 1.0f;
    float alphaCutoff = -1.0f;
};

enum class CarModel { SlimRider, Gale, SlimCruiser, Maelstrom };
inline constexpr std::size_t carModelCount = 4;
inline constexpr float wattsPerHorsepower = 745.7f;
inline constexpr float maelstromTurbineHp = 2009.0f;
inline constexpr float maelstromMotorHp = 200.0f;
inline constexpr float maelstromIdleRpm = 11000.0f;
inline constexpr float maelstromMaxRpm = 50000.0f;

constexpr bool isTurbine(CarModel model, EngineChoice engine)
{
    return model == CarModel::Maelstrom && engine == EngineChoice::Stock;
}

struct TorquePoint {
    float rpm;
    float newtonMeters;
};

struct CarSpec {
    std::string_view name;
    const char* assetFile;
    float wheelbase;
    float wheelInset;
    float mass;
    glm::vec3 inertia; // Yaw, pitch, roll.
    float centerOfGravityHeight;
    float frontWeightFraction;
    float rearDriveFraction;
    float frontLateralGrip;
    bool onDemandAwd = false;
    float springScale = 1.0f;
};

struct EngineSpec {
    std::string_view name;
    std::string_view details;
    float finalDrive;
    float boostBar;
    float upshiftRpm;
    float downshiftRpm;
    std::array<TorquePoint, 6> torqueCurve;
};

struct CarAsset {
    std::vector<MeshPart> body;
    std::vector<MeshPart> wheel;
    std::vector<MeshPart> brakeDisc;
    std::vector<MeshPart> brakeCaliper;
    glm::mat4 wheelTransform{1.0f};
    struct Exhaust {
        glm::vec3 position;
        glm::vec3 direction;
    };
    std::vector<Exhaust> gasolineExhaust;
    std::vector<Exhaust> dieselExhaust;
    // Front left, front right, rear left, rear right.
    std::array<glm::vec3, 4> hubs{};
    std::array<glm::vec3, 2> headlights{};
    std::array<glm::vec3, 2> taillights{};
    float wheelRadius = 0.0f;
    float wheelHalfWidth = 0.0f;
    float groundHeight = 0.0f;
    CarModel model = CarModel::SlimRider;
};

const CarSpec& carSpec(CarModel model);
const EngineSpec& engineSpec(CarModel model, EngineChoice choice = EngineChoice::Stock);
std::vector<EngineChoice> engineChoices(CarModel model);
float intakeMultiplier(CarModel model, const CarSetup& setup);
float engineTorque(const EngineSpec& engine, float rpm);
float engineHorsepower(float rpm, float torque);
float peakHorsepower(const EngineSpec& engine);
inline constexpr float intakeTorqueMultiplier = 1.03f;
std::vector<CarModel> availableCars(const std::filesystem::path& assets);
std::shared_ptr<const MeshPart::Image> loadTrackPoster(const std::filesystem::path& path);
CarAsset loadCar(const std::filesystem::path& path, CarModel model = CarModel::SlimRider);
CarAsset loadGameCar(const std::filesystem::path& assets, CarModel model);
std::array<std::vector<MeshPart>, 3> loadZoneCharacters(const std::filesystem::path& path);
inline constexpr std::size_t slimWalkFrameCount = 40;
inline constexpr double slimWalkFrameRate = 24.0;
using SlimWalkFrames = std::array<std::vector<MeshPart>, slimWalkFrameCount>;
SlimWalkFrames loadSlimWalk(const std::filesystem::path& path);
