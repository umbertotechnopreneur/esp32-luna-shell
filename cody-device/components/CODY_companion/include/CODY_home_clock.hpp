#pragma once

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include "CODY2D_paths.hpp"
#include "CODY_flip_face.hpp"
#include "CODY_screen_content.hpp"
#include "CODY_typography.hpp"
#include "CODY_ui_components.hpp"
#include "LUNASHELL_device_snapshot.hpp"

namespace CODY {

enum class HomeMode : uint8_t { Mascot, Meter, Clock };

inline constexpr CODY2D::Rect kHomeModeChoices[]{
    {93, 129, 280, 66}, {93, 211, 280, 66}, {93, 293, 280, 66}};

struct HomeModePicker {
    std::array<CODY2D::CapsuleControl, 3> choices{};
    CODY2D::TextLine title{};
    CODY2D::TextLine error{};
    CODY2D::TextLine meter_notice_title{};
    CODY2D::TextLine meter_notice_detail{};
    CODY2D::CapsuleControl meter_notice{};
    uint32_t revision = 0;
    HomeMode selected = HomeMode::Mascot;
    uint16_t accent = 0;
    bool failed = false;
    bool meter_unavailable = false;
};

// state: Retained mode picker with three prepared choices.
// strip: Borrowed RGB565 display tile.
// row: Logical top of the tile.
// column: Logical left of the tile.
// Exception: Propagates native text and icon errors.
inline esp_err_t draw_home_mode_picker(const void *state, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const auto &view = *static_cast<const HomeModePicker *>(state);
    auto error = CODY2D::draw_text_rows(view.title, view.title.text.length, strip, row, column);
    for (const auto &choice : view.choices) {
        if (error == ESP_OK) error = UI::draw_text_action(choice, strip, row, column, 16);
    }
    if (error == ESP_OK && view.error.valid)
        error = CODY2D::draw_text_rows(view.error, view.error.text.length, strip, row, column);
    if (error == ESP_OK && view.meter_unavailable) {
        error = CODY2D::draw_capsule_rows(view.meter_notice, strip, row, column);
        for (const auto *line : {&view.meter_notice_title, &view.meter_notice_detail}) {
            if (error == ESP_OK) error = CODY2D::draw_text_rows(*line, line->text.length, strip, row, column);
        }
    }
    return error;
}

// view: Display-owned mode picker.
// selected: Current home mode.
// failed: Last selection could not be saved.
// meter_unavailable: Displays the dismissible connection notice over the picker.
// accent: Active theme for the mode buttons.
// content: Destination for the prepared screen.
// Exception: Propagates layout and scene attachment errors.
inline esp_err_t prepare_home_mode_picker(HomeModePicker &view, HomeMode selected, bool failed,
    bool meter_unavailable, uint16_t accent, SceneContent &content)
{
    namespace Colors = UI::ElectricBlue;
    if (view.revision == 0 || view.selected != selected || view.failed != failed ||
        view.meter_unavailable != meter_unavailable || view.accent != accent) {
        auto error = UI::prepare_text(Typography::system(), "Mode", {93, 73, 280, 34}, Colors::ink, view.title, 4);
        constexpr const char *names[]{"Mascot", "Meter", "Clock"};
        for (size_t index = 0; error == ESP_OK && index < view.choices.size(); ++index) {
            const auto tone = index == static_cast<size_t>(selected) ? UI::ButtonTone::Primary :
                UI::ButtonTone::Secondary;
            error = UI::prepare_filled_button(view.choices[index], Typography::system(), names[index],
                kHomeModeChoices[index], tone, accent, true);
        }
        view.error = {};
        if (error == ESP_OK && failed)
            error = UI::prepare_text(Typography::secondary(), "Mode not saved", {93, 367, 280, 22},
                UI::Palette::warning, view.error, 14);
        if (error == ESP_OK && meter_unavailable) {
            view.meter_notice = CODY2D::CapsuleControl{{93, 197, 280, 94}};
            view.meter_notice.corner_radius = 13;
            view.meter_notice.top_color = Colors::surface;
            view.meter_notice.bottom_color = Colors::canvas;
            view.meter_notice.border_color = accent ? accent : UI::Palette::muted;
            error = UI::prepare_text(Typography::system(), "Meter unavailable", {103, 209, 260, 31},
                Colors::ink, view.meter_notice_title, 17);
            if (error == ESP_OK)
                error = UI::prepare_text(Typography::secondary(), "Codex is not connected.", {103, 245, 260, 27},
                    UI::Palette::muted, view.meter_notice_detail, 23);
        }
        if (error != ESP_OK) return error;
        view.selected = selected;
        view.failed = failed;
        view.meter_unavailable = meter_unavailable;
        view.accent = accent;
        if (++view.revision == 0) ++view.revision;
    }
    return ScreenContent::attach(content, {93, 73, 373, 389}, &view, view.revision, draw_home_mode_picker, {});
}

inline int home_mode_at(const HomeModePicker &view, CODY2D::Point point)
{
    for (size_t index = 0; index < view.choices.size(); ++index) {
        if (CODY2D::capsule_contains(view.choices[index], point)) return static_cast<int>(index);
    }
    return -1;
}

inline constexpr int kClockCenter = 233;
inline constexpr int kClockTileGap = 3;
inline constexpr int kClockDateGap = 9;
inline constexpr size_t kClockMaxWeekday = 9;
inline constexpr size_t kClockMaxDay = 2;
inline constexpr size_t kClockMaxMonth = 9;
inline constexpr CODY2D::Rect kClockWeekdayTile{0, 100, 38, 38};
inline constexpr CODY2D::Rect kClockDateTile{0, 160, 34, 34};
inline constexpr CODY2D::Rect kClockDrums[]{{74, 259, 65, 65}, {150, 259, 65, 65},
    {251, 259, 65, 65}, {327, 259, 65, 65}};
inline constexpr const char *kClockWeekdays[]{"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday",
    "Friday", "Saturday"};
inline constexpr const char *kClockMonths[]{"January", "February", "March", "April", "May", "June",
    "July", "August", "September", "October", "November", "December"};
inline constexpr auto kClockCharacters = [] {
    std::array<std::array<char, 2>, 36> characters{};
    for (size_t i = 0; i < 10; ++i) characters[i][0] = static_cast<char>('0' + i);
    for (size_t i = 0; i < 26; ++i) characters[10 + i][0] = static_cast<char>('A' + i);
    return characters;
}();

// count: Number of visible characters in this word or number.
// tile_width: Width of each character plate, excluding the gutter.
// Exception: None. An empty group occupies no space.
inline constexpr int clock_group_width(size_t count, int tile_width)
{
    return UI::CellStrip{static_cast<uint16_t>(tile_width), 0, kClockTileGap}.extent(count);
}

inline constexpr int kClockMaxDateWidth = clock_group_width(kClockMaxDay, kClockDateTile.width) +
    kClockDateGap + clock_group_width(kClockMaxMonth, kClockDateTile.width);
inline constexpr int kClockDateLeft = kClockCenter - kClockMaxDateWidth / 2;
static_assert([] {
    constexpr int usable_radius = 229;
    const auto fits = [](int left, int top, int right, int bottom) {
        for (int x : {left, right}) {
            for (int y : {top, bottom}) {
                const auto dx = x - kClockCenter;
                const auto dy = y - kClockCenter;
                if (dx * dx + dy * dy > usable_radius * usable_radius) return false;
            }
        }
        return true;
    };
    for (const auto bounds : kClockDrums) {
        if (bounds.width < bounds.height || !fits(bounds.x, bounds.y, bounds.x + bounds.width,
            bounds.y + bounds.height)) return false;
    }
    for (const std::string_view name : kClockWeekdays) if (name.size() > kClockMaxWeekday) return false;
    for (const std::string_view name : kClockMonths) if (name.size() > kClockMaxMonth) return false;
    constexpr int weekday_width = clock_group_width(kClockMaxWeekday, kClockWeekdayTile.width);
    constexpr int weekday_left = kClockCenter - weekday_width / 2;
    return kClockWeekdayTile.width >= kClockWeekdayTile.height && kClockDateTile.width >= kClockDateTile.height &&
        kClockDateTile.y + kClockDateTile.height < 203 &&
        fits(weekday_left, kClockWeekdayTile.y, weekday_left + weekday_width,
            kClockWeekdayTile.y + kClockWeekdayTile.height) &&
        fits(kClockDateLeft, kClockDateTile.y, kClockDateLeft + kClockMaxDateWidth,
            kClockDateTile.y + kClockDateTile.height);
}(), "Clock character tiles must fit the display chord and reserve the navigation slots");
inline constexpr int64_t kClockRollDurationUs = 300'000;

template <size_t Capacity>
struct ClockGlyphGroup {
    std::array<CODY2D::TextLine, Capacity> lines{};
    size_t count = 0;
};

struct ClockCalendar {
    ClockGlyphGroup<kClockMaxWeekday> weekday{};
    ClockGlyphGroup<kClockMaxDay> day{};
    ClockGlyphGroup<kClockMaxMonth> month{};
};

struct HomeClockView {
    CODY2D::TextLine annotation{};
    ClockCalendar calendar{};
    ClockCalendar previous_calendar{};
    std::array<char, 11> zone_text{};
    std::array<uint8_t, 4> digits{};
    std::array<uint8_t, 4> previous{};
    int64_t epoch = 0;
    int64_t roll_started_us = 0;
    uint32_t revision = 0;
    uint32_t calendar_key = 0;
    uint16_t accent = 0;
    uint16_t minute = 0;
    int16_t utc_offset = INT16_MIN;
    uint8_t roll = 0;
    bool time_valid = false;
    bool calendar_rolling = false;
};

// value: One numeric character for the rolling time display.
// shift: Signed vertical offset of this value in the aperture.
// viewport: Complete logical aperture, used to center the digits.
// tile: Native destination already intersected with the aperture.
// color: Semantic native RGB565 foreground.
// Exception: Preserves the first failed segment raster operation.
inline esp_err_t draw_clock_number(uint8_t value, int shift, CODY2D::Rect viewport,
    const UI::ClippedTile &tile, uint16_t color)
{
    constexpr uint8_t segments[]{0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    constexpr CODY2D::Vec2 ends[][2]{
        {{.12f, 0.f}, {.88f, 0.f}}, {{1.f, .07f}, {1.f, .43f}}, {{1.f, .57f}, {1.f, .93f}},
        {{.12f, 1.f}, {.88f, 1.f}}, {{0.f, .57f}, {0.f, .93f}}, {{0.f, .07f}, {0.f, .43f}},
        {{.12f, .5f}, {.88f, .5f}}};
    constexpr float digit_width = 27.f;
    constexpr float height = 46.f;
    const float x = viewport.x + (viewport.width - digit_width) / 2.f;
    const float y = viewport.y + (viewport.height - height) / 2.f + shift;
    auto bits = segments[value];
    for (const auto &segment : ends) {
        const bool visible = (bits & 1U) != 0;
        bits >>= 1U;
        if (!visible) continue;
        const auto from = segment[0], to = segment[1];
        const auto error = CODY2D::stroke_rows(tile.strip, tile.row,
            {x + from.x * digit_width, y + from.y * height},
            {x + to.x * digit_width, y + to.y * height}, 6.5f, color, tile.column);
        if (error != ESP_OK) return error;
    }
    return ESP_OK;
}

// current: Display-owned prepared characters in logical slot order.
// previous: Retained characters from the previous day in the same slot order.
// progress: Shared calendar roll progress, zero for a settled row.
// first: Current bounds of the first plate.
// backwards: Count day digits outwards from the units digit at the calendar gap.
// strip: Borrowed RGB565 display tile.
// row: Logical top of the display tile.
// column: Logical left of the display tile.
// Exception: Preserves the first failed character raster operation.
template <size_t Capacity>
inline esp_err_t draw_clock_group(const ClockGlyphGroup<Capacity> &current, const ClockGlyphGroup<Capacity> &previous,
    int progress, CODY2D::Rect first, bool backwards, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const size_t old_count = progress == 0 ? 0 : previous.count;
    const UI::CellStrip cells{first.width, first.height, kClockTileGap};
    const CODY2D::Point origin{static_cast<int16_t>(first.x), static_cast<int16_t>(first.y)};
    for (size_t i = 0; i < std::max(current.count, old_count); ++i) {
        const auto bounds = cells.slot(origin, i, backwards);
        const auto error = FlipFace::draw_rolling_character(i < current.count ? &current.lines[i] : nullptr,
            i < old_count ? &previous.lines[i] : nullptr, progress, bounds, strip, row, column);
        if (error != ESP_OK) return error;
    }
    return ESP_OK;
}

// current: Final row origin in logical coordinates.
// previous: Row origin before the rollover.
// progress: Shared calendar roll progress.
// Exception: None. The row remains stationary while extra plates retire or appear.
inline int clock_row_origin(int current, int previous, int progress)
{
    if (progress == 0) return current;
    const int move = FlipFace::roll_phase(progress, FlipFace::kRollPhase, FlipFace::kRollSteps - FlipFace::kRollPhase);
    return previous + (current - previous) * move / FlipFace::kRollSteps;
}

// view: Display-owned calendar and retained previous values.
// strip: Borrowed RGB565 display tile.
// row: Logical top of the display tile.
// column: Logical left of the display tile.
// Exception: Preserves the first failed calendar raster operation.
inline esp_err_t draw_clock_calendar(const HomeClockView &view, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const auto &current = view.calendar;
    const auto &previous = view.previous_calendar;
    const int progress = view.calendar_rolling ? view.roll : 0;
    const auto weekday_x = [](const ClockCalendar &calendar) {
        return kClockCenter - clock_group_width(calendar.weekday.count, kClockWeekdayTile.width) / 2;
    };
    const auto day_end = [](const ClockCalendar &calendar) {
        const int day = clock_group_width(calendar.day.count, kClockDateTile.width);
        const int month = clock_group_width(calendar.month.count, kClockDateTile.width);
        return kClockCenter - (day + kClockDateGap + month) / 2 + day;
    };
    auto weekday = kClockWeekdayTile;
    weekday.x = static_cast<uint16_t>(clock_row_origin(weekday_x(current), weekday_x(previous), progress));
    auto day = kClockDateTile;
    auto month = kClockDateTile;
    const int gap = clock_row_origin(day_end(current), day_end(previous), progress);
    day.x = static_cast<uint16_t>(gap - day.width);
    month.x = static_cast<uint16_t>(gap + kClockDateGap);
    auto error = draw_clock_group(current.weekday, previous.weekday, progress, weekday, false, strip, row, column);
    if (error == ESP_OK) error = draw_clock_group(current.day, previous.day, progress, day, true, strip, row, column);
    if (error == ESP_OK) error = draw_clock_group(current.month, previous.month, progress, month, false, strip, row,
        column);
    return error;
}

// state: Display-owned rolling digits and calendar.
// strip: Borrowed display tile.
// row: First logical display row.
// column: First logical display column.
// Exception: Preserves the first failed digital stroke or caption.
inline esp_err_t draw_home_clock(const void *state, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const auto &view = *static_cast<const HomeClockView *>(state);
    auto error = ESP_OK;
    if (view.time_valid) {
        error = draw_clock_calendar(view, strip, row, column);
        for (size_t i = 0; error == ESP_OK && i < view.digits.size(); ++i) {
            const auto bounds = kClockDrums[i];
            error = FlipFace::draw_roller(FlipFace::plate(bounds), strip, row, column, true,
                [&](CODY2D::Rect aperture, const UI::ClippedTile &tile) {
                    const bool changing = view.roll != 0 && view.previous[i] != view.digits[i];
                    const int travel = (aperture.height + 46) / 2 + 5;
                    const int shift = view.roll * travel / FlipFace::kRollSteps;
                    auto result = changing ? draw_clock_number(view.previous[i], -shift,
                        aperture, tile, UI::ElectricBlue::muted) : ESP_OK;
                    if (result == ESP_OK) result = draw_clock_number(view.digits[i],
                        changing ? travel - shift : 0, aperture, tile, FlipFace::kInk);
                    return result;
                });
        }
        const float center_y = kClockDrums[0].y + kClockDrums[0].height / 2.f;
        if (error == ESP_OK) error = CODY2D::stroke_rows(strip, row, {kClockCenter, center_y - 12.f},
            {kClockCenter, center_y - 11.f}, 6.f, view.accent, column);
        if (error == ESP_OK) error = CODY2D::stroke_rows(strip, row, {kClockCenter, center_y + 11.f},
            {kClockCenter, center_y + 12.f}, 6.f, view.accent, column);
    }
    if (error == ESP_OK && view.annotation.valid)
        error = CODY2D::draw_text_rows(view.annotation, view.annotation.text.length, strip, row, column);
    return error;
}

// view: Retains the four digit values and their previous counterparts.
// previous_minute: Last observed local time, in minutes after midnight.
// Exception: None. The time has four digits, including leading zeros.
inline void prepare_clock_drums(HomeClockView &view, uint16_t previous_minute)
{
    const auto digits_for = [](uint16_t minute) {
        const auto hour = static_cast<uint8_t>(minute / 60U);
        const auto min = static_cast<uint8_t>(minute % 60U);
        return std::array<uint8_t, 4>{static_cast<uint8_t>(hour / 10), static_cast<uint8_t>(hour % 10),
            static_cast<uint8_t>(min / 10), static_cast<uint8_t>(min % 10)};
    };
    view.digits = digits_for(view.minute);
    view.previous = digits_for(previous_minute);
}

// group: Receives prepared glyphs in plate order, retaining only flash-owned strings.
// text: Call-local weekday, month or day digits to copy into stable glyph references.
// font: Immutable glyph asset appropriate for this row.
// tile: Per-character plate at the local origin for placement during drawing.
// backwards: Store day digits beginning at the units position.
// Exception: Rejects unsupported or oversized text and preserves layout errors.
template <size_t Capacity>
inline esp_err_t prepare_clock_group(ClockGlyphGroup<Capacity> &group, std::string_view text,
    const CODY2D::MonoFont &font, CODY2D::Rect tile, bool backwards = false)
{
    if (text.size() > group.lines.size()) return ESP_ERR_INVALID_SIZE;
    const auto aperture = FlipFace::rolling_aperture(tile);
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[backwards ? text.size() - 1U - i : i];
        size_t glyph;
        if (c >= 'a' && c <= 'z') glyph = 10U + c - 'a';
        else if (c >= 'A' && c <= 'Z') glyph = 10U + c - 'A';
        else if (c >= '0' && c <= '9') glyph = c - '0';
        else return ESP_ERR_INVALID_ARG;
        const auto error = UI::prepare_text(font, kClockCharacters[glyph].data(), aperture, FlipFace::kInk,
            group.lines[i], 1);
        if (error != ESP_OK) return error;
    }
    group.count = text.size();
    return ESP_OK;
}

// view: Owns the prepared digital weekday and date characters through retirement.
// clock: Valid canonical weekday, month and day snapshot.
// Exception: Preserves the first failed native text layout.
inline esp_err_t prepare_clock_calendar(HomeClockView &view, const LUNASHELL::ClockSnapshot &clock)
{
    const CODY2D::Rect weekday{0, 0, kClockWeekdayTile.width, kClockWeekdayTile.height};
    const CODY2D::Rect date{0, 0, kClockDateTile.width, kClockDateTile.height};
    const char digits[]{static_cast<char>('0' + clock.local_day / 10), static_cast<char>('0' + clock.local_day % 10)};
    const std::string_view day = clock.local_day < 10 ? std::string_view{digits + 1, 1} : std::string_view{digits, 2};
    auto error = prepare_clock_group(view.calendar.weekday, kClockWeekdays[clock.local_weekday], Typography::system(),
        weekday);
    if (error == ESP_OK) error = prepare_clock_group(view.calendar.day, day, Typography::small_roller(), date, true);
    if (error == ESP_OK) error = prepare_clock_group(view.calendar.month, kClockMonths[clock.local_month - 1],
        Typography::small_roller(), date);
    return error;
}

// view: Display-owned storage for the clock through frame retirement.
// clock: Coherent local calendar and UTC observation from the time owner.
// accent: Current theme color.
// now_us: Monotonic frame time for the roller animation.
// content: Receives the rendered bounds and borrowed view.
// Exception: Preserves the original text layout or scene attachment failure.
inline esp_err_t prepare_home_clock(HomeClockView &view, const LUNASHELL::ClockSnapshot &clock,
    uint16_t accent, int64_t now_us, SceneContent &content)
{
    using LUNASHELL::DeviceHealth;
    namespace Colors = UI::ElectricBlue;
    const bool valid = clock.health == DeviceHealth::Ready && clock.data_valid && !clock.data_stale &&
        clock.last_error == ESP_OK && clock.utc_epoch_seconds > 0 && clock.local_minute < 1440 &&
        clock.local_second < 60 && clock.local_weekday < 7 && clock.local_month >= 1 &&
        clock.local_month <= 12 && clock.local_day >= 1 && clock.local_day <= 31;
    const uint32_t date = clock.local_year * 512U + clock.local_month * 32U + clock.local_day;
    const int16_t utc_offset = clock.utc_offset_valid ? clock.utc_offset_minutes : INT16_MIN;
    const bool configuration_changed = view.accent != accent || view.time_valid != valid ||
        view.calendar_key != date || view.utc_offset != utc_offset || view.revision == 0;
    const bool minute_changed = view.minute != clock.local_minute;
    if (configuration_changed || (valid && minute_changed)) {
        const auto previous = view.minute;
        const bool consecutive = valid && view.time_valid && view.utc_offset == utc_offset &&
            clock.local_minute == (previous + 1U) % 1440U && clock.utc_epoch_seconds > view.epoch &&
            clock.utc_epoch_seconds - view.epoch <= 2;
        view.roll_started_us = consecutive ? now_us : 0;
        view.calendar_rolling = consecutive && view.calendar_key != date;
        if (view.calendar_rolling) view.previous_calendar = view.calendar;
        view.accent = accent;
        view.time_valid = valid;
        view.calendar_key = date;
        view.utc_offset = utc_offset;
        view.minute = clock.local_minute;
        if (valid) prepare_clock_drums(view, previous);
        auto error = ESP_OK;
        if (configuration_changed && valid) {
            error = prepare_clock_calendar(view, clock);
            const int offset = clock.utc_offset_minutes;
            const int absolute = std::abs(offset);
            if (clock.utc_offset_valid && offset != 0)
                std::snprintf(view.zone_text.data(), view.zone_text.size(), "UTC%c%02d:%02d",
                    offset < 0 ? '-' : '+', absolute / 60, absolute % 60);
            const char *zone = !clock.utc_offset_valid ? "Time zone unavailable" :
                offset == 0 ? "UTC" : view.zone_text.data();
            if (error == ESP_OK) error = UI::prepare_text(Typography::secondary(), zone,
                {93, 370, 280, 24}, Colors::ink, view.annotation, 24);
        } else if (configuration_changed) {
            error = UI::prepare_text(Typography::system(), "Time unavailable", {73, 204, 320, 46},
                Colors::ink, view.annotation, 16);
        }
        if (error != ESP_OK) {
            view.revision = 0;
            return error;
        }
    }
    const auto roll_elapsed = now_us - view.roll_started_us;
    const auto roll = view.roll_started_us <= 0 || roll_elapsed < 0 || roll_elapsed >= kClockRollDurationUs ?
        uint8_t{0} : static_cast<uint8_t>(1 + roll_elapsed * (FlipFace::kRollSteps - 1) / kClockRollDurationUs);
    if (configuration_changed || (valid && minute_changed) || roll != view.roll) {
        if (++view.revision == 0) ++view.revision;
    }
    view.epoch = clock.utc_epoch_seconds;
    view.roll = roll;
    const DamageRect bounds = valid
        ? DamageRect{kClockDateLeft, kClockWeekdayTile.y, kClockDateLeft + kClockMaxDateWidth, 394}
        : DamageRect{73, 73, 393, 394};
    return ScreenContent::attach(content, bounds, &view, view.revision, draw_home_clock, {});
}

} // namespace CODY
