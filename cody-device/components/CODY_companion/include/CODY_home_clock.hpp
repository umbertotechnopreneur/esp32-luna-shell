#pragma once

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "CODY2D_paths.hpp"
#include "CODY_flip_face.hpp"
#include "CODY_screen_content.hpp"
#include "CODY_typography.hpp"
#include "CODY_ui_components.hpp"
#include "LUNASHELL_device_snapshot.hpp"

namespace CODY {

enum class HomeClockFace : uint8_t { SplitRoll, TwinRoll, Classic, Instrument, Minimal, Contrast, Count };
enum class HomeMode : uint8_t { Mascot, Meter, Clock };

inline constexpr CODY2D::Rect kHomeModeChoices[]{
    {93, 129, 280, 66}, {93, 211, 280, 66}, {93, 293, 280, 66}};

struct HomeModePicker {
    std::array<CODY2D::CapsuleControl, 3> choices{};
    CODY2D::TextLine title{};
    CODY2D::TextLine error{};
    uint32_t revision = 0;
    HomeMode selected = HomeMode::Mascot;
    uint16_t accent = 0;
    bool failed = false;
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
    return error;
}

// view: Display-owned mode picker.
// selected: Current home mode.
// failed: Last selection could not be saved.
// accent: Theme ink for the bracketed selection.
// content: Destination for the prepared screen.
// Exception: Propagates layout and scene attachment errors.
inline esp_err_t prepare_home_mode_picker(HomeModePicker &view, HomeMode selected, bool failed,
    uint16_t accent, SceneContent &content)
{
    namespace Colors = UI::ElectricBlue;
    if (view.revision == 0 || view.selected != selected || view.failed != failed || view.accent != accent) {
        auto error = UI::prepare_text(Typography::system(), "Mode", {93, 73, 280, 34}, Colors::ink, view.title, 4);
        constexpr const char *names[]{"Mascot", "Meter", "Clock"};
        for (size_t index = 0; error == ESP_OK && index < view.choices.size(); ++index) {
            error = UI::prepare_choice(view.choices[index], Typography::system(), names[index],
                kHomeModeChoices[index], accent, index == static_cast<size_t>(selected), true);
        }
        view.error = {};
        if (error == ESP_OK && failed)
            error = UI::prepare_text(Typography::secondary(), "Mode not saved", {93, 367, 280, 22},
                UI::Palette::warning, view.error, 14);
        if (error != ESP_OK) return error;
        view.selected = selected;
        view.failed = failed;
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

inline constexpr CODY2D::Rect kDialBounds{124, 135, 218, 218};
inline constexpr CODY2D::Rect kClockWeekday{73, 82, 320, 56};
inline constexpr CODY2D::Rect kClockDateDrums[]{{114, 155, 66, 58}, {188, 155, 164, 58}};
inline constexpr CODY2D::Rect kClockSplitDrums[]{{80, 256, 65, 65}, {152, 256, 65, 65},
    {249, 256, 65, 65}, {321, 256, 65, 65}};
inline constexpr CODY2D::Rect kClockTwinDrums[]{{89, 229, 130, 119}, {247, 229, 130, 119}};
static_assert([] {
    const auto fits = [](const auto &drums) {
        for (const auto &bounds : drums) {
            if (bounds.height < 14 || bounds.width < bounds.height || bounds.x < 73 ||
                bounds.x + bounds.width > 393 || bounds.y + bounds.height > 394) return false;
        }
        return true;
    };
    return fits(kClockDateDrums) && fits(kClockSplitDrums) && fits(kClockTwinDrums);
}(), "Clock drum bounds must admit the plate and fit the safe area");
inline constexpr int16_t kClockSplitCenterY = kClockSplitDrums[0].y + kClockSplitDrums[0].height / 2;
inline constexpr int16_t kClockTwinCenterY = kClockTwinDrums[0].y + kClockTwinDrums[0].height / 2;
inline constexpr int64_t kClockRollDurationUs = 300'000;
inline constexpr unsigned kClockRollSteps = 100;
using ClockRaster = std::array<uint16_t, kDialBounds.width * kDialBounds.height>;

struct HomeClockView {
    // The serialized display owner keeps both rasters in PSRAM, outside the DMA lease.
    ClockRaster plate{};
    ClockRaster dial{};
    std::array<CODY2D::TextLine, 3> labels{};
    std::array<CODY2D::TextLine, 4> hour_marks{};
    std::array<CODY2D::TextLine, 3> calendar{};
    std::array<CODY2D::TextLine, 3> previous_calendar{};
    std::array<char, 20> date_text{};
    std::array<char, 11> zone_text{};
    std::array<CODY2D::CapsuleControl, 4> drums{};
    std::array<uint8_t, 4> digits{};
    std::array<uint8_t, 4> previous{};
    int64_t epoch = 0;
    int64_t roll_started_us = 0;
    uint32_t revision = 0;
    uint32_t calendar_key = 0;
    uint16_t accent = 0;
    uint16_t minute = 0;
    int16_t utc_offset = INT16_MIN;
    uint8_t second = 0;
    uint8_t roll = 0;
    uint8_t drum_count = 0;
    HomeClockFace face = HomeClockFace::Count;
    bool time_valid = false;
    bool calendar_rolling = false;
};

inline constexpr auto kClockDirections = [] {
    std::array<CODY2D::Vec2, 60> result{};
    result[0] = {0.f, -1.f};
    for (size_t i = 1; i < result.size(); ++i) {
        const auto p = result[i - 1];
        result[i] = {.994521895f * p.x - .104528463f * p.y, .104528463f * p.x + .994521895f * p.y};
    }
    return result;
}();

// view: Prepared face, type, color and current local time.
// rebuild: Regenerate static artwork when entering a dial or changing theme.
// Exception: Propagates the first failed raster operation before any panel transfer.
inline esp_err_t prepare_clock_raster(HomeClockView &view, bool rebuild)
{
    namespace Colors = UI::ElectricBlue;
    constexpr auto bounds = kDialBounds;
    constexpr auto row = bounds.y;
    constexpr auto column = bounds.x;
    CODY2D::Surface strip{view.plate.data(), bounds.width, bounds.height, bounds.width,
        static_cast<uint32_t>(view.plate.size()), CODY2D::Rgb565ByteOrder::ByteSwapped};
    constexpr CODY2D::Vec2 center{233.f, 244.f};
    const bool classic = view.face == HomeClockFace::Classic;
    const bool instrument = view.face == HomeClockFace::Instrument;
    const bool minimal = view.face == HomeClockFace::Minimal;
    const bool contrast = view.face == HomeClockFace::Contrast;
    const auto background = contrast ? CODY2D::blend_rgb565(view.accent, Colors::ink, 34) :
        Colors::tint(view.accent, instrument ? 46 : 14);
    const auto tick_color = Colors::tint(view.accent, instrument ? 162 : 100);
    const auto foreground = contrast ? Colors::canvas : Colors::ink;
    esp_err_t error = ESP_OK;
    if (rebuild) {
        error = CODY2D::clear(strip, Colors::canvas);
        CODY2D::CapsuleControl dial{bounds, {}, background, contrast ? background : Colors::canvas};
        dial.border_color = minimal ? Colors::tint(view.accent, 50) : view.accent;
        if (error == ESP_OK) error = CODY2D::draw_capsule_rows(dial, strip, row, column);
    }
    for (size_t i = 0; rebuild && error == ESP_OK && i < kClockDirections.size(); ++i) {
        const bool hour = i % 5 == 0;
        const bool cardinal = i % 15 == 0;
        if ((minimal && !cardinal) || (!instrument && !hour)) continue;
        const auto p = kClockDirections[i];
        const float outer = instrument ? 99.f : 97.f;
        const float inner = cardinal ? 78.f : hour ? 85.f : 93.f;
        error = CODY2D::stroke_rows(strip, row, {center.x + p.x * inner, center.y + p.y * inner},
            {center.x + p.x * outer, center.y + p.y * outer}, cardinal ? 5.f : hour ? 3.f : 1.8f,
            cardinal || contrast ? foreground : tick_color, column);
    }
    if (rebuild && classic) {
        for (const auto &mark : view.hour_marks) {
            if (error == ESP_OK) error = CODY2D::draw_text_rows(mark, mark.text.length, strip, row, column);
        }
    }
    if (error != ESP_OK) return error;
    std::memcpy(view.dial.data(), view.plate.data(), sizeof(view.plate));
    strip.pixels = view.dial.data();
    const auto hand = [&](float ticks, float length, float width, uint16_t color) {
        if (error != ESP_OK) return;
        const auto tick = static_cast<int>(ticks);
        const float mix = ticks - tick;
        const auto first = kClockDirections[tick % 60];
        const auto next = kClockDirections[(tick + 1) % 60];
        const CODY2D::Vec2 point{first.x + mix * (next.x - first.x), first.y + mix * (next.y - first.y)};
        error = CODY2D::stroke_rows(strip, row, center, {center.x + point.x * length, center.y + point.y * length},
            width, color, column);
    };
    hand((view.minute % 720) / 12.f, instrument ? 53.f : 50.f, minimal ? 4.f : 7.f, foreground);
    hand(view.minute % 60 + view.second / 60.f, classic ? 62.f : 77.f, minimal ? 3.f : 4.6f, foreground);
    if (!minimal) hand(view.second, 88.f, 2.3f, instrument ? Colors::rgb565(0xff9169) : view.accent);
    if (error == ESP_OK) error = CODY2D::stroke_rows(strip, row, center, center, 8.f, view.accent, column);
    return error;
}

struct ClockTile {
    CODY2D::Surface strip{};
    uint16_t row = 0;
    uint16_t column = 0;
};

// viewport: Logical aperture to intersect with the borrowed tile.
// strip: Destination tile with its original stride and byte order.
// row: Logical top of the original tile.
// column: Logical left of the original tile.
// Exception: None. Empty intersections return a zero-width surface.
inline ClockTile clip_clock_tile(CODY2D::Rect viewport, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const auto top = std::max(row, viewport.y);
    const auto bottom = std::min<uint16_t>(row + strip.height, viewport.y + viewport.height);
    const auto left = std::max(column, viewport.x);
    const auto right = std::min<uint16_t>(column + strip.width, viewport.x + viewport.width);
    if (top >= bottom || left >= right) return {};
    const auto offset = static_cast<uint32_t>((top - row) * strip.stride + left - column);
    return {{strip.pixels + offset, static_cast<uint16_t>(right - left), static_cast<uint16_t>(bottom - top),
        strip.stride, strip.pixel_capacity - offset, strip.byte_order}, top, left};
}

// bounds: Complete plate area, including its rounded edges.
// Exception: None. Clock plates reserve their own fixed edge insets.
inline CODY2D::Rect clock_aperture(CODY2D::Rect bounds)
{
    return {static_cast<uint16_t>(bounds.x + 5), static_cast<uint16_t>(bounds.y + 6),
        static_cast<uint16_t>(bounds.width - 10), static_cast<uint16_t>(bounds.height - 12)};
}

// value: Numeric field for the rolling time display.
// two_digits: Draw a pair with a leading zero instead of one digit.
// shift: Signed vertical offset of this value in the aperture.
// viewport: Complete logical aperture, used to center the digits.
// tile: Native destination already intersected with the aperture.
// color: Semantic native RGB565 foreground.
// Exception: Preserves the first failed segment raster operation.
inline esp_err_t draw_clock_number(uint8_t value, bool two_digits, int shift, CODY2D::Rect viewport,
    const ClockTile &tile, uint16_t color)
{
    constexpr uint8_t segments[]{0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    constexpr CODY2D::Vec2 ends[][2]{
        {{.12f, 0.f}, {.88f, 0.f}}, {{1.f, .07f}, {1.f, .43f}}, {{1.f, .57f}, {1.f, .93f}},
        {{.12f, 1.f}, {.88f, 1.f}}, {{0.f, .57f}, {0.f, .93f}}, {{0.f, .07f}, {0.f, .43f}},
        {{.12f, .5f}, {.88f, .5f}}};
    const float digit_width = two_digits ? 24.f : 27.f;
    const float height = two_digits ? 50.f : 46.f;
    const float spacing = two_digits ? 14.f : 0.f;
    const float x = viewport.x + (viewport.width - (two_digits ? 2.f * digit_width + spacing : digit_width)) / 2.f;
    const float y = viewport.y + (viewport.height - height) / 2.f + shift;
    for (unsigned i = 0; i < (two_digits ? 2U : 1U); ++i) {
        const auto bits = segments[two_digits && i == 0 ? value / 10 : value % 10];
        const float start = x + i * (digit_width + spacing);
        for (unsigned side = 0; side < 7; ++side) {
            if ((bits & (1U << side)) == 0) continue;
            const auto from = ends[side][0], to = ends[side][1];
            const auto error = CODY2D::stroke_rows(tile.strip, tile.row,
                {start + from.x * digit_width, y + from.y * height},
                {start + to.x * digit_width, y + to.y * height}, two_digits ? 5.5f : 6.5f, color, tile.column);
            if (error != ESP_OK) return error;
        }
    }
    return ESP_OK;
}

// current: A label centered inside the fixed weekday or calendar aperture.
// previous: The retired label borrowed from immutable calendar names or digits.
// progress: Shared minute transition progress, zero for a settled label.
// aperture: Logical viewport for the moving labels.
// strip: Borrowed display tile.
// row: Logical top of the original tile.
// column: Logical left of the original tile.
// Exception: Preserves the original native caption draw error.
inline esp_err_t draw_clock_calendar_roll(const CODY2D::TextLine &current, const CODY2D::TextLine &previous,
    uint8_t progress, CODY2D::Rect aperture, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const auto clipped = clip_clock_tile(aperture, strip, row, column);
    if (clipped.strip.width == 0) return ESP_OK;
    auto next = current;
    if (progress != 0 && previous.valid && current.text.characters != previous.text.characters) {
        const int travel = aperture.height;
        const int shift = static_cast<int>(progress * travel / kClockRollSteps);
        auto old = previous;
        old.origin.y -= shift;
        const auto error = CODY2D::draw_text_rows(old, old.text.length, clipped.strip, clipped.row, clipped.column);
        if (error != ESP_OK) return error;
        next.origin.y += travel - shift;
    }
    return CODY2D::draw_text_rows(next, next.text.length, clipped.strip, clipped.row, clipped.column);
}

// state: Display-owned dial or rolling digits.
// strip: Borrowed display tile.
// row: First logical display row.
// column: First logical display column.
// Exception: Propagates digital stroke and caption errors. The analog pass only copies pixels.
inline esp_err_t draw_home_clock(const void *state, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const auto &view = *static_cast<const HomeClockView *>(state);
    auto error = ESP_OK;
    if (view.time_valid && view.drum_count == 0) {
        constexpr auto b = kDialBounds;
        const int left = std::max<int>(b.x, column);
        const int right = std::min<int>(b.x + b.width, column + strip.width);
        const int top = std::max<int>(b.y, row);
        const int bottom = std::min<int>(b.y + b.height, row + strip.height);
        for (int y = top; left < right && y < bottom; ++y) {
            const auto *src = view.dial.data() + (y - b.y) * b.width + (left - b.x);
            auto *dst = strip.pixels + (y - row) * strip.stride + (left - column);
            if (strip.byte_order == CODY2D::Rgb565ByteOrder::ByteSwapped)
                std::memcpy(dst, src, (right - left) * sizeof(*dst));
            else for (int i = 0; i < right - left; ++i)
                dst[i] = CODY2D::rgb565_stored_to_native(src[i], CODY2D::Rgb565ByteOrder::ByteSwapped);
        }
    }
    if (view.drum_count != 0) {
        const auto progress = view.calendar_rolling ? view.roll : uint8_t{0};
        error = draw_clock_calendar_roll(view.calendar[0], view.previous_calendar[0], progress,
            kClockWeekday, strip, row, column);
        for (size_t i = 0; error == ESP_OK && i < std::size(kClockDateDrums); ++i) {
            const auto bounds = kClockDateDrums[i];
            error = CODY2D::draw_capsule_rows(FlipFace::plate(bounds), strip, row, column);
            if (error == ESP_OK) error = draw_clock_calendar_roll(view.calendar[i + 1], view.previous_calendar[i + 1],
                progress, clock_aperture(bounds), strip, row, column);
            if (error == ESP_OK) error = FlipFace::draw_hinge(bounds, strip, row, column);
        }
    }
    const bool two_digits = view.face == HomeClockFace::TwinRoll;
    for (size_t i = 0; error == ESP_OK && i < view.drum_count; ++i) {
        const auto &drum = view.drums[i];
        error = CODY2D::draw_capsule_rows(drum, strip, row, column);
        const auto bounds = drum.bounds;
        const auto aperture = clock_aperture(bounds);
        const auto clipped = clip_clock_tile(aperture, strip, row, column);
        const bool changed = view.roll != 0 && view.previous[i] != view.digits[i];
        const int travel = (aperture.height + (two_digits ? 50 : 46)) / 2 + 5;
        const int shift = static_cast<int>(view.roll * travel / kClockRollSteps);
        if (error == ESP_OK && clipped.strip.width != 0) {
            if (changed) error = draw_clock_number(view.previous[i], two_digits, -shift, aperture, clipped,
                UI::ElectricBlue::muted);
            if (error == ESP_OK) error = draw_clock_number(view.digits[i], two_digits, changed ? travel - shift : 0,
                aperture, clipped, FlipFace::kInk);
        }
        if (error == ESP_OK) error = FlipFace::draw_hinge(bounds, strip, row, column);
    }
    if (error == ESP_OK && view.drum_count != 0) {
        const float center_y = two_digits ? kClockTwinCenterY : kClockSplitCenterY;
        error = CODY2D::stroke_rows(strip, row, {233.f, center_y - 12.f}, {233.f, center_y - 11.f},
            6.f, view.accent, column);
        if (error == ESP_OK) error = CODY2D::stroke_rows(strip, row, {233.f, center_y + 11.f},
            {233.f, center_y + 12.f}, 6.f, view.accent, column);
    }
    for (const auto &line : view.labels) {
        if (error == ESP_OK && line.valid)
            error = CODY2D::draw_text_rows(line, line.text.length, strip, row, column);
    }
    return error;
}

// view: Retains the plates and digit values shared by drawing and the transition.
// previous_minute: Last observed local time, in minutes after midnight.
// Exception: None. Both faces have fixed plate capacity and layout.
inline void prepare_clock_drums(HomeClockView &view, uint16_t previous_minute)
{
    const bool single = view.face == HomeClockFace::SplitRoll;
    view.drum_count = single ? 4 : 2;
    const auto digits_for = [single](uint16_t minute) {
        const auto hour = static_cast<uint8_t>(minute / 60U);
        const auto min = static_cast<uint8_t>(minute % 60U);
        if (!single) return std::array<uint8_t, 4>{hour, min, 0, 0};
        return std::array<uint8_t, 4>{static_cast<uint8_t>(hour / 10), static_cast<uint8_t>(hour % 10),
            static_cast<uint8_t>(min / 10), static_cast<uint8_t>(min % 10)};
    };
    view.digits = digits_for(view.minute);
    view.previous = digits_for(previous_minute);
    for (size_t i = 0; i < view.drum_count; ++i) {
        const auto bounds = single ? kClockSplitDrums[i] : kClockTwinDrums[i];
        auto &drum = view.drums[i];
        drum = FlipFace::plate(bounds);
    }
}

inline constexpr const char *kClockWeekdays[]{"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday",
    "Friday", "Saturday"};
inline constexpr const char *kClockMonths[]{"January", "February", "March", "April", "May", "June",
    "July", "August", "September", "October", "November", "December"};
inline constexpr const char *kClockDays[]{"1", "2", "3", "4", "5", "6", "7", "8", "9", "10",
    "11", "12", "13", "14", "15", "16", "17", "18", "19", "20", "21", "22", "23", "24", "25",
    "26", "27", "28", "29", "30", "31"};

// view: Owns the prepared digital weekdays and date labels through retirement.
// clock: Valid canonical weekday, month and day snapshot.
// Exception: Preserves the first failed native text layout.
inline esp_err_t prepare_clock_calendar(HomeClockView &view, const LUNASHELL::ClockSnapshot &clock)
{
    auto error = UI::prepare_text(Typography::monospace_large(), kClockWeekdays[clock.local_weekday],
        kClockWeekday, UI::ElectricBlue::ink, view.calendar[0], 9);
    if (error == ESP_OK) error = UI::prepare_text(Typography::system(), kClockDays[clock.local_day - 1],
        clock_aperture(kClockDateDrums[0]), FlipFace::kInk, view.calendar[1], 2);
    if (error == ESP_OK) error = UI::prepare_text(Typography::system(), kClockMonths[clock.local_month - 1],
        clock_aperture(kClockDateDrums[1]), FlipFace::kInk, view.calendar[2], 9);
    return error;
}

// view: Display-owned storage for the face and text through frame retirement.
// clock: One coherent local calendar and UTC observation from the time owner.
// face: The selected digital or analog face.
// accent: Confirmed current theme color.
// now_us: Monotonic frame time for the roller animation.
// content: Receives the rendered bounds and borrowed view.
// Exception: Preserves the original text layout or scene attachment failure.
inline esp_err_t prepare_home_clock(HomeClockView &view, const LUNASHELL::ClockSnapshot &clock,
    HomeClockFace face, uint16_t accent, int64_t now_us, SceneContent &content)
{
    using LUNASHELL::DeviceHealth;
    namespace Colors = UI::ElectricBlue;
    const bool valid = clock.health == DeviceHealth::Ready && clock.data_valid && !clock.data_stale &&
        clock.last_error == ESP_OK && clock.utc_epoch_seconds > 0 && clock.local_minute < 1440 &&
        clock.local_second < 60 && clock.local_weekday < 7 && clock.local_month >= 1 &&
        clock.local_month <= 12 && clock.local_day >= 1 && clock.local_day <= 31;
    const uint32_t date = clock.local_year * 512U + clock.local_month * 32U + clock.local_day;
    const int16_t utc_offset = clock.utc_offset_valid ? clock.utc_offset_minutes : INT16_MIN;
    const bool configuration_changed = view.face != face || view.accent != accent || view.time_valid != valid ||
        view.calendar_key != date || view.utc_offset != utc_offset || view.revision == 0;
    const bool minute_changed = view.minute != clock.local_minute;
    const bool roll_face = face == HomeClockFace::SplitRoll || face == HomeClockFace::TwinRoll;
    if (configuration_changed || (valid && minute_changed)) {
        const auto previous = view.minute;
        // A consecutive minute can also change the calendar at midnight.
        const bool consecutive = valid && view.time_valid && view.face == face && view.utc_offset == utc_offset &&
            clock.local_minute == (previous + 1U) % 1440U && clock.utc_epoch_seconds > view.epoch &&
            clock.utc_epoch_seconds - view.epoch <= 2;
        view.roll_started_us = roll_face && consecutive ? now_us : 0;
        view.calendar_rolling = roll_face && consecutive && view.calendar_key != date;
        if (view.calendar_rolling) view.previous_calendar = view.calendar;
        view.face = face;
        view.accent = accent;
        view.time_valid = valid;
        view.calendar_key = date;
        view.utc_offset = utc_offset;
        view.minute = clock.local_minute;
        view.drum_count = 0;
        if (valid && roll_face) prepare_clock_drums(view, previous);
        auto error = ESP_OK;
        if (configuration_changed) {
            view.labels = {};
            if (valid) {
                if (roll_face) {
                    error = prepare_clock_calendar(view, clock);
                } else {
                    std::snprintf(view.date_text.data(), view.date_text.size(), "%u %s %u",
                        static_cast<unsigned>(clock.local_day), kClockMonths[clock.local_month - 1],
                        static_cast<unsigned>(clock.local_year));
                    error = UI::prepare_text(Typography::system(), kClockWeekdays[clock.local_weekday], {73, 74, 320, 30},
                        Colors::ink, view.labels[0], 9);
                    if (error == ESP_OK) error = UI::prepare_text(Typography::secondary(), view.date_text.data(),
                        {73, 105, 320, 27}, Colors::ink, view.labels[1], 25);
                }
                const int offset = clock.utc_offset_minutes;
                const int absolute = std::abs(offset);
                if (clock.utc_offset_valid && offset != 0)
                    std::snprintf(view.zone_text.data(), view.zone_text.size(), "UTC%c%02d:%02d",
                        offset < 0 ? '-' : '+', absolute / 60, absolute % 60);
                const char *zone = !clock.utc_offset_valid ? "Time zone unavailable" :
                    offset == 0 ? "UTC" : view.zone_text.data();
                if (error == ESP_OK) error = UI::prepare_text(Typography::secondary(), zone,
                    {93, 370, 280, 24}, Colors::ink, view.labels[2], 24);
                if (face == HomeClockFace::Classic) {
                    constexpr const char *hours[]{"12", "3", "6", "9"};
                    constexpr CODY2D::Rect positions[]{{211, 168, 44, 24}, {275, 232, 44, 24},
                        {211, 296, 44, 24}, {147, 232, 44, 24}};
                    for (size_t i = 0; error == ESP_OK && i < view.hour_marks.size(); ++i) {
                        error = UI::prepare_text(Typography::secondary(), hours[i], positions[i], Colors::ink,
                            view.hour_marks[i], 2);
                    }
                }
            } else {
                error = UI::prepare_text(Typography::system(), "Time unavailable", {73, 204, 320, 46},
                    Colors::ink, view.labels[0], 16);
            }
        }
        if (error != ESP_OK) {
            view.revision = 0;
            return error;
        }
    }
    const auto roll_elapsed = now_us - view.roll_started_us;
    const auto roll = view.roll_started_us <= 0 || roll_elapsed < 0 || roll_elapsed >= kClockRollDurationUs ?
        uint8_t{0} : static_cast<uint8_t>(1 + roll_elapsed * (kClockRollSteps - 1) / kClockRollDurationUs);
    const bool second_changed = !roll_face && face != HomeClockFace::Minimal && view.second != clock.local_second;
    if (configuration_changed || (valid && (minute_changed || second_changed)) || roll != view.roll) {
        if (valid && !roll_face) {
            view.second = face == HomeClockFace::Minimal ? 0 : clock.local_second;
            const auto error = prepare_clock_raster(view, configuration_changed);
            if (error != ESP_OK) {
                view.revision = 0;
                return error;
            }
        }
        if (++view.revision == 0) ++view.revision;
    }
    view.epoch = clock.utc_epoch_seconds;
    view.second = clock.local_second;
    view.roll = roll;
    return ScreenContent::attach(content, {73, 73, 393, 394}, &view, view.revision, draw_home_clock, {});
}

} // namespace CODY
