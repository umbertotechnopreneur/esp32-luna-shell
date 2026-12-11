#include "CODY_screensaver.hpp"

#include <algorithm>
#include <cstdio>
#include <limits>
#include "CODY_typography.hpp"
#include "CODY_ui_components.hpp"
#include "LUNASHELL_clock.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "esp_log.h"

namespace CODY {
namespace {
constexpr int16_t kGlobeLeft = 105;
constexpr int16_t kGlobeTop = 47;
constexpr uint16_t kExtent = 256;
constexpr int16_t kGlobeOnlyTop = (466 - kExtent) / 2;
constexpr CODY2D::Rect kDateBounds{43, 305, 380, 38};
constexpr CODY2D::Rect kTimeBounds{133, 347, 200, 50};
constexpr std::array<const char *, 7> kWeekdays{"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
constexpr std::array<const char *, 12> kMonths{"January", "February", "March", "April", "May", "June", "July",
    "August", "September", "October", "November", "December"};
constexpr int kSubpixel = 16;
constexpr unsigned kScale = 4;
static_assert(kExtent == (ScreensaverPresentation::kGrid - 1U) * kScale,
    "The display extent must exactly repeat the grid cells");
constexpr std::array<int8_t, 32> kWave{
    0, 25, 49, 71, 90, 106, 117, 125, 127, 125, 117, 106, 90, 71, 49, 25,
    0, -25, -49, -71, -90, -106, -117, -125, -127, -125, -117, -106, -90, -71, -49, -25};

// No parameters: immutable smooth radial opacity, replacing any per-frame blur pass.
constexpr std::array<uint8_t, 256> make_falloff()
{
    std::array<uint8_t, 256> values{};
    for (uint32_t index = 0; index < values.size(); ++index) {
        const uint32_t remaining = 255U - index;
        values[index] = static_cast<uint8_t>((remaining * remaining + 127U) / 255U);
    }
    return values;
}
constexpr auto kFalloff = make_falloff();

// phase: Orbital phase in twenty-fifths of an 8-bit step, wrapping every cycle.
int wave(uint32_t phase)
{
    phase %= 256U * 25U;
    const auto index = phase / 200U;
    const int fraction = static_cast<int>(phase % 200U);
    return (kWave[index] * (200 - fraction) + kWave[(index + 1U) & 31U] * fraction) / 200;
}

// frame: Monotonic animation frame since the saver became visible.
unsigned glow_percent(uint32_t frame)
{
    constexpr uint32_t rest_frames = 2000000U / kScreensaverFrameUs;
    constexpr uint32_t pulse_frames = 6000000U / kScreensaverFrameUs;
    const uint32_t cycle_frame = frame % (rest_frames + pulse_frames);
    if (cycle_frame < rest_frames) return 50U;

    // Squaring the positive half-wave eases into and out of the pause at minimum intensity.
    const int amplitude = wave((cycle_frame - rest_frames) * 3200U / pulse_frames);
    return 50U + static_cast<unsigned>((50 * amplitude * amplitude + 127 * 127 / 2) / (127 * 127));
}

struct Lobe { int x; int y; int radius; uint8_t red; uint8_t green; uint8_t blue; };

// frame: Bounded animation phase; all operations are integer and all storage is persistent.
// pixels: Receives the small RGB565 field, later enlarged by repeating its cells.
void paint_grid(uint32_t frame, std::array<uint16_t, ScreensaverPresentation::kGrid * ScreensaverPresentation::kGrid> &pixels)
{
    const uint32_t phase = (frame % 800U) * 8U;
    const int drift_x = wave(phase) * (2 * kSubpixel) / 127;
    const int drift_y = wave(phase + 64U * 25U) * (2 * kSubpixel) / 127;
    const uint32_t orbit = phase * 2U;
    const unsigned glow = glow_percent(frame);
    const Lobe lobes[] = {
        {32 * kSubpixel + drift_x + wave(orbit) * (5 * kSubpixel) / 127,
         32 * kSubpixel + drift_y + wave(orbit + 64U * 25U) * (5 * kSubpixel) / 127, 25 * kSubpixel, 35, 145, 220},
        {32 * kSubpixel + drift_x + wave(orbit + 85U * 25U) * (5 * kSubpixel) / 127,
         32 * kSubpixel + drift_y + wave(orbit + 149U * 25U) * (5 * kSubpixel) / 127, 24 * kSubpixel, 160, 45, 180},
        {32 * kSubpixel + drift_x + wave(orbit + 170U * 25U) * (5 * kSubpixel) / 127,
         32 * kSubpixel + drift_y + wave(orbit + 234U * 25U) * (5 * kSubpixel) / 127, 23 * kSubpixel, 30, 155, 120},
    };
    for (int y = 0; y < ScreensaverPresentation::kGrid; ++y) {
        for (int x = 0; x < ScreensaverPresentation::kGrid; ++x) {
            uint32_t red = 0, green = 0, blue = 0;
            for (const auto &lobe : lobes) {
                const int dx = x * kSubpixel - lobe.x;
                const int dy = y * kSubpixel - lobe.y;
                const int radius_squared = lobe.radius * lobe.radius;
                const int distance = dx * dx + dy * dy;
                if (distance >= radius_squared) continue;
                const uint32_t alpha = kFalloff[static_cast<size_t>(distance * 255 / radius_squared)];
                red += lobe.red * alpha;
                green += lobe.green * alpha;
                blue += lobe.blue * alpha;
            }
            red = (std::min<uint32_t>(255U, red / 255U) * glow + 50U) / 100U;
            green = (std::min<uint32_t>(255U, green / 255U) * glow + 50U) / 100U;
            blue = (std::min<uint32_t>(255U, blue / 255U) * glow + 50U) / 100U;
            pixels[static_cast<size_t>(y) * ScreensaverPresentation::kGrid + x] =
                static_cast<uint16_t>(((red >> 3U) << 11U) | ((green >> 2U) << 5U) | (blue >> 3U));
        }
    }
}

// state: Immutable persistent grid borrowed through frame retirement.
// strip: Driver-owned RGB565 tile with its actual stride and byte order.
// first_row: Logical top coordinate of this tile.
// first_column: Logical left coordinate of this tile.
// Exception: Returns invalid raster storage; the callback never allocates or submits DMA.
esp_err_t draw_rows(const void *state, CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    if (state == nullptr || strip.pixels == nullptr || strip.stride < strip.width ||
        strip.height == 0 || static_cast<size_t>(strip.stride) * strip.height > strip.pixel_capacity ||
        !CODY2D::valid_rgb565_byte_order(strip.byte_order)) return ESP_ERR_INVALID_ARG;
    const auto &view = *static_cast<const ScreensaverPresentation *>(state);
    const auto &pixels = view.pixels;
    if (view.show_clock) {
        auto error = CODY2D::draw_text_rows(view.date_line, view.date_line.text.length, strip, first_row, first_column);
        if (error == ESP_OK && view.time_line.valid)
            error = CODY2D::draw_text_rows(view.time_line, view.time_line.text.length, strip, first_row, first_column);
        if (error != ESP_OK) return error;
    }
    const auto globe_top = view.show_clock ? kGlobeTop : kGlobeOnlyTop;
    const int top = std::max<int>(first_row, globe_top);
    const int bottom = std::min<int>(first_row + strip.height, globe_top + kExtent);
    const int left = std::max<int>(first_column, kGlobeLeft);
    const int right = std::min<int>(first_column + strip.width, kGlobeLeft + kExtent);
    if (top >= bottom || left >= right) return ESP_OK;
    for (int y = top; y < bottom; ++y) {
        const unsigned dy = static_cast<unsigned>(y - globe_top);
        const size_t source_row = (dy / kScale) * ScreensaverPresentation::kGrid;
        auto *destination = strip.pixels + static_cast<size_t>(y - first_row) * strip.stride + (left - first_column);
        // Reuse the expanded row when a tile contains multiple rows of one grid cell.
        if (y > top && dy % kScale != 0) {
            std::copy_n(destination - strip.stride, right - left, destination);
            continue;
        }
        for (int x = left; x < right;) {
            const unsigned dx = static_cast<unsigned>(x - kGlobeLeft);
            const int run = std::min<int>(right - x, kScale - dx % kScale);
            const auto color = CODY2D::rgb565_native_to_stored(pixels[source_row + dx / kScale], strip.byte_order);
            std::fill_n(destination + (x - left), run, color);
            x += run;
        }
    }
    return ESP_OK;
}

// clock: Canonical local calendar from the snapshot owner.
// Exception: None. Impossible dates and stale or unavailable readings share the empty clock state.
bool has_local_time(const LUNASHELL::ClockSnapshot &clock)
{
    if (!LUNASHELL::clock_observation_current(clock) || clock.local_year < 2020 || clock.local_year > 9999 ||
        clock.local_month < 1 || clock.local_month > 12 || clock.local_weekday >= kWeekdays.size() ||
        clock.local_minute >= 1440 || clock.local_second >= 60) return false;
    constexpr uint8_t days[]{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = clock.local_year % 4 == 0 && (clock.local_year % 100 != 0 || clock.local_year % 400 == 0);
    return clock.local_day >= 1 && clock.local_day <= days[clock.local_month - 1] + (clock.local_month == 2 && leap);
}

// clock: Calendar fields already projected through the configured time zone.
// available: Whether those fields are current and within the supported local calendar.
// view: Persistent label text and prepared glyphs borrowed until retirement.
// Exception: Propagates glyph or formatting errors without substituting a plausible date or time.
esp_err_t prepare_readout(const LUNASHELL::ClockSnapshot &clock, bool available, ScreensaverPresentation &view)
{
    const char *date = "Time unavailable";
    view.time_line = {};
    if (available) {
        const int length = std::snprintf(view.date.data(), view.date.size(), "%s %u %s", kWeekdays[clock.local_weekday],
            static_cast<unsigned>(clock.local_day), kMonths[clock.local_month - 1]);
        if (length <= 0 || static_cast<size_t>(length) >= view.date.size()) return ESP_ERR_INVALID_SIZE;
        date = view.date.data();
        if (std::snprintf(view.time.data(), view.time.size(), "%02u:%02u", static_cast<unsigned>(clock.local_minute / 60),
                static_cast<unsigned>(clock.local_minute % 60)) != 5) return ESP_ERR_INVALID_SIZE;
        const auto error = UI::prepare_text(Typography::monospace_large(), view.time.data(), kTimeBounds,
            Theme::text_bright, view.time_line, view.time.size() - 1);
        if (error != ESP_OK) return error;
    }
    return UI::prepare_text(Typography::system(), date, kDateBounds, Theme::text_bright, view.date_line, view.date.size() - 1);
}
} // namespace

// model: Persistent state only; dismissing never changes the retained dashboard route.
// now_us: Genuine input/lifecycle time from the caller.
void dismiss_screensaver(ScreensaverModel &model, int64_t now_us)
{
    model.phase = ScreensaverPhase::Waiting;
    model.eligible_since_us = now_us;
    model.started_at_us = 0;
}

// model: Device-owned state and optional preference failure.
// eligible: True only for a visible dashboard without a blocking overlay.
// last_interaction_us: Last real interaction, not the last repaint.
// now_us: Monotonic observation time.
// admit_entry: The underlying surface has finished its visible transition to rest.
// Exception: Logs changed original read errors and disables the optional saver on failure.
void update_screensaver(ScreensaverModel &model, bool eligible, int64_t last_interaction_us, int64_t now_us,
                        bool admit_entry)
{
    LUNASHELL::CodyOptionsObservation observed{};
    auto error = LUNASHELL::DeviceSnapshotService::instance().readCodyOptionsObservation(observed);
    if (error == ESP_OK) error = observed.preferences.screensaver_error;
    const bool available = error == ESP_OK && observed.preferences.screensaver_valid;
    if (error != model.settings_error && error != ESP_OK) {
        ESP_LOGW("CODY_screensaver", "Screensaver preference unavailable (%s)", esp_err_to_name(error));
    }
    model.settings_error = error;
    const auto &preferences = observed.preferences;
    model.show_clock = !preferences.screensaver_clock_valid || preferences.screensaver_clock_error != ESP_OK ||
        preferences.screensaver_clock_enabled;
    const auto delay = preferences.screensaver_delay_seconds;
    const bool delay_valid = preferences.screensaver_delay_valid && preferences.screensaver_delay_error == ESP_OK &&
        delay >= kScreensaverMinDelaySeconds && delay <= kScreensaverMaxDelaySeconds;
    model.delay_seconds = delay_valid ? delay : kScreensaverDefaultDelaySeconds;
    if (!available || !preferences.screensaver_enabled || !eligible || now_us < 0) {
        model.phase = available && preferences.screensaver_enabled
            ? ScreensaverPhase::Waiting : ScreensaverPhase::Disabled;
        model.eligible_since_us = -1;
        return;
    }
    if (model.eligible_since_us < 0 || now_us < model.eligible_since_us) model.eligible_since_us = now_us;
    const int64_t idle_since = std::max(model.eligible_since_us, last_interaction_us);
    const int64_t delay_us = static_cast<int64_t>(model.delay_seconds) * 1000000LL;
    if ((!admit_entry && model.phase != ScreensaverPhase::Visible) ||
        now_us < idle_since || now_us - idle_since < delay_us) {
        model.phase = ScreensaverPhase::Waiting;
        return;
    }
    if (model.phase != ScreensaverPhase::Visible) {
        model.started_at_us = now_us;
        model.phase = ScreensaverPhase::Visible;
    }
    model.frame = static_cast<uint32_t>((now_us - model.started_at_us) / kScreensaverFrameUs);
}

// model: Immutable animation phase, supplied by the device model.
// clock: Aged calendar from the same model; missing hardware observations have an empty clock.
// presentation: Persistent grid and readout; each is prepared only when its visible values change.
// content: Receives bounds including the globe and both readout rows.
// Exception: Returns invalid state or revision exhaustion, without dynamic allocation.
esp_err_t prepare_screensaver(const ScreensaverModel &model, const LUNASHELL::ClockSnapshot &clock,
    ScreensaverPresentation &presentation, SceneContent &content)
{
    if (model.phase != ScreensaverPhase::Visible) return ESP_ERR_INVALID_STATE;
    const bool available = model.show_clock && has_local_time(clock);
    const bool readout_changed = !presentation.valid || presentation.show_clock != model.show_clock ||
        (model.show_clock && (available ?
            (presentation.minute != clock.local_minute || presentation.month != clock.local_month ||
             presentation.day != clock.local_day || presentation.weekday != clock.local_weekday) :
            presentation.minute != 1440));
    const bool globe_changed = !presentation.valid || presentation.frame != model.frame;
    if (readout_changed || globe_changed) {
        if (presentation.revision == std::numeric_limits<uint32_t>::max()) return ESP_ERR_INVALID_STATE;
        if (readout_changed) {
            if (model.show_clock) {
                const auto error = prepare_readout(clock, available, presentation);
                if (error != ESP_OK) return error;
            } else {
                presentation.date_line = {};
                presentation.time_line = {};
            }
            presentation.show_clock = model.show_clock;
            presentation.minute = available ? clock.local_minute : 1440;
            presentation.month = clock.local_month;
            presentation.day = clock.local_day;
            presentation.weekday = clock.local_weekday;
        }
        if (globe_changed) paint_grid(model.frame, presentation.pixels);
        presentation.frame = model.frame;
        presentation.valid = true;
        ++presentation.revision;
        if (readout_changed) presentation.readout_revision = presentation.revision;
    }
    content = {};
    content.bounds = {43, kGlobeTop, 423, kTimeBounds.y + kTimeBounds.height};
    content.state = &presentation;
    content.revision = presentation.revision;
    content.draw_rows = draw_rows;
    return ESP_OK;
}

// presentation: Current globe position depends on whether the clock is visible.
// Exception: None.
DamageRect screensaver_globe_damage(const ScreensaverPresentation &presentation)
{
    const auto top = static_cast<uint16_t>(presentation.show_clock ? kGlobeTop : kGlobeOnlyTop);
    return {kGlobeLeft, top, kGlobeLeft + kExtent, static_cast<uint16_t>(top + kExtent)};
}
} // namespace CODY
