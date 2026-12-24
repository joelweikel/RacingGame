#include "hud.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace {

constexpr glm::vec4 ink{0.018f, 0.018f, 0.021f, 1.0f};
constexpr glm::vec4 graphite{0.12f, 0.12f, 0.13f, 1.0f};
constexpr glm::vec4 white{0.98f, 0.99f, 1.0f, 1.0f};
constexpr glm::vec4 muted{0.76f, 0.78f, 0.81f, 1.0f};
constexpr glm::vec4 red{1.0f, 0.18f, 0.24f, 1.0f};
constexpr glm::vec4 dimRed{0.35f, 0.055f, 0.075f, 1.0f};
constexpr glm::vec4 pale{0.88f, 0.94f, 0.97f, 1.0f};
constexpr glm::vec4 navy{0.035f, 0.12f, 0.29f, 1.0f};
constexpr glm::vec4 electricBlue{0.06f, 0.39f, 1.0f, 1.0f};
constexpr glm::vec4 violet{0.60f, 0.30f, 1.0f, 1.0f};
constexpr glm::vec4 crimson{0.82f, 0.04f, 0.19f, 1.0f};
constexpr glm::vec4 coral{1.0f, 0.36f, 0.32f, 1.0f};
constexpr glm::vec4 gaugeTrack{0.16f, 0.20f, 0.28f, 1.0f};
constexpr auto display = UiFont::Display;
constexpr float pi = 3.1415926536f;

glm::vec2 dialPoint(float angle)
{
    return {std::cos(angle), std::sin(angle)};
}

template <typename Position>
void gaugeParticles(UiDraw& ui, float fill, float time, float thickness, Position position)
{
    constexpr int count = 67;
    for (int i = 0; i < count; ++i) {
        const float seed = glm::fract(std::sin((i + 1.0f) * 12.9898f) * 43758.5453f);
        const float progress = glm::fract(i / static_cast<float>(count) + time * (0.023f + 0.12f * seed));
        if (progress > fill) continue;
        const float edgeFade = glm::smoothstep(0.0f, 0.025f, std::min(progress, fill - progress));
        const float shimmer = 0.5f + 0.5f * std::sin(time * (2.8f + 2.0f * seed) + i * 2.4f);
        const auto p = position(progress, (seed - 0.5f) * thickness * 0.69f);
        const float radius = std::min(1.7f, thickness * 0.18f) * (0.40f + 0.60f * seed);
        const glm::vec2 x(radius, 0), y(0, radius);
        const float alpha = edgeFade * (0.18f + 0.75f * shimmer);
        if (seed > 0.72f) {
            ui.poly({p - x * 2.0f, p - y * 2.0f, p + x * 2.0f, p + y * 2.0f}, glm::vec4(pale.r, pale.g, pale.b, alpha * 0.20f));
        }
        ui.poly({p - x, p - y, p + x, p + y}, glm::vec4(1.0f, 1.0f, 1.0f, alpha));
    }
}

void gaugeArc(UiDraw& ui, glm::vec2 center, float radius, float thickness, float fill,
              glm::vec4 from, glm::vec4 to, float time)
{
    const auto point = [&](float progress, float offset) {
        return center + dialPoint(pi * (1.0f + progress)) * (radius + offset);
    };
    ui.arc(center, glm::vec2(radius), pi, 2.0f * pi, thickness, gaugeTrack);
    ui.circle(point(0.0f, 0.0f), thickness * 0.5f, gaugeTrack);
    ui.circle(point(1.0f, 0.0f), thickness * 0.5f, gaugeTrack);
    if (fill <= 0.0f) return;
    const auto tip = glm::mix(from, to, fill);
    ui.arcGradient(center, glm::vec2(radius), pi, pi * (1.0f + fill), thickness, from, tip);
    ui.circle(point(0.0f, 0.0f), thickness * 0.5f, from);
    ui.circle(point(fill, 0.0f), thickness * 0.5f, tip);
    gaugeParticles(ui, fill, time, thickness, point);
    ui.circle(point(fill, 0.0f), thickness * 0.30f, glm::mix(tip, white, 0.70f));
}

void frame(UiDraw& ui, UiBox b, float radius, bool light)
{
    ui.rounded({b.x, b.y + 4, b.w, b.h}, radius, {0.014f, 0.017f, 0.023f, 0.24f});
    ui.beveled(b, radius, light ? white : graphite, light ? glm::vec4(0.93f, 0.96f, 0.98f, 1) : ink,
               light ? glm::vec4(1) : muted * glm::vec4(0.52f, 0.52f, 0.52f, 1),
               light ? glm::vec4(0.59f, 0.68f, 0.74f, 1) : ink);
}

void indicators(UiDraw& ui, UiBox view, std::string_view course, std::string_view car,
                std::string_view pauseKey, bool active, bool gale)
{
    const float x = view.x + 24, y = view.y + 26;
    const auto label = gale ? ink : white;
    frame(ui, {x, y, std::max(189.f, ui.measure(course,26,display)+30.f), 59}, 12, gale);
    ui.text(course, {x + 15, y + 5}, 26, label, display);
    ui.text(car, {x + 16, y + 34}, 16, gale ? ink : muted);
    if (active) {
        const float keyWidth = ui.measure(pauseKey, 16);
        const float w = keyWidth + ui.measure("Pause", 16) + 34;
        const float left = view.x + view.w - 24 - w;
        frame(ui, {left, y, w, 33}, 9, gale);
        ui.text(pauseKey, {left + 12, y + 7}, 16, gale ? ink : uiAccentBlue);
        ui.text("Pause", {left + 22 + keyWidth, y + 7}, 16, label);
    }
}

void galeHud(UiDraw& ui, glm::vec2 corner, const CarState& car, const EngineSpec& spec, std::string_view speed, float time)
{
    constexpr glm::vec2 size{338, 145};
    const auto p = corner - size;
    frame(ui, {p.x, p.y, size.x, size.y}, 16, true);
    constexpr auto speedFont = UiFont::SpectralSpeed;
    constexpr float speedSize = 89.0f;
    ui.text(speed, p + glm::vec2(18, -2), speedSize, navy, speedFont);
    ui.text("MPH", p + glm::vec2(24 + ui.measure(speed, speedSize, speedFont), 54), 17, ink);
    ui.line(p + glm::vec2(189, 16), p + glm::vec2(189, 79), 1, {0.57f, 0.62f, 0.67f, 0.55f});
    ui.text("GEAR", p + glm::vec2(208, 20), 16, ink);
    ui.text(car.gear < 0 ? "R" : std::to_string(car.gear), p + glm::vec2(278, 13), 54, ink, display);
    ui.text(car.automatic ? "AUTO" : "MANUAL", p + glm::vec2(208, 45), 16, ink);
    if (car.brakeLights) {
        ui.circle(p + glm::vec2(212, 75), 3, red);
        ui.text("BRAKE", p + glm::vec2(221, 66), 14, ink);
    }

    const float revs = std::clamp(car.rpm / spec.torqueCurve.back().rpm, 0.0f, 1.0f);
    const UiBox track{p.x + 18, p.y + 92, 302, 12};
    ui.rounded(track, track.h * 0.5f, {0.76f, 0.81f, 0.85f, 1.0f});
    if (revs > 0.0f) {
        const auto tip = glm::mix(electricBlue, violet, revs);
        ui.roundedGradient({track.x, track.y, track.w * revs, track.h}, track.h * 0.5f, electricBlue, tip, true);
        const auto point = [&](float progress, float offset) {
            return glm::vec2(track.x + track.w * progress, track.y + track.h * 0.5f + offset);
        };
        gaugeParticles(ui, revs, time, track.h, point);
        if (track.w * revs >= track.h) {
            ui.circle(point(revs - track.h * 0.5f / track.w, 0.0f), track.h * 0.30f, glm::mix(tip, white, 0.78f));
        }
    }
    const int rpm = static_cast<int>(car.rpm / 50.0f) * 50;
    ui.text(std::to_string(rpm) + " RPM", p + glm::vec2(18, 113), 18, ink);
    if (car.rpm >= spec.upshiftRpm && car.gear > 0 && car.gear < highestGear) {
        ui.text("SHIFT", p + glm::vec2(276, 113), 17, ink);
    }
}

constexpr glm::vec2 maelstromDialCenter{239, 120};

void maelstromPanel(UiDraw& ui, glm::vec2 p)
{
    static const auto outline = [] {
        std::vector<glm::vec2> points;
        const auto arc = [&](glm::vec2 center, float radius, float from, float to, int steps) {
            for (int i = 0; i <= steps; ++i) {
                points.push_back(center + radius * dialPoint(glm::mix(from, to, static_cast<float>(i) / steps)));
            }
        };
        arc(maelstromDialCenter, 115, pi + 0.32f, 2.0f * pi, 56);
        arc({334, 176}, 20, 0, pi * 0.5f, 12);
        arc({24, 176}, 20, pi * 0.5f, pi, 12);
        arc({22, 128}, 18, pi, pi * 1.5f, 12);
        const glm::vec2 shoulder{96, 110}, control{122, 110};
        for (int i = 0; i < 12; ++i) {
            const float t = i / 12.0f;
            points.push_back(glm::mix(glm::mix(shoulder, control, t), glm::mix(control, points.front(), t), t));
        }
        return points;
    }();
    static const auto innerOutline = [] {
        std::vector<glm::vec2> points;
        points.reserve(outline.size());
        const auto inward = [](glm::vec2 edge) { return glm::normalize(glm::vec2(-edge.y, edge.x)); };
        for (std::size_t i = 0; i < outline.size(); ++i) {
            const auto& point = outline[i];
            const auto n0 = inward(point - outline[(i + outline.size() - 1) % outline.size()]);
            const auto n1 = inward(outline[(i + 1) % outline.size()] - point);
            const auto bisector = glm::normalize(n0 + n1);
            points.push_back(point + bisector * (2.2f / glm::dot(bisector, n1)));
        }
        return points;
    }();
    constexpr glm::vec2 inside{224, 148};
    const auto fill = [&](const auto& contour, glm::vec2 offset, glm::vec4 color) {
        const glm::vec2 origin = p + offset;
        auto previous = contour.back();
        for (const auto& point : contour) {
            ui.poly({origin + inside, origin + previous, origin + point}, color);
            previous = point;
        }
    };
    fill(outline, {0, 4}, {0.02f, 0.025f, 0.043f, 0.35f});
    fill(outline, {0, 0}, white);
    fill(innerOutline, {0, 0}, {0.055f, 0.073f, 0.112f, 1.0f});
}

void maelstromHud(UiDraw& ui, glm::vec2 corner, const CarState& car, const EngineSpec& spec,
                  std::string_view speed, bool turbine, bool ev, float time)
{
    const auto p = corner - glm::vec2(354, 196);
    maelstromPanel(ui, p);
    const float rpm = ev ? 0.0f : turbine ? glm::mix(maelstromIdleRpm, maelstromMaxRpm, car.turbineSpool) : car.rpm;
    const float revs = std::clamp(rpm / spec.torqueCurve.back().rpm, 0.0f, 1.0f);
    const float hp = turbine || ev ? car.electricHorsepower : 0.0f;
    const float assist = std::clamp(hp / (2.0f * maelstromMotorHp), 0.0f, 1.0f);
    const auto center = p + maelstromDialCenter;
    gaugeArc(ui, center, 101, 6, assist, electricBlue, violet, time);
    gaugeArc(ui, center, 85, 13, revs, crimson, coral, time);

    const auto label = [&](std::string_view value, float x, float y, float size, glm::vec4 color, UiFont font = UiFont::Label) {
        ui.text(value, p + glm::vec2(x - ui.measure(value, size, font) * 0.5f, y), size, color, font);
    };
    const auto rpmLabel = std::to_string(std::lround(rpm / 50.0f) * 50);
    const auto powerLabel = std::to_string(std::lround(100.0f * assist)) + "%";
    label(turbine || ev ? "GAS RPM" : "ENGINE RPM", 201, 75, 13, ev ? muted : coral);
    label("ELEC POWER", 276, 75, 13, hp > 0.0f ? glm::vec4(0.50f, 0.69f, 1.0f, 1.0f) : muted);
    label(ev ? "OFF" : std::string_view(rpmLabel), 201, 90, 26, white, display);
    label(turbine || ev ? std::string_view(powerLabel) : "OFF", 276, 90, 26, white, display);
    ui.line(p + glm::vec2(239, 77), p + glm::vec2(239, 111), 1, gaugeTrack);
    ui.line(p + glm::vec2(164, 126), p + glm::vec2(314, 126), 1, gaugeTrack);
    label(speed, 239, 129, 49, white, UiFont::SpectralSpeed);
    label("MPH", 239, 175, 14, muted);

    const std::string gear = car.gear < 0 ? "R" : turbine || ev ? "D" : std::to_string(car.gear);
    ui.text("GEAR", p + glm::vec2(21, 117), 13, muted);
    ui.text(gear, p + glm::vec2(19, 130), 40, white, display);
    ui.text(ev ? "ELECTRIC" : turbine ? "HYBRID" : car.automatic ? "AUTO" : "MANUAL", p + glm::vec2(58, 126), 14, white);
    ui.circle(p + glm::vec2(61, 153), 2.6f, car.brakeLights ? red : muted * 0.5f);
    ui.text("BRAKE", p + glm::vec2(68, 146), 12, car.brakeLights ? coral : muted);
    ui.line(p + glm::vec2(127, 116), p + glm::vec2(127, 178), 1, gaugeTrack);
    if (car.launchStaged) {
        ui.text("LAUNCH STAGED", p + glm::vec2(21, 171), 13, pale);
    } else if (car.clutchDisengaged) {
        ui.text("CLUTCH OPEN", p + glm::vec2(21, 171), 13, pale);
    } else if (!turbine && car.rpm >= spec.upshiftRpm && car.gear > 0 && car.gear < highestGear) {
        ui.text("SHIFT", p + glm::vec2(21, 171), 13, coral);
    }
}

void tachometer(UiDraw& ui, glm::vec2 center, const CarState& car, const EngineSpec& spec, bool active)
{
    constexpr float start = pi * 0.75f, sweep = pi * 1.5f;
    const int thousands = static_cast<int>(std::ceil(spec.torqueCurve.back().rpm / 1000.0f));
    const float scale = thousands * 1000.0f;
    const float redline = start + sweep * (spec.upshiftRpm / scale);
    const float angle = start + sweep * std::clamp(car.rpm / scale, 0.0f, 1.0f);

    ui.circle(center + glm::vec2(0, 4), 95, {0.015f, 0.015f, 0.02f, 0.32f});
    ui.circle(center, 95, dimRed);
    ui.circle(center, 92, graphite);
    ui.circle(center, 87, ink);
    ui.arc(center, {81, 81}, start, start + sweep, 4, dimRed);
    ui.arc(center, {81, 81}, redline, start + sweep, 4, red);
    ui.arc(center, {81, 81}, start, angle, 4, red);

    constexpr int ticksPerMark = 4;
    const int tickCount = thousands * ticksPerMark;
    for (int i = 0; i <= tickCount; ++i) {
        const float tickAngle = start + sweep * (static_cast<float>(i) / tickCount);
        const auto direction = dialPoint(tickAngle);
        const bool major = i % ticksPerMark == 0;
        const auto color = tickAngle >= redline ? red : muted;
        ui.line(center + direction * (major ? 66.0f : 70.0f), center + direction * 76.0f, major ? 2.0f : 1.0f, color);
        if (major) {
            const auto digit = std::to_string(i / ticksPerMark);
            const auto label = center + direction * 54.0f;
            ui.text(digit, label - glm::vec2(ui.measure(digit, 21, display) * 0.5f, 11), 21, white, display);
        }
    }
    const auto direction = dialPoint(angle);
    const glm::vec2 normal{-direction.y, direction.x};
    ui.poly({center - direction * 10.0f + normal * 3.2f, center + direction * 73.0f,
             center - direction * 10.0f - normal * 3.2f}, red);
    ui.circle(center, 8, red);
    ui.circle(center, 3.5f, ink);
    const std::string gear = car.gear < 0 ? "R" : std::to_string(car.gear);
    ui.text(gear, center - glm::vec2(6, -16), 25, white, display);
    ui.text("RPM x1000", center - glm::vec2(27, -60), 14, muted);
    if (active) ui.bloom({center.x - 4, center.y - 4, 8, 8}, {red.r, red.g, red.b, 0.24f});
}

void digitalSpeed(UiDraw& ui, glm::vec2 p, std::string_view speed)
{
    constexpr std::array<unsigned, 10> digits{0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    constexpr std::array<UiBox, 7> segments{{
        {4, 0, 21, 4}, {25, 4, 4, 17}, {25, 25, 4, 17}, {4, 42, 21, 4},
        {0, 25, 4, 17}, {0, 4, 4, 17}, {4, 21, 21, 4}
    }};
    constexpr int places = 3;
    for (int i = 0; i < places; ++i) {
        const int digit = i - (places - static_cast<int>(speed.size()));
        const unsigned lit = digit < 0 ? 0 : digits[speed[digit] - '0'];
        for (std::size_t j = 0; j < segments.size(); ++j) {
            auto segment = segments[j];
            segment.x += p.x + i * 36.0f;
            segment.y += p.y;
            ui.rounded(segment, 1.4f, (lit & (1u << j)) ? red : glm::vec4(0.17f, 0.029f, 0.041f, 1));
        }
    }
}

void slimHud(UiDraw& ui, glm::vec2 corner, const CarState& car, const EngineSpec& spec, std::string_view speed, bool active)
{
    const auto p = corner - glm::vec2(170, 148);
    frame(ui, {p.x, p.y, 170, 120}, 15, false);
    ui.rounded({p.x + 17, p.y + 15, 137, 60}, 8, {0.055f, 0.018f, 0.024f, 1});
    digitalSpeed(ui, p + glm::vec2(35, 22), speed);
    ui.text("MPH", p + glm::vec2(112, 78), 19, white, display);
    ui.text(car.automatic ? "AUTO" : "MANUAL", p + glm::vec2(20, 94), 14, muted);
    if (car.brakeLights) {
        ui.text("BRAKE", p + glm::vec2(109, 96), 13, red);
    } else if (car.rpm >= spec.upshiftRpm && car.gear > 0 && car.gear < highestGear) {
        ui.text("SHIFT", p + glm::vec2(111, 96), 13, red);
    }
    tachometer(ui, corner - glm::vec2(244, 96), car, spec, active);
}

} // namespace

UiBox driveModeButton(const UiDraw& ui)
{
    const auto view = ui.viewportBounds();
    return {view.x + 24.0f, view.y + 93.0f, 218.0f, 34.0f};
}

std::string formatLapTime(double time)
{
    if (time <= 0.0) return "--:--.---";
    const auto ms = static_cast<long long>(std::llround(time * 1000.0));
    const auto seconds = std::to_string(100 + (ms / 1000) % 60).substr(1);
    const auto fraction = std::to_string(1000 + ms % 1000).substr(1);
    return std::to_string(ms / 60000) + ":" + seconds + "." + fraction;
}

void drawLapTimes(UiDraw& ui, const LapTimes& times)
{
    const auto view = ui.viewportBounds();
    const float x = view.x + view.w - 234.0f, y = view.y + 24.0f;
    frame(ui, {x, y, 210, 73}, 10, false);
    ui.text("LAST LAP", {x + 12, y + 12}, 16, muted);
    ui.text("FASTEST LAP", {x + 12, y + 42}, 16, muted);
    const auto last = formatLapTime(times.last), fastest = formatLapTime(times.fastest);
    ui.text(last, {x + 197 - ui.measure(last, 22, display), y + 8}, 22, white, display);
    ui.text(fastest, {x + 197 - ui.measure(fastest, 22, display), y + 38}, 22, white, display);
}

void drawHud(UiDraw& ui, const CarState& car, CarModel model, std::string_view course,
             std::string_view pauseKey, bool active, float time, bool modeHovered)
{
    const auto view = ui.viewportBounds();
    const glm::vec2 corner{view.x + view.w - 25, view.y + view.h - 25};
    const bool gale = model == CarModel::Gale;
    const bool maelstrom = model == CarModel::Maelstrom;
    indicators(ui, view, course, carSpec(model).name, pauseKey, active, gale || maelstrom);
    const auto button = driveModeButton(ui);
    const auto mode = driveModeName(driveMode(model, car));
    const bool light = gale || maelstrom;
    frame(ui, button, 9, light);
    if (modeHovered) ui.rounded(button, 9, {0.16f, 0.50f, 0.98f, 0.23f});
    const auto buttonText = light ? navy : white;
    ui.text("Drive mode", {button.x + 11, button.y + 8}, 14, light ? ink : muted);
    ui.text(mode, {button.x + button.w - 27 - ui.measure(mode, 16), button.y + 7}, 16, buttonText);
    if (active) {
        const glm::vec2 tip{button.x + button.w - 11, button.center().y};
        ui.line(tip - glm::vec2(4, 4), tip, 1.5f, buttonText);
        ui.line(tip, tip + glm::vec2(-4, 4), 1.5f, buttonText);
    }
    drawInstruments(ui, corner, car, model, active, time);
}

void drawInstruments(UiDraw& ui, glm::vec2 corner, const CarState& car, CarModel model, bool active, float time)
{
    const auto& spec = engineSpec(model, car.setup.engine);
    const auto mph = std::min(999L, std::lround(glm::length(car.velocity) * metersPerSecondToMph));
    const auto speed = std::to_string(mph);
    const bool gale = model == CarModel::Gale;
    const bool maelstrom = model == CarModel::Maelstrom;
    const bool turbine = isTurbine(model, car.setup.engine);
    const bool ev = electricOnly(model, car);
    if (maelstrom) maelstromHud(ui, corner, car, spec, speed, turbine, ev, time);
    else if (gale) galeHud(ui, corner, car, spec, speed, time);
    else slimHud(ui, corner, car, spec, speed, active);
    if (spec.boostBar > 0.0f) {
        const glm::vec2 position = corner - glm::vec2(gale ? 175.0f : 166.0f, gale ? 163.0f : 178.0f);
        const auto tenths = static_cast<int>(std::lround(car.boost * 10.0f));
        ui.rounded({position.x - 8, position.y - 4, 172, 26}, 6, {0.02f, 0.025f, 0.035f, 0.88f});
        ui.text("BOOST  " + std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + " BAR",
                position, 17, white);
    }
    if (car.clutchDisengaged && !maelstrom) {
        const glm::vec2 position = corner - glm::vec2(gale ? 164.0f : 162.0f, spec.boostBar > 0.0f ? 210.0f : 178.0f);
        ui.rounded({position.x - 8, position.y - 4, 170, 28}, 6, ink);
        ui.text(car.launchStaged ? "LAUNCH STAGED" : "CLUTCH DISENGAGED", position, 17, white);
    }
}
