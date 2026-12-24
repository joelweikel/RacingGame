#include "lap_timer.hpp"

#include "controls.hpp"

#include <chrono>
#include <fstream>
#include <iomanip>
#include <limits>
#include <optional>
#include <sstream>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
EM_JS(void, readLapPreferences, (char* out, int capacity), {
    try { stringToUTF8(localStorage.getItem("racinggame.laps.v1") || "", out, capacity); } catch (_) {}
});
EM_JS(void, writeLapPreferences, (const char* data), {
    try { localStorage.setItem("racinggame.laps.v1", UTF8ToString(data)); } catch (_) {}
});
#endif

namespace {

void saveTimes(const std::array<LapTimes, 2>& records)
{
    std::ostringstream data;
    data << std::setprecision(std::numeric_limits<double>::max_digits10);
    for (const auto& time : records) data << time.last << ' ' << time.fastest << '\n';
#ifdef __EMSCRIPTEN__
    writeLapPreferences(data.str().c_str());
#else
    const auto path = preferencesPath("laps.ini", "racinggame-laps.ini");
    std::error_code error;
    if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), error);
    auto temporary = path;
    temporary += "." + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".tmp";
    std::ofstream file(temporary);
    file << data.str();
    file.close();
    if (file) {
        std::filesystem::rename(temporary, path, error);
        if (!error) return;
    }
    std::filesystem::remove(temporary, error);
#endif
}

} // namespace

void LapTimer::load()
{
#ifdef __EMSCRIPTEN__
    char data[256]{};
    readLapPreferences(data, sizeof(data));
    std::istringstream file(data);
#else
    std::ifstream file(preferencesPath("laps.ini", "racinggame-laps.ini"));
#endif
    for (auto& time : records_) {
        LapTimes stored;
        if (file >> stored.last >> stored.fastest && std::isfinite(stored.last) && std::isfinite(stored.fastest) &&
            stored.last >= 0.0 && stored.last <= 86400.0 &&
            stored.fastest >= 0.0 && stored.fastest <= 86400.0) time = stored;
    }
}

void LapTimer::save() const { saveTimes(records_); }
