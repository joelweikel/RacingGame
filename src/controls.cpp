#include "controls.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>

EM_JS(void, readControlPreferences, (char* out, int capacity), {
    try { stringToUTF8(localStorage.getItem("racinggame.controls.v1") || "", out, capacity); } catch (_) {}
});
EM_JS(void, writeControlPreferences, (const char* data), {
    try { localStorage.setItem('racinggame.controls.v1', UTF8ToString(data)); } catch (_) {}
});
#endif

#ifndef __EMSCRIPTEN__
std::filesystem::path preferencesPath(const char* filename, const char* fallback)
{
#ifdef _WIN32
    if (const wchar_t* base = _wgetenv(L"LOCALAPPDATA")) {
        return std::filesystem::path(base) / "RacingGame" / filename;
    }
#else
    if (const char* base = std::getenv("XDG_CONFIG_HOME")) {
        return std::filesystem::path(base) / "RacingGame" / filename;
    }
    if (const char* base = std::getenv("HOME")) {
        return std::filesystem::path(base) / ".config" / "RacingGame" / filename;
    }
#endif
    return fallback;
}
#endif

namespace {

constexpr int axisBase = 32;
constexpr int axis(int n, bool positive) { return axisBase + n * 2 + static_cast<int>(positive); }
constexpr int endAxis = axis(GLFW_GAMEPAD_AXIS_LAST, true);
constexpr std::array<int, actionCount> defaultKeys{
    GLFW_KEY_W, GLFW_KEY_S, GLFW_KEY_A, GLFW_KEY_D, GLFW_KEY_LEFT_SHIFT, GLFW_KEY_SPACE, GLFW_KEY_Q, GLFW_KEY_E,
    GLFW_KEY_M, GLFW_KEY_N, GLFW_KEY_R, GLFW_KEY_ESCAPE, GLFW_KEY_J, GLFW_KEY_L, GLFW_KEY_I, GLFW_KEY_K, GLFW_KEY_Z,
    GLFW_KEY_V
};
constexpr std::array<int, actionCount> defaultPad{
    axis(GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER, true), axis(GLFW_GAMEPAD_AXIS_LEFT_TRIGGER, true),
    axis(GLFW_GAMEPAD_AXIS_LEFT_X, false), axis(GLFW_GAMEPAD_AXIS_LEFT_X, true), GLFW_GAMEPAD_BUTTON_X, GLFW_GAMEPAD_BUTTON_A,
    GLFW_GAMEPAD_BUTTON_LEFT_BUMPER, GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER, GLFW_GAMEPAD_BUTTON_BACK,
    GLFW_GAMEPAD_BUTTON_Y, GLFW_GAMEPAD_BUTTON_B, GLFW_GAMEPAD_BUTTON_START,
    axis(GLFW_GAMEPAD_AXIS_RIGHT_X, false), axis(GLFW_GAMEPAD_AXIS_RIGHT_X, true),
    axis(GLFW_GAMEPAD_AXIS_RIGHT_Y, false), axis(GLFW_GAMEPAD_AXIS_RIGHT_Y, true), GLFW_GAMEPAD_BUTTON_LEFT_THUMB,
    GLFW_GAMEPAD_BUTTON_RIGHT_THUMB
};

bool down(GLFWwindow* window, int key) { return glfwGetKey(window, key) == GLFW_PRESS; }
int index(Action action) { return static_cast<int>(action); }

std::string keyName(int key)
{
    if (key >= GLFW_KEY_A && key <= GLFW_KEY_Z) return std::string(1, static_cast<char>(key));
    switch (key) {
    case GLFW_KEY_SPACE: return "Space";
    case GLFW_KEY_ESCAPE: return "Esc";
    case GLFW_KEY_LEFT_SHIFT: return "Left Shift";
    case GLFW_KEY_RIGHT_SHIFT: return "Right Shift";
    case GLFW_KEY_ENTER: return "Enter";
    case GLFW_KEY_TAB: return "Tab";
    case GLFW_KEY_LEFT: return "Left Arrow";
    case GLFW_KEY_RIGHT: return "Right Arrow";
    case GLFW_KEY_UP: return "Up Arrow";
    case GLFW_KEY_DOWN: return "Down Arrow";
    case GLFW_KEY_LEFT_CONTROL: return "Left Ctrl";
    case GLFW_KEY_RIGHT_CONTROL: return "Right Ctrl";
    case GLFW_KEY_BACKSPACE: return "Backspace";
    default:
        if (const char* name = glfwGetKeyName(key, 0)) return name;
        return "Key " + std::to_string(key);
    }
}

} // namespace

Controls::Controls(GLFWwindow* window) : window_(window), keyboard_(defaultKeys), gamepad_(defaultPad)
{
    load();
    glfwSetWindowUserPointer(window_, this);
    glfwSetKeyCallback(window_, [](GLFWwindow* win, int key, int, int event, int) {
        if (event == GLFW_PRESS && key >= GLFW_KEY_SPACE && key <= GLFW_KEY_LAST) {
            static_cast<Controls*>(glfwGetWindowUserPointer(win))->pendingKey_ = key;
        }
    });
}

void Controls::load()
{
#ifdef __EMSCRIPTEN__
    char data[512]{};
    readControlPreferences(data, sizeof(data));
    std::istringstream stream(data);
#else
    std::ifstream stream(preferencesPath("controls.cfg", "racing-controls.cfg"));
#endif
    auto keys = keyboard_;
    auto pad = gamepad_;
    std::vector<int> bindings;
    for (int binding; stream >> binding;) bindings.push_back(binding);
    // Older profiles may end before the clutch or drive mode binding.
    const auto count = bindings.size() / 2;
    if (bindings.size() % 2 != 0 || count < static_cast<std::size_t>(Action::Clutch) || count > keys.size()) return;
    for (std::size_t i = 0; i < count; ++i) {
        const int key = bindings[i];
        const int code = bindings[count + i];
        if (key < GLFW_KEY_SPACE || key > GLFW_KEY_LAST ||
            code < 0 || (code > GLFW_GAMEPAD_BUTTON_LAST && code < axisBase) || code > endAxis) return;
        keys[i] = key;
        pad[i] = code;
    }
    const auto assignMissing = [count](auto& profile, int first, int last, auto valid) {
        for (std::size_t i = count; i < profile.size(); ++i) {
            const auto end = profile.begin() + i;
            if (std::find(profile.begin(), end, profile[i]) == end) continue;
            for (int code = first; code <= last; ++code) {
                if (valid(code) && std::find(profile.begin(), end, code) == end) {
                    profile[i] = code;
                    break;
                }
            }
        }
    };
    assignMissing(keys, GLFW_KEY_A, GLFW_KEY_Z, [](int) { return true; });
    assignMissing(pad, GLFW_GAMEPAD_BUTTON_A, endAxis, [](int code) {
        return code <= GLFW_GAMEPAD_BUTTON_LAST || (code >= axisBase &&
               code != axis(GLFW_GAMEPAD_AXIS_LEFT_TRIGGER, false) && code != axis(GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER, false));
    });
    keyboard_ = keys;
    gamepad_ = pad;
}

void Controls::beginLocalSession()
{
    localSessionRouting_ = true;
    localWasConnected_.fill(false);
    localMenus_ = {};
    previousLocalMenus_ = {};
    previousLocalValues_ = {};
    localValues_ = {};
    localP1Keyboard_ = secondJoystick_ < 0;
    localP1Joystick_ = localP1Keyboard_ ? -1 : joystick_;
    localP2Joystick_ = localP1Keyboard_ ? joystick_ : secondJoystick_;
}

void Controls::endLocalSession()
{
    localSessionRouting_ = false;
    localP1Joystick_ = localP2Joystick_ = -1;
    localWasConnected_.fill(false);
    localMenus_ = {};
    previousLocalMenus_ = {};
    previousLocalValues_ = {};
    localValues_ = {};
}

void Controls::save() const
{
    std::ostringstream values;
    for (int key : keyboard_) values << key << ' ';
    for (int value : gamepad_) values << value << ' ';
#ifdef __EMSCRIPTEN__
    writeControlPreferences(values.str().c_str());
#else
    const auto path = preferencesPath("controls.cfg", "racing-controls.cfg");
    std::error_code error;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), error);
    std::ofstream file(path);
    file << values.str();
#endif
}

float Controls::gamepadValue(int code, const GLFWgamepadstate& state) const
{
    if (code < axisBase) return state.buttons[code] == GLFW_PRESS ? 1.0f : 0.0f;
    const int n = (code - axisBase) / 2;
    const float raw = state.axes[n];
    const bool positive = (code - axisBase) % 2 != 0;
    if (n >= GLFW_GAMEPAD_AXIS_LEFT_TRIGGER) {
        return positive ? std::clamp((raw + 1.0f) * 0.5f, 0.0f, 1.0f) : 0.0f;
    }
    return stickAmount(positive ? raw : -raw);
}

void Controls::poll()
{
    key_ = pendingKey_;
    pendingKey_ = GLFW_KEY_UNKNOWN;
    oldPad_ = pad_;
    // Sample each connected pad once. Preserve both assignments on reconnect
    // so the remaining driver never takes over a disconnected driver's slot.
    std::array<GLFWgamepadstate, GLFW_JOYSTICK_LAST + 1> states{};
    std::array<bool, GLFW_JOYSTICK_LAST + 1> connected{};
    for (int id = GLFW_JOYSTICK_1; id <= GLFW_JOYSTICK_LAST; ++id)
        connected[id] = glfwGetGamepadState(id, &states[id]) == GLFW_TRUE;
    auto assign = [&](int current, int other) {
        if (current >= 0 && connected[current]) return current;
        for (int id = GLFW_JOYSTICK_1; id <= GLFW_JOYSTICK_LAST; ++id)
            if (connected[id] && id != other) return id;
        return -1;
    };
    if (localSessionRouting_) {
        if (!localP1Keyboard_) localP1Joystick_ = assign(localP1Joystick_, localP2Joystick_);
        localP2Joystick_ = assign(localP2Joystick_, localP1Joystick_);
        joystick_ = localP1Joystick_;
        secondJoystick_ = localP2Joystick_;
    } else {
        joystick_ = assign(joystick_, -1);
        secondJoystick_ = assign(-1, joystick_);
    }
    GLFWgamepadstate idle{};
    idle.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER] = idle.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER] = -1.0f;
    pad_ = joystick_ >= 0 ? states[joystick_] : idle;
    secondPad_ = secondJoystick_ >= 0 ? states[secondJoystick_] : idle;
    if (joystick_ < 0) gamepadActive_ = false;
    if (key_ != GLFW_KEY_UNKNOWN) gamepadActive_ = false;
    for (int button = 0; joystick_ >= 0 && button <= GLFW_GAMEPAD_BUTTON_LAST; ++button) {
        if (pad_.buttons[button] && !oldPad_.buttons[button]) gamepadActive_ = true;
    }
    for (int i = 0; joystick_ >= 0 && i <= GLFW_GAMEPAD_AXIS_LAST; ++i) {
        if (std::abs(pad_.axes[i] - oldPad_.axes[i]) > 0.48f) gamepadActive_ = true;
    }

    previousValues_ = values_;
    for (int i = 0; i < actionCount; ++i) {
        const bool gamepadForPlayerOne = joystick_ >= 0 && !(localMultiplayer_ && localSessionRouting_ && localP1Keyboard_);
        values_[i] = down(window_, keyboard_[i]) ? 1.0f : gamepadForPlayerOne ? gamepadValue(gamepad_[i], pad_) : 0.0f;
    }
    // Arrow keys remain usable on the default keyboard driving layout.
    if (std::equal(keyboard_.begin(), keyboard_.begin() + index(Action::Clutch), defaultKeys.begin())) {
        if (down(window_, GLFW_KEY_UP)) values_[index(Action::Accelerate)] = 1.0f;
        if (down(window_, GLFW_KEY_DOWN)) values_[index(Action::Reverse)] = 1.0f;
        if (down(window_, GLFW_KEY_LEFT)) values_[index(Action::Left)] = 1.0f;
        if (down(window_, GLFW_KEY_RIGHT)) values_[index(Action::Right)] = 1.0f;
    }

    MenuInput held;
    const bool gamepadForMenu = joystick_ >= 0 && !(localMultiplayer_ && localSessionRouting_ && localP1Keyboard_);
    const auto button = [&](int code) { return gamepadForMenu && pad_.buttons[code] == GLFW_PRESS; };
    const float x = pad_.axes[GLFW_GAMEPAD_AXIS_LEFT_X], y = pad_.axes[GLFW_GAMEPAD_AXIS_LEFT_Y];
    held.up = down(window_, GLFW_KEY_UP) || button(GLFW_GAMEPAD_BUTTON_DPAD_UP) || y < -0.57f;
    held.down = down(window_, GLFW_KEY_DOWN) || button(GLFW_GAMEPAD_BUTTON_DPAD_DOWN) || y > 0.57f;
    held.left = down(window_, GLFW_KEY_LEFT) || button(GLFW_GAMEPAD_BUTTON_DPAD_LEFT) || x < -0.57f;
    held.right = down(window_, GLFW_KEY_RIGHT) || button(GLFW_GAMEPAD_BUTTON_DPAD_RIGHT) || x > 0.57f;
    held.confirm = down(window_, GLFW_KEY_ENTER) || button(GLFW_GAMEPAD_BUTTON_A);
    held.back = down(window_, GLFW_KEY_ESCAPE) || button(GLFW_GAMEPAD_BUTTON_B);
    held.reset = down(window_, GLFW_KEY_DELETE);
    held.click = glfwGetMouseButton(window_, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS;
    double mx = 0.0, my = 0.0;
    glfwGetCursorPos(window_, &mx, &my);
    held.cursor = {mx, my};
    held.mouseMoved = glm::length(held.cursor - previousMenu_.cursor) > 1.0f;
    if (held.click && !previousMenu_.click) gamepadActive_ = false;
    menu_ = {held.up && !previousMenu_.up, held.down && !previousMenu_.down,
             held.left && !previousMenu_.left, held.right && !previousMenu_.right,
             held.confirm && !previousMenu_.confirm, held.back && !previousMenu_.back,
             held.reset && !previousMenu_.reset, held.click && !previousMenu_.click,
             held.mouseMoved, held.cursor};
    menu_.horizontalHeld = static_cast<int>(held.right) - static_cast<int>(held.left);
    menu_.mouseHeld = held.click;
    previousMenu_ = held;

    if (localSessionRouting_) {
        for (int player = 0; player < 2; ++player) {
            const bool keyboardPlayer = player == 0 && localP1Keyboard_;
            const bool connected = keyboardPlayer || (player == 0 ? localP1Joystick_ : localP2Joystick_) >= 0;
            if (!connected) {
                localMenus_[player] = {};
                localValues_[player].fill(0.0f);
                previousLocalMenus_[player] = {};
                previousLocalValues_[player].fill(0.0f);
                localWasConnected_[player] = false;
                continue;
            }
            const GLFWgamepadstate& state = player == 0 ? pad_ : secondPad_;
            const auto padButton = [&](int code) { return !keyboardPlayer && state.buttons[code] == GLFW_PRESS; };
            const auto keyDown = [&](int key) { return keyboardPlayer && down(window_, key); };
            MenuInput localHeld;
            const float x = keyboardPlayer ? 0.0f : state.axes[GLFW_GAMEPAD_AXIS_LEFT_X];
            const float y = keyboardPlayer ? 0.0f : state.axes[GLFW_GAMEPAD_AXIS_LEFT_Y];
            localHeld.up = keyDown(GLFW_KEY_UP) || padButton(GLFW_GAMEPAD_BUTTON_DPAD_UP) || y < -0.57f;
            localHeld.down = keyDown(GLFW_KEY_DOWN) || padButton(GLFW_GAMEPAD_BUTTON_DPAD_DOWN) || y > 0.57f;
            localHeld.left = keyDown(GLFW_KEY_LEFT) || padButton(GLFW_GAMEPAD_BUTTON_DPAD_LEFT) || x < -0.57f;
            localHeld.right = keyDown(GLFW_KEY_RIGHT) || padButton(GLFW_GAMEPAD_BUTTON_DPAD_RIGHT) || x > 0.57f;
            localHeld.confirm = keyDown(GLFW_KEY_ENTER) || padButton(GLFW_GAMEPAD_BUTTON_A);
            localHeld.back = keyDown(GLFW_KEY_ESCAPE) || padButton(GLFW_GAMEPAD_BUTTON_B);
            if (!localWasConnected_[player]) previousLocalMenus_[player] = localHeld;
            const auto& previous = previousLocalMenus_[player];
            localMenus_[player] = {localHeld.up && !previous.up, localHeld.down && !previous.down,
                localHeld.left && !previous.left, localHeld.right && !previous.right,
                localHeld.confirm && !previous.confirm, localHeld.back && !previous.back,
                false, false, false, {0.0f, 0.0f}};
            localMenus_[player].horizontalHeld = static_cast<int>(localHeld.right) - static_cast<int>(localHeld.left);
            previousLocalMenus_[player] = localHeld;
            previousLocalValues_[player] = localWasConnected_[player] ? localValues_[player] : std::array<float, actionCount>{};
            for (int i = 0; i < actionCount; ++i) {
                localValues_[player][i] = keyboardPlayer ? (down(window_, keyboard_[i]) ? 1.0f : 0.0f)
                    : gamepadValue(gamepad_[i], state);
            }
            if (!localWasConnected_[player]) previousLocalValues_[player] = localValues_[player];
            localWasConnected_[player] = true;
        }
    }
}

bool Controls::localPressed(int player, Action action) const
{
    const int p = player == 0 ? 0 : 1;
    const int i = index(action);
    return localSessionRouting_ && localValues_[p][i] > 0.55f && previousLocalValues_[p][i] <= 0.55f;
}

DriveInput Controls::drive() const
{
    const float accelerate = values_[index(Action::Accelerate)];
    const float reverse = values_[index(Action::Reverse)];
    const bool launch = accelerate > 0.5f && reverse > 0.5f;
    return {launch ? accelerate : accelerate - reverse,
            values_[index(Action::Left)] - values_[index(Action::Right)],
            values_[index(Action::Brake)] > 0.5f, values_[index(Action::Handbrake)] > 0.5f,
            values_[index(Action::Clutch)] > 0.5f, launch};
}

DriveInput Controls::keyboardDrive() const
{
    const auto value = [&](Action action) { return down(window_, keyboard_[index(action)]) ? 1.0f : 0.0f; };
    const float accelerate = value(Action::Accelerate) || down(window_, GLFW_KEY_UP) ? 1.0f : 0.0f;
    const float reverse = value(Action::Reverse) || down(window_, GLFW_KEY_DOWN) ? 1.0f : 0.0f;
    const bool launch = accelerate > 0.5f && reverse > 0.5f;
    return {launch ? accelerate : accelerate - reverse,
            (value(Action::Left) || down(window_, GLFW_KEY_LEFT) ? 1.0f : 0.0f) -
            (value(Action::Right) || down(window_, GLFW_KEY_RIGHT) ? 1.0f : 0.0f),
            value(Action::Brake) > 0.5f, value(Action::Handbrake) > 0.5f,
            value(Action::Clutch) > 0.5f, launch};
}

DriveInput Controls::firstGamepadDrive() const
{
    const auto value = [&](Action action) { return joystick_ >= 0 ? gamepadValue(gamepad_[index(action)], pad_) : 0.0f; };
    const float accelerate = value(Action::Accelerate), reverse = value(Action::Reverse);
    const bool launch = accelerate > 0.5f && reverse > 0.5f;
    return {launch ? accelerate : accelerate - reverse, value(Action::Left) - value(Action::Right),
            value(Action::Brake) > 0.5f, value(Action::Handbrake) > 0.5f, value(Action::Clutch) > 0.5f, launch};
}

DriveInput Controls::secondDrive() const
{
    const bool connected = localSessionRouting_ ? localP2Joystick_ >= 0 : secondJoystick_ >= 0 || joystick_ >= 0;
    const GLFWgamepadstate& state = secondJoystick_ >= 0 ? secondPad_ : pad_;
    const auto value = [&](Action action) { return connected ? gamepadValue(gamepad_[index(action)], state) : 0.0f; };
    const float accelerate = value(Action::Accelerate);
    const float reverse = value(Action::Reverse);
    const bool launch = accelerate > 0.5f && reverse > 0.5f;
    return {launch ? accelerate : accelerate - reverse,
            value(Action::Left) - value(Action::Right), value(Action::Brake) > 0.5f,
            value(Action::Handbrake) > 0.5f, value(Action::Clutch) > 0.5f, launch};
}

void Controls::setMouseLook(bool enabled)
{
    if (!enabled && mouseLook_ && glfwGetInputMode(window_, GLFW_CURSOR) == GLFW_CURSOR_DISABLED) {
        glfwSetInputMode(window_, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }
    mouseLook_ = enabled;
}

bool Controls::gamepadBackHeld() const
{
    return joystick_ >= 0 && pad_.buttons[GLFW_GAMEPAD_BUTTON_B] == GLFW_PRESS;
}

glm::vec2 Controls::localLook(int player) const
{
    const auto& values = localValues_[player];
    return {values[index(Action::LookRight)] - values[index(Action::LookLeft)],
            values[index(Action::LookDown)] - values[index(Action::LookUp)]};
}

glm::vec2 Controls::look() const
{
    return {values_[index(Action::LookRight)] - values_[index(Action::LookLeft)],
            values_[index(Action::LookDown)] - values_[index(Action::LookUp)]};
}

bool Controls::justPressed(Action action) const
{
    const int i = index(action);
    return values_[i] > 0.55f && previousValues_[i] <= 0.55f;
}

std::string Controls::binding(int action, bool controller) const
{
    if (!controller) return keyName(keyboard_[action]);
    constexpr std::array<const char*, 15> names{
        "A", "B", "X", "Y", "L", "R", "-", "+", "Home", "L Stick Click", "R Stick Click",
        "D-Pad Up", "D-Pad Right", "D-Pad Down", "D-Pad Left"
    };
    constexpr std::array<const char*, 12> axes{
        "L Stick Left", "L Stick Right", "L Stick Up", "L Stick Down",
        "R Stick Left", "R Stick Right", "R Stick Up", "R Stick Down", "ZL", "ZL", "ZR", "ZR"
    };
    const int code = gamepad_[action];
    return code < axisBase ? names[code] : axes[code - axisBase];
}

bool Controls::capture(int action, bool controller)
{
    int code = key_;
    auto& profile = controller ? gamepad_ : keyboard_;
    if (controller) {
        code = -1;
        if (joystick_ < 0) return false;
        if (oldPad_.buttons[GLFW_GAMEPAD_BUTTON_B] && !gamepadBackHeld()) {
            code = GLFW_GAMEPAD_BUTTON_B;
        }
        for (int value = 0; value <= endAxis; ++value) {
            if (code >= 0) break;
            if (value == GLFW_GAMEPAD_BUTTON_B || (value > GLFW_GAMEPAD_BUTTON_LAST && value < axisBase) ||
                gamepadValue(value, pad_) < 0.72f || gamepadValue(value, oldPad_) > 0.56f) continue;
            code = value;
            break;
        }
    }
    if (code < 0) return false;
    const auto other = std::find(profile.begin(), profile.end(), code);
    if (other != profile.end()) std::swap(*other, profile[action]);
    profile[action] = code;
    save();
    return true;
}

void Controls::resetBindings(bool controller)
{
    if (controller) gamepad_ = defaultPad;
    else keyboard_ = defaultKeys;
    save();
}
