#pragma once

#include "driving.hpp"
#include "ui_draw.hpp"

#include <string_view>

UiBox driveModeButton(const UiDraw& ui);
void drawHud(UiDraw& ui, const CarState& car, CarModel model, std::string_view course,
             std::string_view pauseKey, bool active, float time = 0.0f, bool modeHovered = false);
