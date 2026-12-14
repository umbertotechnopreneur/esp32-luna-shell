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
inline constexpr int kClockCenter = 233;
inline constexpr int kClockTileGap = 3;
inline constexpr int kClockDateGap = 9;
inline constexpr size_t kClockMaxWeekday = 9;
inline constexpr size_t kClockMaxDay = 2;
inline constexpr size_t kClockMaxMonth = 9;
inline constexpr CODY2D::Rect kClockWeekdayTile{0, 100, 38, 38};
inline constexpr CODY2D::Rect kClockDateTile{0, 160, 34, 34};
inline constexpr CODY2D::Rect kClockSplitDrums[]{{74, 259, 65, 65}, {150, 259, 65, 65},
    {251, 259, 65, 65}, {327, 259, 65, 65}};
inline constexpr CODY2D::Rect kClockTwinDrums[]{{73, 255, 74, 74}, {151, 255, 74, 74},
    {241, 255, 74, 74}, {319, 255, 74, 74}};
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
    return count == 0 ? 0 : static_cast<int>(count) * (tile_width + kClockTileGap) - kClockTileGap;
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
    for (const auto *drums : {kClockSplitDrums, kClockTwinDrums}) {
        for (size_t i = 0; i < std::size(kClockSplitDrums); ++i) {
            const auto bounds = drums[i];
            if (bounds.width < bounds.height || !fits(bounds.x, bounds.y, bounds.x + bounds.width,
                bounds.y + bounds.height)) return false;
        }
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
inline constexpr int kClockRollSteps = 100;
inline constexpr int kClockRollPhase = kClockRollSteps / 3;
using ClockRaster = std::array<uint16_t, kDialBounds.width * kDialBounds.height>;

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
    // The serialized display owner keeps both rasters in PSRAM, outside the DMA lease.
    ClockRaster plate{};
    ClockRaster dial{};
    std::array<CODY2D::TextLine, 3> labels{};
    std::array<CODY2D::TextLine, 4> hour_marks{};
    ClockCalendar calendar{};
    ClockCalendar previous_calendar{};
    std::array<char, 20> date_text{};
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
    uint8_t second = 0;
    uint8_t roll = 0;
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

// value: One numeric character for the rolling time display.
// twin: Use the taller glyph of the TwinRoll face.
// shift: Signed vertical offset of this value in the aperture.
// viewport: Complete logical aperture, used to center the digits.
// tile: Native destination already intersected with the aperture.
// color: Semantic native RGB565 foreground.
// Exception: Preserves the first failed segment raster operation.
inline esp_err_t draw_clock_number(uint8_t value, bool twin, int shift, CODY2D::Rect viewport,
    const ClockTile &tile, uint16_t color)
{
    constexpr uint8_t segments[]{0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    constexpr CODY2D::Vec2 ends[][2]{
        {{.12f, 0.f}, {.88f, 0.f}}, {{1.f, .07f}, {1.f, .43f}}, {{1.f, .57f}, {1.f, .93f}},
        {{.12f, 1.f}, {.88f, 1.f}}, {{0.f, .57f}, {0.f, .93f}}, {{0.f, .07f}, {0.f, .43f}},
        {{.12f, .5f}, {.88f, .5f}}};
    const float digit_width = twin ? 34.f : 27.f;
    const float height = twin ? 54.f : 46.f;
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

// progress: Complete roll progress, from zero to kClockRollSteps.
// begin: Full roll step at which this phase starts.
// end: Full roll step after which this phase has finished.
// Exception: None. The supplied phase has positive length.
inline int clock_roll_phase(int progress, int begin, int end)
{
    return std::clamp((progress - begin) * kClockRollSteps / (end - begin), 0, kClockRollSteps);
}

// current: Character prepared relative to the plate origin, or null if retiring.
// previous: Previous character relative to the same origin, or null if entering.
// progress: Shared calendar roll progress, zero outside the transition.
// bounds: Logical bounds of this character plate for the current frame.
// strip: Borrowed display tile.
// row: Logical top of the original tile.
// column: Logical left of the original tile.
// Exception: Preserves the first failed plate, caption or hinge operation.
inline esp_err_t draw_clock_character(const CODY2D::TextLine *current, const CODY2D::TextLine *previous,
    int progress, CODY2D::Rect bounds, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    if (bounds.y + bounds.height <= row || bounds.y >= row + strip.height ||
        bounds.x + bounds.width <= column || bounds.x >= column + strip.width) return ESP_OK;
    int opacity = kClockRollSteps;
    if (current == nullptr) {
        progress = clock_roll_phase(progress, 0, kClockRollPhase);
        opacity = kClockRollSteps - progress;
    } else if (previous == nullptr && progress != 0) {
        progress = clock_roll_phase(progress, kClockRollSteps - kClockRollPhase, kClockRollSteps);
        opacity = progress;
    }
    if (opacity == 0) return ESP_OK;
    auto plate = FlipFace::plate(bounds);
    if (opacity < kClockRollSteps) {
        constexpr auto canvas = UI::ElectricBlue::canvas;
        const auto alpha = static_cast<uint8_t>(opacity * 255 / kClockRollSteps);
        plate.top_color = CODY2D::blend_rgb565(plate.top_color, canvas, alpha);
        plate.bottom_color = CODY2D::blend_rgb565(plate.bottom_color, canvas, alpha);
        plate.border_color = CODY2D::blend_rgb565(plate.border_color, canvas, alpha);
        plate.border_bottom_color = CODY2D::blend_rgb565(plate.border_bottom_color, canvas, alpha);
    }
    auto error = CODY2D::draw_capsule_rows(plate, strip, row, column);
    const auto aperture = clock_aperture(bounds);
    const auto clipped = clip_clock_tile(aperture, strip, row, column);
    if (error == ESP_OK && clipped.strip.width != 0) {
        const auto draw_glyph = [&](const CODY2D::TextLine &line, int offset) {
            auto positioned = line;
            positioned.origin.x += bounds.x;
            positioned.origin.y += bounds.y + offset;
            return CODY2D::draw_text_rows(positioned, positioned.text.length, clipped.strip, clipped.row,
                clipped.column);
        };
        const bool rolling = progress != 0 && (current == nullptr || previous == nullptr ||
            current->text.characters != previous->text.characters);
        const int shift = progress * aperture.height / kClockRollSteps;
        if (rolling && previous != nullptr) error = draw_glyph(*previous, -shift);
        if (error == ESP_OK && current != nullptr)
            error = draw_glyph(*current, rolling ? aperture.height - shift : 0);
    }
    if (error == ESP_OK && opacity == kClockRollSteps) error = FlipFace::draw_hinge(bounds, strip, row, column);
    return error;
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
    const int pitch = (first.width + kClockTileGap) * (backwards ? -1 : 1);
    for (size_t i = 0; i < std::max(current.count, old_count); ++i) {
        auto bounds = first;
        bounds.x = static_cast<uint16_t>(first.x + static_cast<int>(i) * pitch);
        const auto error = draw_clock_character(i < current.count ? &current.lines[i] : nullptr,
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
    const int move = clock_roll_phase(progress, kClockRollPhase, kClockRollSteps - kClockRollPhase);
    return previous + (current - previous) * move / kClockRollSteps;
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

// state: Display-owned dial or rolling digits.
// strip: Borrowed display tile.
// row: First logical display row.
// column: First logical display column.
// Exception: Propagates digital stroke and caption errors. The analog pass only copies pixels.
inline esp_err_t draw_home_clock(const void *state, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const auto &view = *static_cast<const HomeClockView *>(state);
    const bool twin = view.face == HomeClockFace::TwinRoll;
    const bool digital = twin || view.face == HomeClockFace::SplitRoll;
    auto error = ESP_OK;
    if (view.time_valid && !digital) {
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
    if (view.time_valid && digital) {
        const auto &drums = twin ? kClockTwinDrums : kClockSplitDrums;
        error = draw_clock_calendar(view, strip, row, column);
        for (size_t i = 0; error == ESP_OK && i < view.digits.size(); ++i) {
            const auto bounds = drums[i];
            error = CODY2D::draw_capsule_rows(FlipFace::plate(bounds), strip, row, column);
            const auto aperture = clock_aperture(bounds);
            const auto clipped = clip_clock_tile(aperture, strip, row, column);
            const bool changing = view.roll != 0 && view.previous[i] != view.digits[i];
            const int travel = (aperture.height + (twin ? 54 : 46)) / 2 + 5;
            const int shift = view.roll * travel / kClockRollSteps;
            if (error == ESP_OK && clipped.strip.width != 0) {
                if (changing) error = draw_clock_number(view.previous[i], twin, -shift, aperture, clipped,
                    UI::ElectricBlue::muted);
                if (error == ESP_OK) error = draw_clock_number(view.digits[i], twin, changing ? travel - shift : 0,
                    aperture, clipped, FlipFace::kInk);
            }
            if (error == ESP_OK) error = FlipFace::draw_hinge(bounds, strip, row, column);
        }
        const float center_y = drums[0].y + drums[0].height / 2.f;
        if (error == ESP_OK) error = CODY2D::stroke_rows(strip, row, {kClockCenter, center_y - 12.f},
            {kClockCenter, center_y - 11.f}, 6.f, view.accent, column);
        if (error == ESP_OK) error = CODY2D::stroke_rows(strip, row, {kClockCenter, center_y + 11.f},
            {kClockCenter, center_y + 12.f}, 6.f, view.accent, column);
    }
    for (const auto &line : view.labels) {
        if (error == ESP_OK && line.valid)
            error = CODY2D::draw_text_rows(line, line.text.length, strip, row, column);
    }
    return error;
}

// view: Retains the four digit values and their previous counterparts.
// previous_minute: Last observed local time, in minutes after midnight.
// Exception: None. Both digital faces use four digits, including leading zeros.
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
    const auto aperture = clock_aperture(tile);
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
    if (error == ESP_OK) error = prepare_clock_group(view.calendar.day, day, Typography::secondary(), date, true);
    if (error == ESP_OK) error = prepare_clock_group(view.calendar.month, kClockMonths[clock.local_month - 1],
        Typography::secondary(), date);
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
    const DamageRect bounds = valid && roll_face ?
        DamageRect{kClockDateLeft, kClockWeekdayTile.y, kClockDateLeft + kClockMaxDateWidth, 394} :
        DamageRect{73, 73, 393, 394};
    return ScreenContent::attach(content, bounds, &view, view.revision, draw_home_clock, {});
}

} // namespace CODY
