#include "CODY_account_dashboard.hpp"
#include "CODY_title_style.hpp"
#include "CODY_typography.hpp"
#include "CODY_theme_generated.hpp"
#include "CODY_ui_components.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <limits>
#include <string_view>

#include "LUNASHELL_device_snapshot.hpp"
#include "CODY_home_dashboard.hpp"
#include "CODY_technical_panels.hpp"
#include "esp_log.h"
#include "esp_timer.h"

namespace CODY {
namespace {

using SourceState = AccountDashboardPresentation::SourceState;
using Page = AccountDashboardPage;

constexpr char kTag[] = "CODY_account_dashboard";
constexpr DamageRect kContentBounds{73, 73, 393, 409};
constexpr CODY2D::Rect kHeadline{73, 79, 320, 46};
constexpr CODY2D::Rect kContextTitleBounds{53, 132, 360, 25};
constexpr CODY2D::Rect kPlanIconBounds{205, 134, 56, 56};
constexpr int kPlanMaskEdge = 16;
constexpr int kPlanMaskScale = 3;
constexpr uint16_t kWhite = UI::Palette::text;
constexpr uint16_t kMuted = UI::Palette::muted;
constexpr uint16_t kCyan = UI::Palette::cyan;
constexpr uint16_t kIndigo = Theme::dashboard_secondary;
constexpr uint16_t kGold = Theme::status_warning_content;
constexpr uint16_t kGreen = Theme::dashboard_positive;
constexpr uint16_t kDivider = Theme::dashboard_separator;
constexpr uint16_t kDarkTrack = Theme::dashboard_track;
constexpr uint16_t kChartBaseline = 318;
constexpr uint16_t kChartHeight = 100;
constexpr uint16_t kChartLeft = 79;
constexpr uint16_t kChartStep = 44;
constexpr uint16_t kCreditTileWidth = 42;
constexpr uint16_t kCreditTileStep = 46;
constexpr uint16_t kCreditTileHeight = 42;
constexpr uint8_t kCreditDotCount = 12;
constexpr uint16_t kCreditDotStep = 15;
constexpr uint16_t kCreditDotSize = 9;
constexpr int64_t kHistoryDayCount = 7;
constexpr int64_t kDaySeconds = 86400;

struct QuotaWindow {
    const char *label;
    uint16_t remaining;
    uint16_t top;
    uint16_t color;
    CounterReading reading;
    int64_t reset_epoch;
};

// operation: Failed account layout or raster operation.
// error: Original native failure returned unchanged.
esp_err_t result(const char *operation, esp_err_t error)
{
    if (error != ESP_OK) { ESP_LOGE(kTag, "%s failed (%s)", operation, esp_err_to_name(error)); }
    return error;
}

// observation: Aged canonical source and its original success/failure state.
SourceState source_state(const LUNASHELL::ComponentSnapshot &observation)
{
    if (observation.data_stale) { return SourceState::Stale; }
    return observation.data_valid && observation.health == LUNASHELL::DeviceHealth::Ready &&
        observation.last_error == ESP_OK ? SourceState::Current : SourceState::Unavailable;
}

// reading: Source chosen independently for this metric from the live or retained account.
SourceState reading_state(const CounterReading &reading)
{
    switch (reading.origin) {
    case CounterReading::Origin::Live: return SourceState::Current;
    case CounterReading::Origin::History: return SourceState::Saved;
    default: return SourceState::Unavailable;
    }
}

// state: Independently admitted live or historical numeric data.
bool displayable(SourceState state)
{
    return state == SourceState::Current || state == SourceState::Saved;
}

// epoch: Positive Unix timestamp supplied by the authenticated source.
// calendar: Receives the actual UTC calendar projection on success.
bool utc_calendar(int64_t epoch, std::tm &calendar)
{
    const auto value = static_cast<std::time_t>(epoch);
    if (epoch <= 0 || static_cast<int64_t>(value) != epoch) { return false; }
#ifdef _WIN32
    return gmtime_s(&calendar, &value) == 0;
#else
    return gmtime_r(&value, &calendar) != nullptr;
#endif
}

// presentation: Fixed display owner of the copied text.
// font: Immutable native text asset.
// text: Complete bounded ASCII text.
// bounds: Logical rectangle used to center the caption.
// color: Native RGB565 foreground.
// scale: Integer glyph enlargement admitted within the supplied logical bounds.
// left_aligned: Places a row label at the left edge of its reserved slot.
// Exception: Preserves native glyph errors or reports exhausted/invalid geometry.
esp_err_t add_caption(AccountDashboardPresentation &presentation, const CODY2D::MonoFont &font,
    const char *text, CODY2D::Rect bounds, uint16_t color, uint8_t scale = 1, bool left_aligned = false)
{
    const size_t length = std::strlen(text);
    if (presentation.caption_count >= presentation.captions.size() || length == 0 ||
        length >= sizeof(presentation.captions[0].text) || scale == 0 || font.height * scale > bounds.height) {
        return ESP_ERR_INVALID_SIZE;
    }
    if (presentation.caption_count == 0) {
        auto &caption = presentation.captions[0];
        std::memcpy(caption.text, text, length + 1U);
        caption.line.text = {caption.text, static_cast<uint16_t>(length)};
        ++presentation.caption_count;
        return ESP_OK;
    }
    uint32_t width = 0;
    esp_err_t error = CODY2D::measure_text_width(font, {text, static_cast<uint16_t>(length)}, width);
    if (error != ESP_OK) { return error; }
    if (width * scale > bounds.width) { return ESP_ERR_INVALID_SIZE; }
    auto &caption = presentation.captions[presentation.caption_count];
    std::memcpy(caption.text, text, length + 1U);
    caption.scale = scale;
    error = CODY2D::prepare_text_line(font, {caption.text, static_cast<uint16_t>(length)},
        {static_cast<int16_t>(bounds.x + (left_aligned ? 0 : (bounds.width - width * scale) / 2U)),
         static_cast<int16_t>(bounds.y + (bounds.height - font.height * scale) / 2U)}, color, caption.line);
    if (error == ESP_OK) { ++presentation.caption_count; }
    return error;
}

// presentation: Prepared page owner retaining this label.
// text: Bounded device caption.
// top: First row of the 25-pixel caption box.
// color: Native RGB565 foreground.
// Exception: Preserves the original caption preparation error.
esp_err_t add_detail(AccountDashboardPresentation &presentation, const char *text, uint16_t top,
    uint16_t color = kMuted)
{
    return add_caption(presentation, *presentation.body_font, text, {73, top, 320, 25}, color);
}

// presentation: Owns the caption through frame retirement.
// reading: Source and age for the exact value on this line.
// top: First raster row in the safe central chord.
esp_err_t add_reading_age(AccountDashboardPresentation &presentation, const CounterReading &reading, uint16_t top)
{
    if (reading.origin == CounterReading::Origin::Waiting) return ESP_OK;
    char text[32]{};
    format_counter_age(reading, text);
    return add_detail(presentation, text, top, reading.origin == CounterReading::Origin::History ? kGold : kMuted);
}

// presentation: Retained page receiving a general label.
// text: Complete label; never a measured value or status.
// top: Logical row top in the existing safe content column.
// color: Original semantic text color.
// Exception: Returns the original font measurement or caption preparation error.
esp_err_t add_system_detail(AccountDashboardPresentation &presentation, const char *text, uint16_t top,
    uint16_t color = kMuted)
{
    const CODY2D::Rect bounds{73, top, 320, 25};
    const CODY2D::MonoFont *font = nullptr;
    const auto error = Typography::label_font(text, bounds, *presentation.body_font, font);
    return error == ESP_OK ? add_caption(presentation, *font, text, bounds, color) : error;
}

// presentation: Prepared page owner retaining the headline or numeric value.
// text: Complete bounded ASCII display value.
// top: First row of the 42-pixel value box.
// color: Native RGB565 foreground.
// Exception: Preserves unsupported glyph, layout or buffer errors.
esp_err_t add_value(AccountDashboardPresentation &presentation, const char *text, uint16_t top,
    uint16_t color = kWhite)
{
    const auto &hero = *presentation.title_font;
    const auto &detail = *presentation.body_font;
    const auto length = static_cast<uint16_t>(std::strlen(text));
    uint32_t width = 0;
    const esp_err_t error = CODY2D::measure_text_width(hero, {text, length}, width);
    if (error != ESP_OK) { return error; }
    return add_caption(presentation, width <= 320 && hero.height <= 42 ? hero : detail,
        text, {73, top, 320, 42}, color);
}

// presentation: Prepared page owner.
// text: Full glyph string, bounded before any enlargement.
// bounds: Readout rectangle, with clearance from its labels and lateral controls.
// preferred_scale: Authored enlargement for the hero amount.
// color: Native RGB565 foreground.
// Exception: Preserves original native glyph or layout errors.
esp_err_t add_hero(AccountDashboardPresentation &presentation, const char *text,
    CODY2D::Rect bounds, uint8_t preferred_scale, uint16_t color)
{
    const auto &font = *presentation.title_font;
    const auto length = static_cast<uint16_t>(std::strlen(text));
    uint32_t width = 0;
    const esp_err_t error = CODY2D::measure_text_width(font, {text, length}, width);
    if (error != ESP_OK) { return error; }
    uint8_t scale = preferred_scale;
    while (scale > 1 && (width * scale > bounds.width || font.height * scale > bounds.height)) { --scale; }
    if (width <= bounds.width && font.height <= bounds.height) {
        return add_caption(presentation, font, text, bounds, color, scale);
    }
    return add_caption(presentation, *presentation.body_font, text, bounds, color);
}

// presentation: Fixed owner of chart and quota bar geometry.
// bounds: Nonempty admitted native rectangle.
// top: Gradient color on the first row.
// bottom: Gradient color on the last row.
// Exception: Rejects excess bars or an invalid rectangle.
esp_err_t add_bar(AccountDashboardPresentation &presentation, CODY2D::Rect bounds,
    uint16_t top, uint16_t bottom)
{
    if (presentation.bar_count >= presentation.bars.size() || bounds.width == 0 || bounds.height == 0 ||
        bounds.x < kContentBounds.left || bounds.y < kContentBounds.top ||
        bounds.x + bounds.width > kContentBounds.right || bounds.y + bounds.height > kContentBounds.bottom) {
        return ESP_ERR_INVALID_SIZE;
    }
    presentation.bars[presentation.bar_count++] = {bounds, top, bottom};
    return ESP_OK;
}

// presentation: Fixed owner of noninteractive decorative geometry.
// y: Logical row shared by both pages separated by this rule.
// Exception: Preserves an invalid geometry or bounded capacity error.
esp_err_t add_rule(AccountDashboardPresentation &presentation, uint16_t y)
{
    return add_bar(presentation, {94, y, 278, 2}, kDivider, kDivider);
}

// value: Actual count. Compact units use decimal powers and keep the integer observation unchanged.
// text: Fixed output buffer for the displayed quantity.
void format_count(uint64_t value, char (&text)[32])
{
    constexpr char units[]{' ', 'K', 'M', 'G', 'T', 'P', 'E'};
    unsigned unit = 0;
    uint64_t scale = 1;
    while (value / scale >= 1000U && unit + 1 < sizeof(units)) {
        scale *= 1000U;
        ++unit;
    }
    const auto whole = static_cast<unsigned long long>(value / scale);
    const unsigned decimal = unit == 0 ? 0 : static_cast<unsigned>(value % scale / (scale / 10U));
    if (unit == 0) { std::snprintf(text, sizeof(text), "%llu", whole); }
    else if (decimal == 0) { std::snprintf(text, sizeof(text), "%llu%c", whole, units[unit]); }
    else { std::snprintf(text, sizeof(text), "%llu.%u%c", whole, decimal, units[unit]); }
}

// basis_points: Exact reported remaining limit, validated against 10000.
// text: Receives a bounded decimal percent label.
void format_percent(uint16_t basis_points, char (&text)[32])
{
    const unsigned whole = basis_points / 100U;
    const unsigned fraction = basis_points % 100U;
    if (fraction == 0) { std::snprintf(text, sizeof(text), "%u%% left", whole); }
    else if (fraction % 10U == 0) { std::snprintf(text, sizeof(text), "%u.%u%% left", whole, fraction / 10U); }
    else { std::snprintf(text, sizeof(text), "%u.%02u%% left", whole, fraction); }
}

// reset: Next renewal instant reported for this specific allowance.
// clock: Supplies the device's selected time zone.
// text: Receives local month, day and time, a labelled UTC fallback or an unavailable status.
// Exception: None. A missing date does not invalidate a measured percentage.
void format_quota_reset(int64_t reset, const LUNASHELL::ClockSnapshot &clock, char (&text)[32])
{
    constexpr const char *months[]{"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    // A fixed offset belongs to this clock sample. The live PC preview and
    // the device can legitimately have different local timezone preferences.
    if (reset > 0 && clock.preferences_valid && clock.utc_offset_valid &&
        clock.timezone == LUNASHELL::ClockTimezone::FixedOffset &&
        clock.utc_offset_minutes >= -840 && clock.utc_offset_minutes <= 840 &&
        reset <= std::numeric_limits<int64_t>::max() - 840 * 60) {
        std::tm local_calendar{};
        if (utc_calendar(reset + static_cast<int64_t>(clock.utc_offset_minutes) * 60, local_calendar)) {
            std::snprintf(text, sizeof(text), "Resets %s %d, %02d:%02d", months[local_calendar.tm_mon],
                local_calendar.tm_mday, local_calendar.tm_hour, local_calendar.tm_min);
            return;
        }
    }
    LUNASHELL::ClockLocalCalendar local{};
    if (reset > 0 && clock.preferences_valid && LUNASHELL::project_clock_local_calendar(reset, local) == ESP_OK &&
        local.utc_epoch_seconds == reset && local.timezone == clock.timezone && local.month >= 1 && local.month <= 12) {
        std::snprintf(text, sizeof(text), "Resets %s %u, %02u:%02u", months[local.month - 1],
            static_cast<unsigned>(local.day), static_cast<unsigned>(local.hour), static_cast<unsigned>(local.minute));
        return;
    }
    std::tm utc{};
    if (utc_calendar(reset, utc)) {
        std::snprintf(text, sizeof(text), "Resets %s %d, %02d:%02d UTC", months[utc.tm_mon],
            utc.tm_mday, utc.tm_hour, utc.tm_min);
    } else {
        std::strcpy(text, "Reset time unavailable");
    }
}

// presentation: Fixed quota page owner.
// window: One independently observed live or saved allowance window.
// clock: Configured calendar for this window's renewal.
// Exception: Preserves any original native formatting or layout failure.
esp_err_t add_quota(AccountDashboardPresentation &presentation, const QuotaWindow &window,
    const LUNASHELL::ClockSnapshot &clock)
{
    char text[32]{};
    format_percent(window.remaining, text);
    esp_err_t error = add_system_detail(presentation, window.label, window.top, kGold);
    if (error != ESP_OK) { return error; }
    const auto value_top = static_cast<uint16_t>(window.top + 22U);
    constexpr uint16_t value_height = 42;
    error = add_hero(presentation, text, {73, value_top, 320, value_height}, 2, kWhite);
    if (error != ESP_OK) { return error; }

    if (source_state(clock) == SourceState::Current && clock.utc_epoch_seconds >= window.reset_epoch)
        std::strcpy(text, "Reset passed");
    else
        format_quota_reset(window.reset_epoch, clock, text);
    error = add_system_detail(presentation, text, static_cast<uint16_t>(value_top + value_height), kMuted);
    if (error != ESP_OK) { return error; }

    error = add_reading_age(presentation, window.reading, static_cast<uint16_t>(window.top + 86U));
    if (error != ESP_OK) return error;
    const uint16_t y = static_cast<uint16_t>(window.top + 111U);
    constexpr uint16_t width = 280;
    error = add_bar(presentation, {93, y, width, 7}, kDarkTrack, kDarkTrack);
    if (error != ESP_OK) { return error; }
    const auto filled = static_cast<uint16_t>(static_cast<uint32_t>(width) * window.remaining / 10000U);
    return filled == 0 ? ESP_OK : add_bar(presentation, {93, y, filled, 7}, window.color, window.color);
}

// presentation: Fixed quota page owner.
// account: Canonical short-window fields and transport state.
// weekly: Canonical weekly-window fields and transport state.
// clock: Configured calendar for the renewal timestamps.
// Exception: Preserves native rendering or formatting errors.
esp_err_t prepare_quota(AccountDashboardPresentation &presentation,
    const LUNASHELL::CodexAccountSnapshot &account, const LUNASHELL::CodexWeeklyLimitSnapshot &weekly,
    const LUNASHELL::ClockSnapshot &clock)
{
    const bool short_available = displayable(presentation.short_state);
    const bool weekly_available = displayable(presentation.weekly_state);
    if (!short_available && !weekly_available) {
        const bool elapsed = presentation.short_state == SourceState::Elapsed ||
            presentation.weekly_state == SourceState::Elapsed;
        const bool stale = presentation.short_state == SourceState::Stale ||
            presentation.weekly_state == SourceState::Stale;
        const char *message = elapsed ? "Waiting for new limits" : stale ? "Limits need an update" :
            "Waiting for first limits";
        return add_value(presentation, message, 212, kMuted);
    }

    char label[32]{};
    if (short_available) {
        const unsigned minutes = account.short_window_minutes;
        if (minutes < 60U) { std::snprintf(label, sizeof(label), "%u-minute limit", minutes); }
        else if (minutes % 60U == 0) { std::snprintf(label, sizeof(label), "%u-hour limit", minutes / 60U); }
        else { std::snprintf(label, sizeof(label), "%uh %um limit", minutes / 60U, minutes % 60U); }
    }
    const bool both = short_available && weekly_available;
    constexpr uint16_t single_top = 176;
    esp_err_t error = add_rule(presentation, 125);
    if (error == ESP_OK && short_available) {
        const uint16_t top = both ? 126 : single_top;
        error = add_quota(presentation, {label, account.short_remaining_basis_points, top, kCyan,
            presentation.account_reading, account.short_reset_unix_seconds}, clock);
    }
    if (error == ESP_OK && both) { error = add_rule(presentation, 245); }
    if (error == ESP_OK && weekly_available) {
        const uint16_t top = both ? 249 : single_top;
        error = add_quota(presentation,
            {"Weekly limit", weekly.remaining_basis_points, top, kIndigo, presentation.weekly_reading, weekly.reset_unix_seconds}, clock);
    }
    if (error == ESP_OK && !both &&
        (presentation.short_state == SourceState::Elapsed || presentation.weekly_state == SourceState::Elapsed)) {
        const char *pending = short_available ? "Waiting for weekly limit" : "Waiting for short limit";
        error = add_system_detail(presentation, pending, 315, kMuted);
    }
    return error;
}

// presentation: Fixed current-day page owner.
// account: Provider's literal dated token totals.
// Exception: Preserves original native glyph and layout errors.
esp_err_t prepare_today(AccountDashboardPresentation &presentation, const LUNASHELL::CodexAccountSnapshot &account)
{
    const bool available = displayable(presentation.account_state);
    const bool saved = presentation.account_state == SourceState::Saved;
    esp_err_t error = add_rule(presentation, 128);
    if (error != ESP_OK) { return error; }

    if (!available || presentation.utc_day <= 0) {
        const char *status = available ? "Device time unavailable" :
            presentation.account_state == SourceState::Stale ? "Daily data is stale" : "Daily data unavailable";
        return add_hero(presentation, status, {73, 175, 320, 144}, 1, kMuted);
    }

    char label[32] = "Tokens today (UTC)";
    int64_t day = presentation.utc_day;
    const auto *tokens = account.tokens_for_unix_day(day);
    if (tokens == nullptr) {
        const char *status = saved ? "No total for that day" : "No total for today";
        tokens = account.latest_tokens_before(presentation.utc_day, day);
        if (tokens == nullptr) {
            return add_value(presentation, saved ? "No saved daily total" : "No daily total reported", 210, kMuted);
        }
        error = add_detail(presentation, status, 151);
        if (error != ESP_OK) { return error; }
    }
    if (saved || day != presentation.utc_day) {
        std::tm calendar{};
        char date[12]{};
        if (!utc_calendar(day * kDaySeconds, calendar) ||
            std::strftime(date, sizeof(date), "%Y-%m-%d", &calendar) == 0) {
            return ESP_ERR_INVALID_SIZE;
        }
        std::snprintf(label, sizeof(label), "Tokens on %s", date);
    }

    char count[32]{};
    format_count(*tokens, count);
    error = add_hero(presentation, count, {73, 178, 320, 138}, 4, kWhite);
    if (error != ESP_OK) { return error; }
    return add_detail(presentation, label, 319, kWhite);
}

// value: Original count for this observed day.
// maximum: Maximum observed count in the same seven visible buckets.
uint16_t chart_height(uint64_t value, uint64_t maximum)
{
    if (value == 0 || maximum == 0) { return 0; }
    const auto height = static_cast<uint16_t>(static_cast<double>(value) / static_cast<double>(maximum) * kChartHeight);
    return std::max<uint16_t>(1, height);
}

// presentation: Fixed chart owner.
// account: Canonical dated counts, which may have gaps in the chart interval.
// first_day: Oldest of the seven complete calendar days.
// maximum: Maximum actually observed daily count.
// Exception: Returns original chart geometry or glyph preparation errors.
esp_err_t prepare_chart(AccountDashboardPresentation &presentation, const LUNASHELL::CodexAccountSnapshot &account,
    int64_t first_day, uint64_t maximum)
{
    constexpr const char *weekday[]{"Thu", "Fri", "Sat", "Sun", "Mon", "Tue", "Wed"};
    esp_err_t error = add_bar(presentation, {kChartLeft, kChartBaseline, 308, 2}, kDarkTrack, kDarkTrack);
    if (error != ESP_OK) { return error; }
    for (int64_t index = 0; index < kHistoryDayCount; ++index) {
        const auto x = static_cast<uint16_t>(kChartLeft + index * kChartStep);
        const int64_t day = first_day + index;
        if (const auto *tokens = account.tokens_for_unix_day(day)) {
            const uint16_t height = *tokens == 0 ? 2 : chart_height(*tokens, maximum);
            const bool newest = index == kHistoryDayCount - 1;
            error = add_bar(presentation,
                {static_cast<uint16_t>(x + 8U), static_cast<uint16_t>(kChartBaseline - height), 28, height},
                newest ? kCyan : kIndigo, newest ? Theme::account_newest_bar : Theme::account_older_bar);
        } else {
            error = add_caption(presentation, *presentation.body_font, "--", {x, 282, kChartStep, 30}, kMuted);
        }
        if (error != ESP_OK) { return error; }
        const char *label = weekday[day % kHistoryDayCount];
        error = add_caption(presentation, *presentation.body_font, label, {x, 323, kChartStep, 26}, kMuted);
        if (error != ESP_OK) { return error; }
    }
    std::tm first{};
    std::tm last{};
    const int64_t last_day = first_day + kHistoryDayCount - 1;
    if (!utc_calendar(first_day * kDaySeconds, first) || !utc_calendar(last_day * kDaySeconds, last)) {
        return add_detail(presentation, "Dates unavailable", 352);
    }
    char start[12]{};
    char end[12]{};
    if (std::strftime(start, sizeof(start), "%Y-%m-%d", &first) == 0 ||
        std::strftime(end, sizeof(end), "%Y-%m-%d", &last) == 0) {
        return ESP_ERR_INVALID_SIZE;
    }
    char range[32]{};
    std::snprintf(range, sizeof(range), "%s to %s", start, end);
    error = add_rule(presentation, 351);
    if (error != ESP_OK) { return error; }
    return add_detail(presentation, range, 357);
}

// presentation: Fixed seven-day page owner.
// account: Dated, independently valid provider buckets.
// Exception: Preserves the original native text or chart error.
esp_err_t prepare_history(AccountDashboardPresentation &presentation, const LUNASHELL::CodexAccountSnapshot &account)
{
    esp_err_t error = add_rule(presentation, 126);
    if (error != ESP_OK) { return error; }
    if (!displayable(presentation.account_state)) {
        const char *status = presentation.account_state == SourceState::Stale
            ? "Daily data is stale" : "Daily data unavailable";
        return add_value(presentation, status, 209, kMuted);
    }
    if (presentation.utc_day <= kHistoryDayCount) {
        return add_value(presentation, "Device time unavailable", 185, kMuted);
    }
    // UTC is the earlier or equal calendar day in every supported device time zone.
    const int64_t first_day = presentation.utc_day - kHistoryDayCount;
    uint64_t total = 0;
    uint64_t maximum = 0;
    uint8_t observed = 0;
    bool overflow = false;
    for (int64_t day = first_day; day < presentation.utc_day; ++day) {
        const auto *tokens = account.tokens_for_unix_day(day);
        if (tokens == nullptr) { continue; }
        ++observed;
        maximum = std::max(maximum, *tokens);
        if (std::numeric_limits<uint64_t>::max() - total < *tokens) { overflow = true; }
        if (!overflow) { total += *tokens; }
    }
    if (observed == 0) {
        return add_value(presentation, "No daily totals reported", 209, kMuted);
    }
    if (observed == kHistoryDayCount && !overflow) {
        char count[32]{};
        format_count(total, count);
        error = add_hero(presentation, count, {82, 133, 198, 80}, 2, kCyan);
        if (error != ESP_OK) { return error; }
        error = add_caption(presentation, *presentation.body_font, "Tokens", {280, 133, 104, 80}, kWhite);
    } else if (observed < kHistoryDayCount) {
        char coverage[32]{};
        std::snprintf(coverage, sizeof(coverage), "%u/7 days reported", static_cast<unsigned>(observed));
        error = add_value(presentation, coverage, 153, kWhite);
    } else {
        error = add_value(presentation, "Seven-day total unavailable", 153, kMuted);
    }
    if (error != ESP_OK) { return error; }
    return prepare_chart(presentation, account, first_day, maximum);
}

// value: Exact nonnegative whole count, without abbreviated units.
// text: Receives English thousands separators within its fixed 32-byte capacity.
void format_grouped_count(uint64_t value, char (&text)[32])
{
    char digits[21]{};
    std::snprintf(digits, sizeof(digits), "%llu", static_cast<unsigned long long>(value));
    const size_t length = std::strlen(digits);
    size_t destination = length + (length - 1U) / 3U;
    text[destination] = '\0';
    for (size_t remaining = length; remaining > 0; --remaining) {
        text[--destination] = digits[remaining - 1U];
        if (remaining > 1U && (length - remaining + 1U) % 3U == 0) {
            text[--destination] = ',';
        }
    }
}

// presentation: Owned context page, with separate slots for its label and measured value.
// label: Short name for the followed chat's metric.
// tokens: Exact token count reported by the current context observation.
// top: First raster row of this metric.
// Returns the original text preparation or geometry error.
esp_err_t add_context_count(AccountDashboardPresentation &presentation, const char *label,
    uint64_t tokens, uint16_t top)
{
    constexpr uint16_t label_left = 73;
    constexpr uint16_t right = 393;
    constexpr uint16_t column_gap = 8;
    constexpr uint16_t value_width = 224;
    char count[32]{};
    format_grouped_count(tokens, count);
    const auto &font = *presentation.body_font;
    uint32_t width = 0;
    auto error = CODY2D::measure_text_width(font, {count, static_cast<uint16_t>(std::strlen(count))}, width);
    if (error != ESP_OK) return error;
    if (width > value_width) {
        // Even the largest uint64_t fits this column when the group separators are omitted.
        std::snprintf(count, sizeof(count), "%llu", static_cast<unsigned long long>(tokens));
        error = CODY2D::measure_text_width(font, {count, static_cast<uint16_t>(std::strlen(count))}, width);
        if (error != ESP_OK) return error;
    }
    if (width > value_width) return ESP_ERR_INVALID_SIZE;
    const auto value_left = static_cast<uint16_t>(right - width);
    const auto label_width = static_cast<uint16_t>(value_left - column_gap - label_left);
    error = add_caption(presentation, Typography::secondary(), label,
        {label_left, top, label_width, 25}, kMuted, 1, true);
    if (error != ESP_OK) return error;
    return add_caption(presentation, font, count,
        {value_left, top, static_cast<uint16_t>(width), 25}, kWhite);
}

// value: Exact nonnegative balance in thousandths of one credit.
// text: Receives a grouped whole-credit value, rounded half up without overflow.
void format_credits(uint64_t value, char (&text)[32])
{
    const uint64_t whole = value / 1000U + (value % 1000U >= 500U ? 1U : 0U);
    format_grouped_count(whole, text);
}

// count: Number of centered tiles, including the separator slots.
constexpr uint16_t credit_tiles_left(uint8_t count)
{
    return static_cast<uint16_t>((466U + kCreditTileStep - kCreditTileWidth - count * kCreditTileStep) / 2U);
}

// presentation: Display owner of the exact settled number's per-character captions.
// text: Grouped balance from the same observation as the credit kind.
// top: First logical row of the tile faces.
// Exception: Returns the original text preparation error.
esp_err_t add_credit_tiles(AccountDashboardPresentation &presentation, const char *text, uint16_t top)
{
    const size_t length = std::strlen(text);
    presentation.credit_tile_top = top;
    if (length > 7) return add_hero(presentation, text, {73, top, 320, kCreditTileHeight}, 1, kCyan);
    const auto count = static_cast<uint8_t>(length);
    const uint16_t left = credit_tiles_left(count);
    for (uint8_t i = 0; i < count; ++i) {
        const char digit[]{text[i], '\0'};
        const auto x = static_cast<uint16_t>(left + i * kCreditTileStep);
        const auto error = add_caption(presentation, *presentation.title_font, digit,
            {x, top, kCreditTileWidth, kCreditTileHeight}, kWhite);
        if (error != ESP_OK) return error;
    }
    presentation.credit_tile_count = count;
    return ESP_OK;
}

// presentation: Owns the balance or percentage Counter and its copied captions.
// account: Canonical account data used only when its balance is current.
// Exception: Returns the original text preparation failure.
esp_err_t prepare_credit_counter(AccountDashboardPresentation &presentation,
    const LUNASHELL::CodexAccountSnapshot &account)
{
    const auto state = presentation.account_state;
    const auto kind = account.credits_kind;
    if (!displayable(state) || kind == LUNASHELL::CodexCreditKind::Unavailable)
        return add_value(presentation, "Waiting for first balance", 212, kMuted);
    if (kind == LUNASHELL::CodexCreditKind::Unlimited) {
        return add_hero(presentation, "Unlimited", {73, 186, 320, 62}, 1, kCyan);
    }

    constexpr uint16_t kTilesTop = 186;
    char label[32]{};
    if (presentation.page == Page::RemainingCredits) {
        format_grouped_count(account.credit_milliunits / 1000U, label);
        auto fraction = static_cast<unsigned>(account.credit_milliunits % 1000U);
        if (fraction != 0) {
            const size_t end = std::strlen(label);
            int decimals = 3;
            while (fraction % 10U == 0) {
                fraction /= 10U;
                --decimals;
            }
            std::snprintf(label + end, sizeof(label) - end, ".%0*u", decimals, fraction);
        }
        auto error = add_credit_tiles(presentation, label, kTilesTop);
        if (error != ESP_OK) return error;
        return add_detail(presentation, "Codex credit balance", 254);
    }

    // Bound the numerator before multiplication, even for a maximum-width balance.
    const uint64_t budget = uint64_t{presentation.credit_budget} * 1000U;
    const uint64_t balance = std::min(account.credit_milliunits, budget);
    const auto tenths = static_cast<unsigned>((balance * 1000U + budget / 2U) / budget);
    if (tenths % 10U == 0) {
        std::snprintf(label, sizeof(label), "%u%%", tenths / 10U);
    } else {
        std::snprintf(label, sizeof(label), "%u.%u%%", tenths / 10U, tenths % 10U);
    }
    auto error = add_credit_tiles(presentation, label, kTilesTop);
    if (error != ESP_OK) return error;
    presentation.credit_percent_tenths = static_cast<uint16_t>(tenths);
    char grouped_budget[32]{};
    format_grouped_count(presentation.credit_budget, grouped_budget);
    std::snprintf(label, sizeof(label), "Budget: %.15s credits", grouped_budget);
    return add_detail(presentation, label, 286);
}

// presentation: Fixed owner of the section label and right-aligned ticket artwork.
// top: Upper edge of the voucher heading slot.
// Exception: Preserves original native glyph, geometry or bounded-capacity errors.
esp_err_t add_voucher_label(AccountDashboardPresentation &presentation, uint16_t top)
{
    auto error = add_caption(presentation, *presentation.body_font, "Reset Vouchers",
        {93, top, 168, 32}, kWhite, 1, true);
    if (error != ESP_OK) { return error; }
    const auto upper = static_cast<uint16_t>(top + 5U);
    const CODY2D::Rect outline[]{
        {339, upper, 34, 2},
        {339, static_cast<uint16_t>(upper + 20U), 34, 2},
        {337, static_cast<uint16_t>(upper + 2U), 2, 6},
        {337, static_cast<uint16_t>(upper + 14U), 2, 6},
        {373, static_cast<uint16_t>(upper + 2U), 2, 6},
        {373, static_cast<uint16_t>(upper + 14U), 2, 6},
        {362, static_cast<uint16_t>(upper + 5U), 2, 4},
        {362, static_cast<uint16_t>(upper + 13U), 2, 4},
    };
    for (const auto &bounds : outline) {
        error = add_bar(presentation, bounds, kGold, kGold);
        if (error != ESP_OK) { return error; }
    }
    return ESP_OK;
}

// expiry: Actual UTC instant, or zero when Codex explicitly reports no expiry.
// clock: Canonical timezone preference for this device.
// text: Receives the configured local date or an explicit unavailable caption.
void format_voucher_date(uint32_t expiry, const LUNASHELL::ClockSnapshot &clock, char (&text)[32])
{
    if (expiry == 0) {
        std::strcpy(text, "No expiry");
        return;
    }
    constexpr const char *months[]{"January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December"};
    LUNASHELL::ClockLocalCalendar calendar{};
    const auto error = clock.preferences_valid ? LUNASHELL::project_clock_local_calendar(expiry, calendar) :
        ESP_ERR_INVALID_STATE;
    if (error != ESP_OK || calendar.timezone != clock.timezone || calendar.month < 1 || calendar.month > 12) {
        ESP_LOGW(kTag, "Voucher local date unavailable (%s)",
            esp_err_to_name(error != ESP_OK ? error : ESP_ERR_INVALID_RESPONSE));
        std::strcpy(text, "Local date unavailable");
        return;
    }
    std::snprintf(text, sizeof(text), "%u %s %u", unsigned(calendar.day),
        months[calendar.month - 1U], unsigned(calendar.year));
}

// presentation: Owns the three complete rows and their scroll region.
// clock: Canonical timezone preference, independent of credit freshness.
// top: Logical first row below the heading.
// Exception: Preserves the original formatting or native geometry error.
esp_err_t add_voucher_rows(AccountDashboardPresentation &presentation,
    const LUNASHELL::ClockSnapshot &clock, uint16_t top)
{
    const auto &list = presentation.voucher_list;
    const auto visible = std::min<size_t>(list.expiries.size(), list.count - list.first);
    constexpr uint16_t kRowStep = 29;
    for (size_t index = 0; index < visible; ++index) {
        const auto y = static_cast<uint16_t>(top + index * kRowStep);
        char number[8]{};
        std::snprintf(number, sizeof(number), "%u", unsigned(list.first + index + 1U));
        auto error = add_caption(presentation, *presentation.body_font, number, {93, y, 24, 25}, kGold);
        if (error != ESP_OK) return error;
        char date[32]{};
        format_voucher_date(list.expiries[index], clock, date);
        error = add_caption(presentation, *presentation.body_font, date, {128, y, 244, 25}, kWhite, 1, true);
        if (error != ESP_OK) return error;
    }
    const auto last = VoucherList::last_offset(list.count);
    if (last == 0) return ESP_OK;

    constexpr uint16_t kTrackHeight = VoucherList::kVisibleRows * kRowStep - 4U;
    constexpr uint16_t kThumbHeight = 19;
    const auto thumb_top = static_cast<uint16_t>(top + (kTrackHeight - kThumbHeight) * list.first / last);
    // The heading and the complete rows share one swipe region, clear of both arrows.
    presentation.voucher_bounds = {73, static_cast<uint16_t>(top - 40U), 320, kTrackHeight + 40U};
    auto error = add_bar(presentation, {380, top, 2, kTrackHeight}, kDarkTrack, kDarkTrack);
    if (error != ESP_OK) return error;
    return add_bar(presentation, {380, thumb_top, 2, kThumbHeight}, kGold, kGold);
}

// presentation: Fixed credits page owner.
// account: Selected live or historical balance.
// voucher_count: Count selected independently from the balance.
// clock: Canonical timezone preference used for date projection.
// Exception: Preserves original native label or formatting errors.
esp_err_t prepare_credits(AccountDashboardPresentation &presentation, const LUNASHELL::CodexAccountSnapshot &account,
    const LUNASHELL::ClockSnapshot &clock, uint32_t voucher_count)
{
    const bool observed = displayable(presentation.account_state);
    const bool finite = observed && account.credits_kind == LUNASHELL::CodexCreditKind::Finite;
    const bool unlimited = observed && account.credits_kind == LUNASHELL::CodexCreditKind::Unlimited;
    const bool balance = finite || unlimited;
    const auto &list = presentation.voucher_list;
    const bool count_valid = presentation.voucher_reading.origin != CounterReading::Origin::Waiting;
    const bool vouchers = count_valid || list.current;
    esp_err_t error = add_bar(presentation, {99, 102, 44, 2}, kCyan, kCyan);
    if (error != ESP_OK) { return error; }
    error = add_bar(presentation, {323, 102, 44, 2}, kCyan, kCyan);
    if (error != ESP_OK) { return error; }
    if (!balance && !vouchers) {
        return add_value(presentation, "Waiting for first balance", 212, kMuted);
    }

    if (balance) {
        char credits[32]{};
        if (finite) { format_credits(account.credit_milliunits, credits); }
        const uint16_t top = vouchers ? 127 : 158;
        error = add_reading_age(presentation, presentation.account_reading, top);
        if (error != ESP_OK) { return error; }
        const auto value_top = static_cast<uint16_t>(top + 26);
        error = finite ? add_credit_tiles(presentation, credits, value_top) :
            add_hero(presentation, "Unlimited", {73, value_top, 320, 68}, 1, kCyan);
        if (error != ESP_OK) return error;
        if (finite && account.credit_remaining_tenths <= 1000U) {
            const auto tenths = account.credit_remaining_tenths;
            char percentage[32]{};
            std::snprintf(percentage, sizeof(percentage), "%u.%u%% left", tenths / 10U, tenths % 10U);
            error = add_caption(presentation, Typography::secondary(), percentage,
                {73, static_cast<uint16_t>(value_top + 48U), 320, 19}, kWhite);
            if (error != ESP_OK) return error;
            presentation.credit_percent_tenths = tenths;
        }
        if (error != ESP_OK || !vouchers) { return error; }
        error = add_rule(presentation, 239);
        if (error != ESP_OK) { return error; }
    }

    const uint16_t top = balance ? 247 : 172;
    error = add_voucher_label(presentation, top);
    if (error != ESP_OK) { return error; }
    if (count_valid) {
        char count[32]{};
        format_count(voucher_count, count);
        error = add_caption(presentation, *presentation.body_font, count, {261, top, 68, 32}, kMuted);
        if (error != ESP_OK) return error;
    }
    const auto row_top = static_cast<uint16_t>(top + 40U);
    if (list.current && list.count != 0) {
        error = add_voucher_rows(presentation, clock, row_top);
    } else {
        const char *status = count_valid && voucher_count == 0 ? "No reset vouchers" :
            list.current ? "No expiry dates reported" : list.stale ? "Expiry dates are stale" : "Expiry dates unavailable";
        error = add_detail(presentation, status, row_top);
    }
    return error == ESP_OK ? add_reading_age(presentation, presentation.voucher_reading,
        static_cast<uint16_t>(row_top + (list.current && list.count != 0 ? 80U : 31U))) : error;
}

struct PlanAppearance {
    const char *label = nullptr;
    CODY2D::ActionIcon icon = CODY2D::ActionIcon::None;
    uint16_t color = kMuted;
    const char *price = nullptr;
};

// account: Current authenticated account snapshot with a bounded optional plan token.
// fallback: Receives a readable label for a newly reported plan.
PlanAppearance account_plan_appearance(const LUNASHELL::CodexAccountSnapshot &account,
    char (&fallback)[sizeof(LUNASHELL::CodexAccountSnapshot::plan)])
{
    using Icon = CODY2D::ActionIcon;
    struct PlanEntry {
        std::string_view token;
        PlanAppearance appearance;
    };
    // Public US list prices are the baseline for bridges predating plan projections.
    // App Server reports a plan type, which does not establish the user's invoice.
    static constexpr char pro_price[] = "100/200/500 USD/mo";
    static constexpr PlanEntry plans[] = {
        {"free", {"Free", Icon::PlanFree, kCyan, "0 USD/mo"}},
        {"go", {"Go", Icon::Arrow, kCyan, "8 USD/mo"}},
        {"plus", {"Plus", Icon::PlanPlus, kCyan, "20 USD/mo"}},
        {"pro", {"ChatGPT Pro", Icon::PlanPro, kIndigo, pro_price}},
        {"prolite", {"ChatGPT Pro", Icon::PlanPro, kIndigo, pro_price}},
        {"promax", {"ChatGPT Pro", Icon::PlanPro, kIndigo, pro_price}},
        {"team", {"Business", Icon::PlanBusiness, kCyan, "25 USD/user/mo"}},
        // An older bridge could normalize usage-based Business to this same token.
        {"business", {"Business", Icon::PlanBusiness, kCyan}},
        {"ent26", {"Enterprise", Icon::PlanEnterprise, kCyan}},
        {"enterprise", {"Enterprise", Icon::PlanEnterprise, kCyan}},
        {"edu", {"Edu", Icon::PlanEducation, kCyan}},
        {"edu_plus", {"Edu Plus", Icon::PlanEducation, kCyan}},
        {"edu_pro", {"Edu Pro", Icon::PlanEducation, kCyan}},
    };
    const char *const end = account.plan + sizeof(account.plan);
    const char *const terminator = std::find(account.plan, end, '\0');
    if (terminator == account.plan || terminator == end ||
        !std::all_of(account.plan, terminator, [](char letter) { return letter >= 32 && letter <= 126; })) {
        return {};
    }
    const std::string_view token{account.plan, static_cast<size_t>(terminator - account.plan)};
    if (token == "unknown") { return {}; }
    for (const auto &plan : plans) {
        if (plan.token == token) { return plan.appearance; }
    }
    for (size_t index = 0; index < token.size(); ++index) {
        const char letter = token[index];
        fallback[index] = letter >= 'a' && letter <= 'z' ? static_cast<char>(letter - 'a' + 'A') : letter;
        if (letter == '_') { fallback[index] = ' '; }
    }
    fallback[token.size()] = '\0';
    return {fallback, Icon::PlanAccount, kMuted};
}

// presentation: Fixed account page owner.
// account: Authenticated ChatGPT account metadata without an email or account identifier.
// Exception: Returns the original native text or geometry error.
esp_err_t prepare_account(AccountDashboardPresentation &presentation, const LUNASHELL::CodexAccountSnapshot &account)
{
    if (presentation.account_state != SourceState::Current) {
        const bool stale = presentation.account_state == SourceState::Stale;
        const bool saved = presentation.account_state == SourceState::Saved;
        presentation.plan_icon = CODY2D::ActionIcon::PlanAccount;
        presentation.plan_icon_color = stale || saved ? kGold : kIndigo;
        const char *status = stale ? "Account data stale" :
            saved ? "Saved account data" : "Account unavailable";
        auto error = add_value(presentation, status, 210, stale || saved ? kGold : kWhite);
        if (error != ESP_OK) { return error; }
        error = add_detail(presentation,
            stale || saved ? "Live details unavailable" : "No account details received", 270);
        if (error != ESP_OK) { return error; }
        return add_detail(presentation, "Check Codex on your PC", 301);
    }
    char fallback[sizeof(account.plan)]{};
    const PlanAppearance plan = account_plan_appearance(account, fallback);
    const char *label = account.plan_label[0] != '\0' ? account.plan_label : plan.label;
    const char *price = account.plan_projection_supported ? account.plan_price : plan.price;
    uint16_t status_top = account.workspace_messages_valid ? 171 : 212;
    if (label != nullptr) {
        presentation.plan_icon = plan.icon != CODY2D::ActionIcon::None
            ? plan.icon : CODY2D::ActionIcon::PlanAccount;
        presentation.plan_icon_color = plan.color;
        presentation.plan_mask_valid = account.plan_icon_valid;
        if (presentation.plan_mask_valid) {
            static_assert(sizeof(account.plan_icon) == kPlanMaskEdge * kPlanMaskEdge / 8);
            std::copy_n(account.plan_icon, presentation.plan_mask.size(), presentation.plan_mask.begin());
        }
        esp_err_t error = add_value(presentation, label, 192);
        if (error != ESP_OK) { return error; }
        status_top = 247;
        if (price != nullptr && price[0] != '\0') {
            error = add_detail(presentation, price, 237, kCyan);
            if (error != ESP_OK) { return error; }
            error = add_system_detail(presentation, "US list price", 263);
            if (error != ESP_OK) { return error; }
            status_top = 291;
        }
    }
    presentation.account_status_dot.bounds = {117, static_cast<uint16_t>(status_top + 8), 10, 10};
    presentation.account_status_dot.top_color = kGreen;
    presentation.account_status_dot.bottom_color = kGreen;
    esp_err_t error = add_detail(presentation, "ChatGPT connected", status_top, kWhite);
    if (error != ESP_OK) { return error; }
    if (!account.workspace_messages_valid) { return ESP_OK; }
    error = add_rule(presentation, status_top + 29);
    if (error != ESP_OK) { return error; }
    error = add_detail(presentation, "Workspace messages", status_top + 33, kCyan);
    if (error != ESP_OK) { return error; }
    char count[32]{};
    format_count(account.workspace_messages, count);
    const char *message_count = account.workspace_messages == 0 ? "No active messages" : count;
    return add_value(presentation, message_count, status_top + 59);
}

// bar: Prepared logical chart or allowance bar.
// strip: Valid borrowed RGB565 tile.
// first_row: Logical y origin of the tile.
// first_column: Logical x origin of the tile.
void draw_bar(const AccountDashboardPresentation::Bar &bar, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column)
{
    const auto bounds = bar.bounds;
    const int left = std::max<int>(first_column, bounds.x);
    const int right = std::min<int>(first_column + strip.width, bounds.x + bounds.width);
    const int top = std::max<int>(first_row, bounds.y);
    const int bottom = std::min<int>(first_row + strip.height, bounds.y + bounds.height);
    if (left >= right) { return; }
    for (int y = top; y < bottom; ++y) {
        const auto level = static_cast<uint8_t>(bar.top_color == bar.bottom_color || bounds.height == 1
            ? 0 : (y - bounds.y) * 255 / (bounds.height - 1));
        const auto native = CODY2D::blend_rgb565(bar.bottom_color, bar.top_color, level);
        const auto stored = CODY2D::rgb565_native_to_stored(native, strip.byte_order);
        auto *row = strip.pixels + (y - first_row) * strip.stride + left - first_column;
        std::fill_n(row, right - left, stored);
    }
}

// caption: Prepared native glyphs with a logical integer enlargement.
// strip: Valid borrowed RGB565 tile.
// first_row: Logical y origin of the tile.
// first_column: Logical x origin of the tile.
// Exception: Preserves the native source glyph raster error.
esp_err_t draw_scaled_caption(const AccountDashboardPresentation::Caption &caption,
    CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    const auto &line = caption.line;
    const int scale = caption.scale;
    const int origin_x = line.origin.x;
    const int origin_y = line.origin.y;
    const int left = std::max<int>(first_column, origin_x);
    const int right = std::min<int>(first_column + strip.width, origin_x + line.bounds.width * scale);
    const int top = std::max<int>(first_row, origin_y);
    const int bottom = std::min<int>(first_row + strip.height, origin_y + line.bounds.height * scale);
    if (left >= right || top >= bottom) { return ESP_OK; }

    // Reuse the native glyph raster as an alpha row. Enlarged lines are at
    // least 2x in the 320-pixel square, so the only scratch is 320 bytes.
    uint16_t alpha[160];
    const auto width = line.bounds.width;
    if (width > sizeof(alpha) / sizeof(alpha[0])) { return ESP_ERR_INVALID_SIZE; }
    const CODY2D::Surface source{alpha, width, 1, width, 160};
    auto mask = line;
    mask.color = 0xFFFF;
    int previous_row = -1;
    for (int y = top; y < bottom; ++y) {
        const int row = (y - origin_y) / scale;
        if (row != previous_row) {
            std::fill_n(alpha, width, 0);
            const esp_err_t error = CODY2D::draw_text_rows(mask, mask.text.length, source,
                static_cast<uint16_t>(origin_y + row), static_cast<uint16_t>(origin_x));
            if (error != ESP_OK) { return error; }
            previous_row = row;
        }
        auto *pixel = strip.pixels + (y - first_row) * strip.stride + left - first_column;
        for (int x = left; x < right; ++x, ++pixel) {
            const unsigned level = (alpha[(x - origin_x) / scale] >> 5U) & 63U;
            if (level == 0) { continue; }
            const auto background = CODY2D::rgb565_stored_to_native(*pixel, strip.byte_order);
            const auto color = CODY2D::blend_rgb565(line.color, background,
                static_cast<uint8_t>((level * 255U + 31U) / 63U));
            *pixel = CODY2D::rgb565_native_to_stored(color, strip.byte_order);
        }
    }
    return ESP_OK;
}

// presentation: Prepared plugin icon mask and display accent.
// strip: Valid borrowed RGB565 tile.
// first_row: Logical tile y origin.
// first_column: Logical tile x origin.
void draw_plan_mask(const AccountDashboardPresentation &presentation, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column)
{
    constexpr int size = kPlanMaskEdge * kPlanMaskScale;
    constexpr int icon_x = kPlanIconBounds.x + (kPlanIconBounds.width - size) / 2;
    constexpr int icon_y = kPlanIconBounds.y + (kPlanIconBounds.height - size) / 2;
    const int left = std::max<int>(first_column, icon_x);
    const int right = std::min<int>(first_column + strip.width, icon_x + size);
    const int top = std::max<int>(first_row, icon_y);
    const int bottom = std::min<int>(first_row + strip.height, icon_y + size);
    if (left >= right || top >= bottom) { return; }

    const auto color = CODY2D::rgb565_native_to_stored(presentation.plan_icon_color, strip.byte_order);
    for (int y = top; y < bottom; ++y) {
        const int row = (y - icon_y) / kPlanMaskScale;
        const auto *mask = presentation.plan_mask.data() + row * (kPlanMaskEdge / 8);
        auto *pixels = strip.pixels + (y - first_row) * strip.stride;
        for (int column = (left - icon_x) / kPlanMaskScale; column < kPlanMaskEdge; ++column) {
            const int cell_x = icon_x + column * kPlanMaskScale;
            if (cell_x >= right) { break; }
            if ((mask[column / 8] & (0x80U >> (column % 8))) == 0) { continue; }
            const int run_start = std::max(cell_x, left);
            const int run_end = std::min(cell_x + kPlanMaskScale, right);
            std::fill_n(pixels + run_start - first_column, run_end - run_start, color);
        }
    }
}

// presentation: Prepared Credits balance and optional same-balance percentage.
// strip: Borrowed native RGB565 tile.
// first_row: Logical tile y origin.
// first_column: Logical tile x origin.
// Exception: Preserves the first native face or gauge raster error.
esp_err_t draw_credit_tiles(const AccountDashboardPresentation &presentation,
    CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    if (presentation.credit_tile_count == 0 && presentation.credit_percent_tenths == UINT16_MAX) return ESP_OK;
    const auto top = presentation.credit_tile_top;
    const auto left = credit_tiles_left(presentation.credit_tile_count);
    for (uint8_t i = 0; i < presentation.credit_tile_count; ++i) {
        const auto x = static_cast<uint16_t>(left + i * kCreditTileStep);
        CODY2D::CapsuleControl face{};
        face.bounds = {x, top, kCreditTileWidth, kCreditTileHeight};
        face.corner_radius = 5;
        face.enabled = true;
        face.top_color = Theme::firmware_reset_countdown_tiletop;
        face.bottom_color = Theme::firmware_reset_countdown_tilebottom;
        auto error = CODY2D::draw_capsule_rows(face, strip, first_row, first_column);
        if (error != ESP_OK) return error;
        constexpr auto hinge = Theme::firmware_reset_countdown_hinge;
        draw_bar({{x, static_cast<uint16_t>(top + kCreditTileHeight / 2U), kCreditTileWidth, 1},
            hinge, hinge}, strip, first_row, first_column);
    }
    if (presentation.credit_percent_tenths == UINT16_MAX) return ESP_OK;
    const auto tenths = presentation.credit_percent_tenths;
    const bool counter = presentation.page == Page::RemainingCreditsPercentage;
    const unsigned dot_count = counter ? 16U : kCreditDotCount;
    const auto left_dot = (466U - ((dot_count - 1U) * kCreditDotStep + kCreditDotSize)) / 2U;
    const auto lit = (tenths * dot_count + 500U) / 1000U;
    const auto active = tenths <= 150U ? Theme::dashboard_attention : tenths <= 500U ? kGold : kGreen;
    for (unsigned i = 0; i < dot_count; ++i) {
        CODY2D::CapsuleControl dot{};
        dot.bounds = {static_cast<uint16_t>(left_dot + i * kCreditDotStep),
            static_cast<uint16_t>(top + 70U), kCreditDotSize, kCreditDotSize};
        dot.corner_radius = kCreditDotSize / 2U;
        dot.enabled = true;
        const unsigned position = counter ? dot_count - i - 1U : i;
        auto color = active;
        if (counter && tenths <= 200U) {
            color = position < 2U ? Theme::dashboard_attention : kGold;
        }
        dot.top_color = dot.bottom_color = position < lit ? color : kDarkTrack;
        const auto error = CODY2D::draw_capsule_rows(dot, strip, first_row, first_column);
        if (error != ESP_OK) return error;
    }
    return ESP_OK;
}

// state: Immutable presentation borrowed until the display frame retires.
// strip: Borrowed native tile with its original stride and byte order.
// first_row: Logical tile y origin.
// first_column: Logical tile x origin.
// Exception: Returns the original native surface or text raster failure.
esp_err_t draw_rows(const void *state, CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    if (state == nullptr) { return result("draw state", ESP_ERR_INVALID_ARG); }
    const auto &presentation = *static_cast<const AccountDashboardPresentation *>(state);
    if (!presentation.valid) { return result("draw state", ESP_ERR_INVALID_STATE); }
    esp_err_t error = CODY2D::validate_surface(strip);
    if (error != ESP_OK) { return result("draw tile", error); }
    for (uint8_t index = 0; index < presentation.bar_count; ++index) {
        draw_bar(presentation.bars[index], strip, first_row, first_column);
    }
    if (!presentation.context_page && (presentation.page == Page::Credits ||
        presentation.page == Page::RemainingCredits || presentation.page == Page::RemainingCreditsPercentage)) {
        error = draw_credit_tiles(presentation, strip, first_row, first_column);
    }
    if (error == ESP_OK && presentation.plan_mask_valid) {
        draw_plan_mask(presentation, strip, first_row, first_column);
    } else if (presentation.plan_icon != CODY2D::ActionIcon::None) {
        error = CODY2D::draw_action_icon_rows(presentation.plan_icon, kPlanIconBounds,
            presentation.plan_icon_color, strip, first_row, first_column);
    }
    if (error == ESP_OK && presentation.account_status_dot.bounds.width != 0) {
        error = CODY2D::draw_capsule_rows(presentation.account_status_dot, strip, first_row, first_column);
    }
    for (uint8_t index = 0; error == ESP_OK && index < presentation.caption_count; ++index) {
        const auto &caption = presentation.captions[index];
        error = index == 0 ? ESP_OK : caption.scale > 1 ? draw_scaled_caption(caption, strip, first_row, first_column) :
            CODY2D::draw_text_rows(caption.line, caption.line.text.length, strip, first_row, first_column);
    }
    if (error == ESP_OK && presentation.context_page) {
        error = draw_chat_caption(presentation.chat_title.line, kContextTitleBounds, strip, first_row, first_column);
    }
    return result("draw rows", error);
}

// presentation: Prepared central page retained through raster retirement.
// content: Receives the native draw callback and bounded revision.
esp_err_t attach_content(const AccountDashboardPresentation &presentation, SceneContent &content)
{
    content = {};
    content.bounds = kContentBounds;
    if (presentation.context_page) {
        content.bounds.left = kContextTitleBounds.x;
        content.bounds.right = kContextTitleBounds.x + kContextTitleBounds.width;
    }
    content.state = &presentation;
    content.revision = presentation.revision;
    content.draw_rows = draw_rows;
    return prepare_styled_title(presentation.captions[0].line.text, kHeadline, content.heading, 3, true);
}

// source: Canonical transport/source state for this allowance.
// reset: Optional positive App Server reset timestamp in Unix seconds.
// now: Current canonical clock seconds or zero when unavailable.
SourceState quota_state(SourceState source, int64_t reset, int64_t now)
{
    return source == SourceState::Current && reset > 0 && now >= reset ? SourceState::Elapsed : source;
}

// metric: Independently projected native counter and original freshness state.
SourceState metric_state(const PanelMetric &metric)
{
    switch (metric.state) {
    case PanelValueState::Current: return SourceState::Current;
    case PanelValueState::Stale: return SourceState::Stale;
    case PanelValueState::Invalid: return SourceState::Invalid;
    default: return SourceState::Unavailable;
    }
}

// observation: Coherent canonical chat identity and explicit compaction validity.
// inputs: Existing technical projection, including stale/orphaned lifecycle handling.
// Returns null when no compaction observation belongs to the followed chat.
const char *compaction_text(const LUNASHELL::CodexTechnicalObservation &observation, const PanelInputs &inputs)
{
    using State = LUNASHELL::CodexCompactionState;
    switch (inputs.compaction) {
    case State::Active: return "Compacting context";
    case State::Refreshed: return inputs.counters_pending ? "Waiting for new counters" : "Context refreshed";
    case State::Orphaned: return "Compaction partly observed";
    case State::Interrupted: return "Compaction interrupted";
    case State::Stale: return "Compaction update is stale";
    case State::None: break;
    default: return "Invalid data";
    }
    const auto &technical = observation.technical;
    const auto &activity = observation.link.activity;
    const bool same_owner = technical.data_valid && activity.data_valid && technical.chat_id[0] != '\0' &&
        inputs.chat_id[0] != '\0' && std::strcmp(technical.chat_id, inputs.chat_id) == 0 &&
        technical.revision == activity.revision;
    if (!technical.compaction_valid || technical.compaction == State::None || !same_owner) { return nullptr; }
    if (source_state(technical) != SourceState::Current || inputs.link != PanelValueState::Current ||
        inputs.activity != PanelValueState::Current || !inputs.connected) { return "Compaction update is stale"; }
    return nullptr;
}

} // namespace

// observation: Current followed-chat and technical metadata.
// now_us: Monotonic time used to qualify the metrics and compaction.
// Returns false when the projection fails or no tracked chat or measurements are known.
bool context_dashboard_has_data(const LUNASHELL::CodexTechnicalObservation &observation, int64_t now_us)
{
    PanelInputs inputs{};
    if (project_companion_panel_inputs(observation.link, observation.technical, now_us,
            observation.firmware_version, inputs) != ESP_OK) return false;
    // The first measurement can arrive after the hook selects this chat.
    const bool tracked = inputs.chat_id[0] != '\0' &&
        (inputs.activity == PanelValueState::Current || inputs.activity == PanelValueState::Stale);
    return tracked ||
        (inputs.capacity.state == PanelValueState::Current && inputs.capacity.value > 0) ||
        (inputs.compaction != LUNASHELL::CodexCompactionState::None &&
         inputs.compaction != LUNASHELL::CodexCompactionState::Stale);
}

// page: Explicit account page independent of device navigation.
// live_account: Aged account-level App Server observation with independent optional fields.
// live_weekly: Aged weekly allowance, separate from the other observations.
// clock: Aged device clock used for calendar day boundaries and elapsed limits.
// title_font: Immutable headline and numeric glyphs.
// body_font: Immutable date and detail glyphs.
// presentation: Persistent owner, mutated only after the prior frame retires.
// content: Receives the central draw callback without lateral navigation.
// saved: Dated historical data for the retained pairing, selected only while disconnected.
// vouchers: Current expiry viewport, independent of the observed balance.
// credit_budget: User reference in whole credits, required for Remaining credits percentage.
// Exception: Returns the original native preparation failure.
esp_err_t prepare_account_dashboard(AccountDashboardPage page,
    const LUNASHELL::CodexAccountSnapshot &live_account, const LUNASHELL::CodexWeeklyLimitSnapshot &live_weekly,
    const LUNASHELL::ClockSnapshot &clock, const CODY2D::MonoFont &title_font,
    const CODY2D::MonoFont &body_font, AccountDashboardPresentation &presentation, SceneContent &content,
    const LUNASHELL::CodexSavedSnapshot *saved, const VoucherList &vouchers, uint32_t credit_budget)
{
    if (page > Page::RemainingCreditsPercentage ||
        (page == Page::RemainingCreditsPercentage && credit_budget == 0)) {
        return result("page identity or credit budget", ESP_ERR_INVALID_ARG);
    }
    static constexpr LUNASHELL::CodexSavedSnapshot empty_history{};
    const auto &history = saved ? *saved : empty_history;
    const int64_t now_us = esp_timer_get_time();
    const int64_t now = source_state(clock) == SourceState::Current ? clock.utc_epoch_seconds : 0;
    const bool dated_page = page == Page::Today || page == Page::LastSevenDays;
    const bool quota = page == Page::QuotaWindows;
    const bool balance = page == Page::Credits || page == Page::RemainingCredits || page == Page::RemainingCreditsPercentage;
    CounterReading account_reading{}, weekly_reading{}, voucher_reading{};
    if (quota) {
        account_reading = counter_reading(live_account, live_account.source_age_at_receive_ms,
            live_account.short_window_minutes != 0, history.short_stamp, now_us, now);
        weekly_reading = counter_reading(live_weekly, live_weekly.source_age_at_receive_ms,
            live_weekly.reset_unix_seconds > 0, history.weekly_stamp, now_us, now);
    } else if (dated_page) {
        account_reading = counter_reading(live_account, live_account.source_age_at_receive_ms,
            live_account.daily_valid_mask != 0, history.daily_stamp, now_us, now);
    } else if (balance) {
        account_reading = counter_reading(live_account, live_account.source_age_at_receive_ms,
            live_account.credits_kind != LUNASHELL::CodexCreditKind::Unavailable, history.credits_stamp, now_us, now);
        if (page == Page::Credits) {
            voucher_reading = counter_reading(live_account, live_account.source_age_at_receive_ms,
                live_account.reset_vouchers_valid, history.vouchers_stamp, now_us, now);
        }
    }
    const bool saved_account = account_reading.origin == CounterReading::Origin::History;
    const auto &account = saved_account ? history.account : live_account;
    const auto &weekly = weekly_reading.origin == CounterReading::Origin::History ? history.weekly : live_weekly;
    const SourceState account_state = page == Page::Account ? source_state(live_account) : reading_state(account_reading);
    const int64_t day_reference = saved_account && history.daily_stamp.observed_utc > 0 ? history.daily_stamp.observed_utc : now;
    const int64_t utc_day = dated_page && day_reference > 0 ? day_reference / kDaySeconds : -1;
    SourceState weekly_state = SourceState::Unavailable;
    SourceState short_state = SourceState::Unavailable;
    if (quota) {
        weekly_state = quota_state(reading_state(weekly_reading), weekly.reset_unix_seconds, now);
        short_state = quota_state(account_state, account.short_reset_unix_seconds, now);
        if (weekly.remaining_basis_points > 10000U) weekly_state = SourceState::Unavailable;
        if (account.short_window_minutes == 0 || account.short_remaining_basis_points > 10000U)
            short_state = SourceState::Unavailable;
    }
    const int64_t account_at_us = page == Page::Account ? account.last_success_at_us : account_reading.revision;
    const int64_t weekly_at_us = weekly_reading.revision;
    const bool local_dates = page == Page::Credits || page == Page::QuotaWindows;
    const int8_t voucher_timezone = local_dates && clock.preferences_valid
        ? static_cast<int8_t>(clock.timezone) : -1;
    const bool voucher_offset_valid = local_dates && clock.preferences_valid && clock.utc_offset_valid;
    const int16_t voucher_offset_minutes = voucher_offset_valid ? clock.utc_offset_minutes : 0;
    if (presentation.valid && !presentation.context_page && presentation.page == page && presentation.account_state == account_state &&
        presentation.account_reading == account_reading && presentation.weekly_reading == weekly_reading &&
        presentation.voucher_reading == voucher_reading &&
        presentation.weekly_state == weekly_state && presentation.short_state == short_state &&
        presentation.account_at_us == account_at_us && presentation.weekly_at_us == weekly_at_us &&
        presentation.utc_day == utc_day && presentation.title_font == &title_font && presentation.body_font == &body_font &&
        presentation.credit_budget == credit_budget && presentation.voucher_list == vouchers &&
        presentation.voucher_timezone == voucher_timezone &&
        presentation.voucher_offset_valid == voucher_offset_valid &&
        presentation.voucher_offset_minutes == voucher_offset_minutes) {
        return attach_content(presentation, content);
    }
    if (presentation.revision == std::numeric_limits<uint32_t>::max()) {
        return result("page revision", ESP_ERR_INVALID_STATE);
    }
    presentation.valid = false;
    presentation.context_page = false;
    presentation.caption_count = 0;
    presentation.bar_count = 0;
    presentation.account_status_dot = {};
    presentation.credit_tile_count = 0;
    presentation.credit_percent_tenths = UINT16_MAX;
    presentation.credit_budget = credit_budget;
    presentation.voucher_bounds = {};
    presentation.voucher_list = vouchers;
    presentation.voucher_timezone = voucher_timezone;
    presentation.voucher_offset_valid = voucher_offset_valid;
    presentation.voucher_offset_minutes = voucher_offset_minutes;
    presentation.plan_icon = CODY2D::ActionIcon::None;
    presentation.plan_mask_valid = false;
    presentation.page = page;
    presentation.account_reading = account_reading;
    presentation.weekly_reading = weekly_reading;
    presentation.voucher_reading = voucher_reading;
    presentation.account_state = account_state;
    presentation.weekly_state = weekly_state;
    presentation.short_state = short_state;
    presentation.account_at_us = account_at_us;
    presentation.weekly_at_us = weekly_at_us;
    presentation.utc_day = utc_day;
    presentation.title_font = &title_font;
    presentation.body_font = &body_font;

    const char *headline = nullptr;
    uint16_t headline_color = kWhite;
    switch (page) {
    case Page::QuotaWindows: headline = "Codex limits"; break;
    case Page::Today: headline = saved_account ? "Saved day" : "Today"; headline_color = kCyan; break;
    case Page::LastSevenDays: headline = saved_account ? "Saved 7 days" : "Last 7 days"; break;
    case Page::Credits: headline = "Credits"; headline_color = kCyan; break;
    case Page::Account: headline = "Codex account"; headline_color = kWhite; break;
    case Page::RemainingCredits: headline = "Remaining credits"; break;
    case Page::RemainingCreditsPercentage: headline = "Remaining credits percentage"; break;
    }
    esp_err_t error = add_caption(presentation, title_font, headline, kHeadline, headline_color);
    if (error != ESP_OK) { return result("page headline", error); }
    switch (page) {
    case Page::QuotaWindows:
        error = prepare_quota(presentation, account, weekly, clock);
        break;
    case Page::Today: error = prepare_today(presentation, account); break;
    case Page::LastSevenDays: error = prepare_history(presentation, account); break;
    case Page::Credits:
        error = prepare_credits(presentation, account, clock, voucher_reading.origin == CounterReading::Origin::History ?
            history.account.reset_vouchers : live_account.reset_vouchers);
        break;
    case Page::Account: error = prepare_account(presentation, account); break;
    case Page::RemainingCredits:
    case Page::RemainingCreditsPercentage: error = prepare_credit_counter(presentation, account); break;
    }
    if (error == ESP_OK && (dated_page || page == Page::RemainingCredits || page == Page::RemainingCreditsPercentage))
        error = add_reading_age(presentation, account_reading, page == Page::LastSevenDays ? 382 : dated_page ? 350 : 327);
    if (error != ESP_OK) { return result("prepare page", error); }
    ++presentation.revision;
    presentation.valid = true;
    return attach_content(presentation, content);
}

// observation: Canonical chat/turn-coherent measurements and explicit compaction state.
// title_font: Immutable native headline and numeric glyphs.
// body_font: Immutable native detail glyphs.
// presentation: Persistent display-owned storage, updated after the prior frame retires.
// content: Receives the central account-style context page without navigation controls.
// Exception: Preserves original projection, clock and native preparation failures.
esp_err_t prepare_context_dashboard(const LUNASHELL::CodexTechnicalObservation &observation,
    const CODY2D::MonoFont &title_font, const CODY2D::MonoFont &body_font,
    AccountDashboardPresentation &presentation, SceneContent &content)
{
    const int64_t now_us = esp_timer_get_time();
    PanelInputs inputs{};
    auto error = project_companion_panel_inputs(observation.link, observation.technical,
        now_us, observation.firmware_version, inputs);
    if (error != ESP_OK) { return result("context projection", error); }
    return prepare_projected_context(observation, inputs, now_us, title_font, body_font, presentation, content);
}

// observation: Aged link and technical snapshots from the same device owner.
// inputs: Already correlated fields and their individual validity states.
// now_us: Monotonic clock for the chat title and its genuine observation age.
// title_font: Native headline and numeric glyphs.
// body_font: Native detail glyphs.
// presentation: Display-owned prepared account panel until the frame retires.
// content: Receives the draw callback for the current Context page.
// Exception: Returns the original title, geometry or text preparation error.
esp_err_t prepare_projected_context(const LUNASHELL::CodexTechnicalObservation &observation,
    const PanelInputs &inputs, int64_t now_us, const CODY2D::MonoFont &title_font,
    const CODY2D::MonoFont &body_font, AccountDashboardPresentation &presentation, SceneContent &content)
{
    esp_err_t error = ESP_OK;
    SourceState capacity_state = metric_state(inputs.capacity);
    if ((capacity_state == SourceState::Current || capacity_state == SourceState::Stale) && inputs.capacity.value == 0) {
        capacity_state = SourceState::Invalid;
    }
    const SourceState used_state = metric_state(inputs.used);
    SourceState remaining_state = SourceState::Unavailable;
    uint64_t remaining = 0;
    if (capacity_state == SourceState::Invalid || used_state == SourceState::Invalid) {
        remaining_state = SourceState::Invalid;
    } else if (capacity_state == SourceState::Stale || used_state == SourceState::Stale) {
        remaining_state = SourceState::Stale;
    }
    // A measured pair keeps its original age. A new owner, compaction or
    // invalid projection cannot reuse the previous chart's numeric fields.
    const bool last_measured = inputs.context_coherent && capacity_state == SourceState::Stale && used_state == SourceState::Stale &&
        inputs.used.value <= inputs.capacity.value && !inputs.counters_pending;
    const bool current_pair = inputs.context_coherent && !inputs.counters_pending &&
        capacity_state == SourceState::Current && used_state == SourceState::Current;
    if (current_pair) {
        remaining_state = inputs.used.value > inputs.capacity.value ? SourceState::OverLimit : SourceState::Current;
    }
    if (remaining_state == SourceState::Unavailable) {
        if (inputs.activity == PanelValueState::Invalid || inputs.link == PanelValueState::Invalid) {
            remaining_state = SourceState::Invalid;
        } else if (!inputs.connected && inputs.activity != PanelValueState::Current) {
            remaining_state = SourceState::Disconnected;
        } else if (inputs.activity == PanelValueState::Stale) {
            remaining_state = SourceState::Stale;
        } else if (inputs.activity == PanelValueState::Current && inputs.chat_id[0] != '\0') {
            remaining_state = SourceState::Pending;
        }
    }
    const bool show_window = remaining_state == SourceState::Current || last_measured;
    if (show_window) { remaining = inputs.capacity.value - inputs.used.value; }
    const bool show_capacity = capacity_state == SourceState::Current || last_measured;
    const uint64_t capacity = show_capacity ? inputs.capacity.value : 0;
    const bool chat_total_valid = !show_window && !show_capacity && used_state != SourceState::Current &&
        inputs.cumulative.state == PanelValueState::Current && !inputs.counters_pending;
    const uint64_t chat_total = chat_total_valid ? inputs.cumulative.value : 0;
    const char *compaction = compaction_text(observation, inputs);
    const auto &activity = observation.link.activity;
    const char *title = inputs.activity == PanelValueState::Current ? codex_chat_title_caption(activity, now_us) : "Chat unavailable";
    bool title_changed = false;
    error = prepare_chat_caption(presentation.chat_title, title, inputs.chat_id, body_font, kContextTitleBounds,
        kCyan, now_us, !presentation.valid || !presentation.context_page, title_changed);
    if (error != ESP_OK) return result("context title", error);
    if (!title_changed && presentation.valid && presentation.context_page && presentation.account_state == remaining_state &&
        presentation.weekly_state == capacity_state && presentation.context_remaining == remaining &&
        presentation.context_capacity == capacity && presentation.compaction_label == compaction &&
        presentation.context_chat_total_valid == chat_total_valid && presentation.context_chat_total == chat_total &&
        presentation.title_font == &title_font && presentation.body_font == &body_font) {
        return attach_content(presentation, content);
    }
    if (presentation.revision == std::numeric_limits<uint32_t>::max()) {
        return result("context revision", ESP_ERR_INVALID_STATE);
    }
    presentation.valid = false;
    presentation.context_page = true;
    presentation.caption_count = 0;
    presentation.bar_count = 0;
    presentation.account_status_dot = {};
    presentation.voucher_bounds = {};
    presentation.plan_icon = CODY2D::ActionIcon::None;
    presentation.plan_mask_valid = false;
    presentation.title_font = &title_font;
    presentation.body_font = &body_font;
    presentation.account_state = remaining_state;
    presentation.weekly_state = capacity_state;
    presentation.context_remaining = remaining;
    presentation.context_capacity = capacity;
    presentation.context_chat_total_valid = chat_total_valid;
    presentation.context_chat_total = chat_total;
    presentation.compaction_label = compaction;

    char count[32]{};
    if (show_window) { format_grouped_count(remaining, count); }
    error = add_caption(presentation, title_font, "Context", kHeadline, kCyan);
    if (error == ESP_OK) { error = add_rule(presentation, 125); }
    if (show_window) {
        if (error == ESP_OK) error = add_system_detail(presentation,
            last_measured ? "Tokens left at last update" : "Tokens left", 177, last_measured ? kGold : kWhite);
        if (error == ESP_OK) error = add_hero(presentation, count, {73, 204, 320, 64}, 2, last_measured ? kMuted : kCyan);
        constexpr uint16_t track_width = 280;
        const auto fill_width = scale_context_count(remaining, capacity, track_width);
        const auto percent = scale_context_count(remaining, capacity, 100);
        const uint16_t fill = last_measured ? kMuted : percent <= 15 ? Theme::status_error : percent <= 35 ? kGold : kCyan;
        if (error == ESP_OK) error = add_bar(presentation, {93, 279, track_width, 8}, kDarkTrack, kDarkTrack);
        if (error == ESP_OK && fill_width != 0) error = add_bar(presentation, {93, 279, fill_width, 8}, fill, fill);

        // Prefer the exact capacity. Very large counts share the same short units as the other dashboards.
        char window[32]{}, percentage[8]{}, summary[32]{};
        format_grouped_count(capacity, window);
        if (remaining != 0 && percent == 0) std::strcpy(percentage, "<1%");
        else std::snprintf(percentage, sizeof(percentage), "%u%%", static_cast<unsigned>(percent));
        if (std::strlen(window) > 18) format_count(capacity, window);
        std::snprintf(summary, sizeof(summary), "%.4s left of %.18s", percentage, window);
        if (error == ESP_OK) error = add_system_detail(presentation, summary, 300, last_measured ? kMuted : kWhite);
    } else {
        // Missing metrics do not create empty counters. Compaction below has
        // its own hook provenance and remains visible when independently known.
        const char *message = remaining_state == SourceState::Stale ? "Context data is stale" :
            remaining_state == SourceState::Invalid ? "Invalid context data" :
            remaining_state == SourceState::Disconnected ? "Codex disconnected" :
            remaining_state == SourceState::Pending ? "Waiting for token count" :
            remaining_state == SourceState::OverLimit ? "Context over limit" : "Context data unavailable";
        const uint16_t top = capacity_state == SourceState::Current || compaction != nullptr ? 178 : 207;
        if (error == ESP_OK) { error = add_detail(presentation, message, top, kWhite); }
    }
    if (error == ESP_OK && show_capacity && !show_window) {
        error = add_context_count(presentation, "Capacity", capacity, 246);
    }
    if (error == ESP_OK && chat_total_valid) {
        error = add_context_count(presentation, "Chat total", chat_total, 257);
    }
    if (error == ESP_OK && compaction != nullptr) {
        const uint16_t top = show_window ? 342 : show_capacity || chat_total_valid ? 303 : 259;
        error = add_rule(presentation, top);
        if (error == ESP_OK) {
            error = add_system_detail(presentation, compaction, static_cast<uint16_t>(top + 5U),
                inputs.compaction == LUNASHELL::CodexCompactionState::Active ? kGold : kCyan);
        }
    }
    if (error != ESP_OK) { return result("prepare context", error); }
    ++presentation.revision;
    presentation.valid = true;
    return attach_content(presentation, content);
}

} // namespace CODY
