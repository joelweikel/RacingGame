#pragma once

#include "driving.hpp"
#include "lap_timer.hpp"
#include "ui_draw.hpp"

#include <string>
#include <string_view>

UiBox driveModeButton(const UiDraw& ui);
std::string formatLapTime(double time);
void drawLapTimes(UiDraw& ui, const LapTimes& times);
void drawHud(UiDraw& ui, const CarState& car, CarModel model, std::string_view course,
             std::string_view pauseKey, bool active, float time = 0.0f, bool modeHovered = false);

void drawInstruments(UiDraw& ui, glm::vec2 corner, const CarState& car, CarModel model, bool active, float time);
