#pragma once

#include "controls.hpp"
#include "local_garage.hpp"
#include "renderer.hpp"
#include "ui_draw.hpp"

enum class Screen { Splash, Main, Cars, Maps, Settings, Drive, Pause, Garage, LocalGarage };

std::string_view courseName(Course course);

class Menu {
public:
    Menu(CarModel initialModel, const std::filesystem::path& assets);
    void update(Controls& controls, glm::vec2 cursor, float dt);
    void draw(UiDraw& ui, const Controls& controls) const;
    SceneView scene(const UiDraw& ui, int width, int height) const;
    CarModel displayedCar() const;
    CarModel playerCar() const { return multiplayer_ ? local.players[0].model : selectedCar_; }
    LocalGarage local;
    const CarSetup& setup(CarModel model) const { return setups_[static_cast<std::size_t>(model)]; }
    const ChaseCamera& garageCamera() const { return garageCamera_; }
    const GraphicsSettings& graphics() const { return graphics_; }
    void setGarageAsset(const CarAsset& asset);
    Course course() const { return course_; }
    Screen screen() const { return screen_; }
    bool takeRaceStart();
    bool multiplayer() const { return multiplayer_; }
    void drawLocalRace(UiDraw&, const Controls&, const LocalSession&) const;
    float time() const { return time_; }

private:
    enum class SettingsTab { Controls, Graphics, Credits };

    void open(Screen screen);
    void transition(Screen screen, glm::vec2 origin);
    UiBox option(int index) const;
    int count() const;
    void updateSettings(Controls& controls, glm::vec2 cursor);
    void drawSettings(UiDraw& ui, const Controls& controls) const;
    void saveGraphics() const;
    bool updateGarage(const MenuInput& input, glm::vec2 cursor, float dt, bool activated);
    void drawGarage(UiDraw& ui, bool pad) const;
    void saveGarage() const;

    Screen screen_ = Screen::Splash, pending_ = Screen::Splash, settingsReturn_ = Screen::Main;
    CarModel selectedCar_;
    Course course_ = Course::TestGrid;
    std::vector<CarModel> cars_;
    bool controllerBindings_ = true, startingRace_ = false, multiplayer_ = false;
    bool mapStartOpen_ = false, mapStartFocused_ = true;
    int focus_ = 0, capture_ = -1;
    float time_ = 0.0f, entered_ = 0.0f, rippleAt_ = -10.0f, cancelHeld_ = 0.0f;
    glm::vec2 rippleOrigin_{0.0f};
    std::array<CarSetup, carModelCount> setups_{};
    SettingsTab settingsTab_ = SettingsTab::Controls;
    GraphicsSettings graphics_;
    std::vector<std::vector<std::string>> credits_;
    int creditPage_ = 0;
    glm::ivec3 stockPaint_{128};
    std::array<bool, 3> garageParts_{};
    bool dieselAvailable_ = false;
    ChaseCamera garageCamera_{2.34f, -0.065f};
    glm::vec2 orbitCursor_{0.0f};
    bool orbitDragging_ = false;
    int dragPaint_ = -1;
    float paintRepeat_ = 0.0f;
};
