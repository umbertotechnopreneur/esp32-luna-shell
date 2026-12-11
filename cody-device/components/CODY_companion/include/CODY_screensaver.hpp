#pragma once

#include <array>
#include <cstdint>
#include "CODY_scene.hpp"
#include "CODY_settings.hpp"

namespace LUNASHELL { struct ClockSnapshot; }

namespace CODY {

enum class ScreensaverPhase : uint8_t { Disabled, Waiting, Visible };

// Device-owned overlay state; animation never reports activity to the power owner.
struct ScreensaverModel {
    ScreensaverPhase phase = ScreensaverPhase::Disabled;
    int64_t eligible_since_us = -1;
    int64_t started_at_us = 0;
    uint32_t frame = 0;
    esp_err_t settings_error = ESP_OK;
    uint16_t delay_seconds = kScreensaverDefaultDelaySeconds;
    bool show_clock = true;
};

inline constexpr int64_t kScreensaverDelayUs = static_cast<int64_t>(kScreensaverDefaultDelaySeconds) * 1000000LL;
inline constexpr int64_t kScreensaverFrameUs = 40000;

// Small persistent raster cache, owned by the display worker in PSRAM.
struct ScreensaverPresentation {
    static constexpr uint16_t kGrid = 65;
    std::array<uint16_t, kGrid * kGrid> pixels{};
    std::array<char, 32> date{};
    std::array<char, 6> time{};
    CODY2D::TextLine date_line{};
    CODY2D::TextLine time_line{};
    uint16_t minute = 1440;
    uint8_t month = 0;
    uint8_t day = 0;
    uint8_t weekday = 0;
    uint32_t frame = 0;
    uint32_t revision = 0;
    uint32_t readout_revision = 0;
    bool valid = false;
    bool show_clock = true;
};

// model: Retained device state, including the current optional-settings error.
// eligible: Only an unobstructed dashboard can enter the saver.
// last_interaction_us: Actual touch, shake or lifecycle activity timestamp.
// now_us: Current monotonic time, independent of the animated view.
// admit_entry: The underlying surface has finished its visible transition to rest.
// Exception: Retains genuine snapshot/preference errors and disables this optional overlay.
void update_screensaver(ScreensaverModel &model, bool eligible,
    int64_t last_interaction_us, int64_t now_us, bool admit_entry = true);

// model: Retained overlay state to dismiss without changing the dashboard route.
// now_us: Actual interaction or lifecycle timestamp; never called for animation frames.
void dismiss_screensaver(ScreensaverModel &model, int64_t now_us);

// model: Immutable active animation state from the device model.
// clock: Aged local civil time from the same dashboard snapshot as the status icons.
// presentation: Persistent grid and clock text retained until the full display frame retires.
// content: Receives the borrowed globe and readout with their full damage bounds.
// Exception: Returns invalid phase or exhausted revision; no dynamic allocation.
esp_err_t prepare_screensaver(const ScreensaverModel &model, const LUNASHELL::ClockSnapshot &clock,
    ScreensaverPresentation &presentation, SceneContent &content);

// presentation: Current screensaver state, including the clock-dependent globe position.
// Exception: None.
DamageRect screensaver_globe_damage(const ScreensaverPresentation &presentation);

} // namespace CODY
