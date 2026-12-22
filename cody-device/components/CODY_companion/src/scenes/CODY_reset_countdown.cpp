#include "sdkconfig.h"
#include "CODY_reset_countdown.hpp"
#include "CODY_perimeter_rings.hpp"
#include "CODY_metric_readout.hpp"
#include "CODY_flip_face.hpp"
#include "CODY_title_style.hpp"
#include "CODY_theme_generated.hpp"
#include "CODY_ui_components.hpp"
#include "CODY_typography.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

#include "esp_log.h"

namespace CODY {
namespace {
constexpr char kTag[] = "CODY_reset_countdown";
constexpr uint16_t kMinYear = 2020;
constexpr uint16_t kMaxYear = 2099;
constexpr uint64_t kDaySeconds = 86400;
constexpr uint64_t kMaxSeconds = (kMaxYear - kMinYear + 1U) * 366U * kDaySeconds;
constexpr uint16_t kWhite = UI::Palette::text;
constexpr uint16_t kMuted = UI::Palette::muted;
#if !CONFIG_LUNA_SHELL_CODY_STANDALONE
constexpr uint16_t kAccent = UI::Palette::cyan;
#endif
constexpr uint16_t kError = Theme::dashboard_attention;
constexpr uint16_t kTileTop = Theme::firmware_reset_countdown_tiletop;
constexpr uint16_t kTileBottom = Theme::firmware_reset_countdown_tilebottom;
constexpr CODY2D::Rect kMain{73, 73, 320, 320};
constexpr CODY2D::Rect kClockIcon{204, 181, 58, 58};
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
constexpr CODY2D::Rect kQuotaCaption{73, 90, 320, 20};
constexpr CODY2D::Rect kDurationCaption{73, 172, 320, 20};
constexpr uint16_t kFaceTop = 200;
constexpr uint16_t kFaceHeight = 48;
constexpr uint16_t kUnitTop = 254;
constexpr uint16_t kQuotaTop = 119;
constexpr uint16_t kQuotaHeight = 44;
constexpr uint16_t kQuotaWidth = kQuotaHeight;
constexpr uint16_t kQuotaGap = 4;
constexpr UI::CellStrip kQuotaCells{kQuotaWidth, kQuotaHeight, kQuotaGap};
static_assert(kQuotaCells.extent(6) <= kMain.width);
constexpr CODY2D::Rect kResetDateFace{73, 290, 320, 32};
constexpr CODY2D::Rect kResetTimeFace{143, 335, 180, 32};
#else
constexpr uint16_t kFaceTop = 172;
constexpr uint16_t kFaceHeight = 74;
constexpr uint16_t kUnitTop = 252;
#endif
constexpr uint16_t kFaceWidth = 74;
constexpr const char *kUnits[]{"Days", "Hrs", "Min", "Sec"};
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
constexpr const char *kMonths[]{"January", "February", "March", "April", "May", "June",
    "July", "August", "September", "October", "November", "December"};
#else
constexpr const char *kMonths[]{"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
#endif
// operation: Exact failed preparation or draw operation.
// error: Original error, preserved for the display owner.
esp_err_t countdown_result(const char *operation, esp_err_t error)
{
    if (error != ESP_OK) { ESP_LOGE(kTag, "%s failed (%s)", operation, esp_err_to_name(error)); }
    return error;
}

// year: Gregorian calendar year.
// month: Valid one-based Gregorian calendar month.
uint8_t days_in_month(uint16_t year, uint8_t month)
{
    constexpr uint8_t days[]{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = year % 4U == 0 && (year % 100U != 0 || year % 400U == 0);
    return static_cast<uint8_t>(days[month - 1U] + (month == 2 && leap));
}

// rect: Authored half-open logical content rectangle.
DamageRect damage_rect(CODY2D::Rect rect)
{
    return {rect.x, rect.y, static_cast<uint16_t>(rect.x + rect.width),
        static_cast<uint16_t>(rect.y + rect.height)};
}

// caption: Fixed persistent storage for copied text and native layout.
// font: Immutable prepared glyph asset.
// text: Complete bounded printable ASCII caption.
// bounds: Admitted logical rectangle used for both centering and measuring.
// color: Semantic native RGB565 foreground.
// Exception: Returns original glyph error or rejects unsupported text size.
esp_err_t prepare_caption(ResetCountdownPresentation::Caption &caption,
    const CODY2D::MonoFont &font, const char *text, CODY2D::Rect bounds, uint16_t color)
{
    const size_t length = std::strlen(text);
    if (length == 0 || length >= sizeof(caption.text) || font.height > bounds.height) {
        return ESP_ERR_INVALID_SIZE;
    }
    uint32_t width = 0;
    esp_err_t error = CODY2D::measure_text_width(font, {text, static_cast<uint16_t>(length)}, width);
    if (error != ESP_OK) { return error; }
    if (width > bounds.width) { return ESP_ERR_INVALID_SIZE; }
    std::memcpy(caption.text, text, length + 1U);
    return CODY2D::prepare_text_line(font, {caption.text, static_cast<uint16_t>(length)},
        {static_cast<int16_t>(bounds.x + (bounds.width - width) / 2U),
         static_cast<int16_t>(bounds.y + (bounds.height - font.height) / 2U)}, color, caption.line);
}

// presentation: Serialized caption owner whose buffers outlive this frame.
// font: Immutable text asset.
// text: Complete bounded printable ASCII caption.
// bounds: Centering rectangle for this text only.
// color: Authored RGB565 foreground.
// Exception: Returns original text preparation or bounded-capacity error.
esp_err_t add_caption(ResetCountdownPresentation &presentation, const CODY2D::MonoFont &font,
    const char *text, CODY2D::Rect bounds, uint16_t color)
{
    if (presentation.caption_count >= presentation.captions.size()) { return ESP_ERR_INVALID_SIZE; }
    auto &caption = presentation.captions[presentation.caption_count];
#if !CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (presentation.caption_count == 0) {
        const size_t length = std::strlen(text);
        if (length == 0 || length >= sizeof(caption.text)) return ESP_ERR_INVALID_SIZE;
        std::memcpy(caption.text, text, length + 1U);
        caption.line.text = {caption.text, static_cast<uint16_t>(length)};
        ++presentation.caption_count;
        return ESP_OK;
    }
#endif
    const esp_err_t error = prepare_caption(caption, font, text, bounds, color);
    if (error == ESP_OK) { ++presentation.caption_count; }
    return error;
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// count: Number of populated digit slots.
// index: One admitted digit, separator or percent-sign slot.
// Exception: None. Six slots fit inside the safe square.
CODY2D::Rect quota_slot(uint8_t count, uint8_t index)
{
    return kQuotaCells.centered_slot({kMain.x, kQuotaTop, kMain.width, kQuotaHeight}, count, index);
}

#endif

// state: Immutable presentation retained through all native content callbacks.
// strip: Borrowed RGB565 tile with its original stride and byte order.
// first_row: Logical y coordinate shared with hit testing and display rotation.
// first_column: Logical x coordinate shared with hit testing and display rotation.
// Exception: Preserves the original native tile, face or glyph error.
esp_err_t draw_rows(const void *state, CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    if (state == nullptr) { return countdown_result("draw state", ESP_ERR_INVALID_ARG); }
    const auto &presentation = *static_cast<const ResetCountdownPresentation *>(state);
    if (!presentation.valid) { return countdown_result("draw state", ESP_ERR_INVALID_STATE); }
    esp_err_t error = CODY2D::validate_surface(strip);
    if (error != ESP_OK) { return countdown_result("draw tile", error); }
    if (presentation.tile_count == 0) {
        error = CODY2D::draw_action_icon_rows(CODY2D::ActionIcon::Clock, kClockIcon, kError,
            strip, first_row, first_column);
    }
    for (uint8_t index = 0; error == ESP_OK && index < presentation.tile_count; ++index) {
        const auto &tile = presentation.tiles[index];
        error = FlipFace::draw_flap(tile.face, tile.value.line, tile.previous.line,
            presentation.view.flip_progress, strip, first_row, first_column);
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    for (uint8_t index = 0; !presentation.view.quota_hidden && error == ESP_OK &&
            index < presentation.quota_digit_count; ++index) {
        error = FlipFace::draw_settled(presentation.quota_digits[index], quota_slot(presentation.quota_digit_count, index),
            strip, first_row, first_column);
    }
    if (error == ESP_OK) error = FlipFace::draw_settled(presentation.reset_date.line, kResetDateFace,
        strip, first_row, first_column);
    if (error == ESP_OK) error = FlipFace::draw_settled(presentation.reset_time.line, kResetTimeFace,
        strip, first_row, first_column);
#endif
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    constexpr uint8_t first_caption = 0;
#else
    constexpr uint8_t first_caption = 1;
#endif
    for (uint8_t index = first_caption; error == ESP_OK && index < presentation.caption_count; ++index) {
        const auto &line = presentation.captions[index].line;
        error = CODY2D::draw_text_rows(line, line.text.length, strip, first_row, first_column);
    }
    return countdown_result("draw rows", error);
}

// presentation: Prepared owner of the central read-only countdown.
// content: Receives an immutable borrowed native callback and bounded damage.
esp_err_t attach_content(const ResetCountdownPresentation &presentation, SceneContent &content)
{
    content = {};
    content.bounds = damage_rect(kMain);
    content.state = &presentation;
    content.revision = presentation.revision;
    content.draw_rows = draw_rows;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    return ESP_OK;
#else
    return prepare_styled_title(presentation.captions[0].line.text, CODY2D::Rect{73, 83, 320, 48}, content.heading, 3, true);
#endif
}

// presentation: Fixed display buffers between frames.
// title_font: Immutable native title asset.
// body_font: Immutable native monospace body asset.
// Exception: Fails if the content revision would cease to be unique.
esp_err_t begin_preparation(ResetCountdownPresentation &presentation,
    const CODY2D::MonoFont &title_font, const CODY2D::MonoFont &body_font)
{
    if (presentation.revision == std::numeric_limits<uint32_t>::max()) { return ESP_ERR_INVALID_STATE; }
    presentation.valid = false;
    presentation.tile_count = 0;
    presentation.caption_count = 0;
    presentation.quota_digit_count = 0;
    presentation.reset_date.line = {};
    presentation.reset_time.line = {};
    presentation.title_font = &title_font;
    presentation.body_font = &body_font;
    return ESP_OK;
}

// seconds: Exact nonnegative countdown duration bounded by the supported calendar range.
// values: Receives display-order days, hours, minutes, and seconds.
void split_duration(uint64_t seconds, std::array<unsigned, 4> &values)
{
    values = {static_cast<unsigned>(seconds / kDaySeconds), static_cast<unsigned>(seconds / 3600U % 24U),
        static_cast<unsigned>(seconds / 60U % 60U), static_cast<unsigned>(seconds % 60U)};
}

// presentation: Fixed owner of face and glyph storage.
// view: Active timer or elapsed timer with an admitted duration.
// title_font: Native large digit font for up to three digits.
// body_font: Native compact fallback for longer day values and unit labels.
// Exception: Returns original digit or unit-caption preparation error.
esp_err_t prepare_tiles(ResetCountdownPresentation &presentation, const ResetCountdownView &view,
    const CODY2D::MonoFont &title_font, const CODY2D::MonoFont &body_font)
{
    const bool animate = view.flip_progress < kResetCountdownFlipComplete;
    std::array<unsigned, 4> current{};
    std::array<unsigned, 4> previous{};
    split_duration(view.remaining_seconds, current);
    if (animate) { split_duration(view.previous_seconds, previous); }
    for (size_t index = 0; index < presentation.tiles.size(); ++index) {
        auto &tile = presentation.tiles[index];
        const uint16_t left = static_cast<uint16_t>(73U + index * 82U);
        const CODY2D::Rect bounds{left, kFaceTop, kFaceWidth, kFaceHeight};
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        tile.face = FlipFace::plate(bounds);
        constexpr auto digit_ink = FlipFace::kInk;
#else
        tile.face = {};
        tile.face.bounds = bounds;
        tile.face.top_color = kTileTop;
        tile.face.bottom_color = kTileBottom;
        tile.face.corner_radius = 9;
        constexpr auto digit_ink = kWhite;
#endif
        tile.previous.line = {};
        char digits[11]{};
        std::snprintf(digits, sizeof(digits), "%02u", current[index]);
        const auto &font = current[index] > 999 ? body_font : title_font;
        esp_err_t error = prepare_caption(tile.value, font, digits, bounds, digit_ink);
        if (error != ESP_OK) { return error; }
        if (animate && current[index] != previous[index]) {
            std::snprintf(digits, sizeof(digits), "%02u", previous[index]);
            const auto &old_font = previous[index] > 999 ? body_font : title_font;
            error = prepare_caption(tile.previous, old_font, digits, bounds, digit_ink);
            if (error != ESP_OK) { return error; }
        }
        error = add_caption(presentation, body_font, kUnits[index],
            {left, kUnitTop, kFaceWidth, 28}, kMuted);
        if (error != ESP_OK) { return error; }
        ++presentation.tile_count;
    }
    return ESP_OK;
}

// status: Whether the account fields are available for this view.
bool has_account_data(ResetCountdownStatus status)
{
    return status == ResetCountdownStatus::Active || status == ResetCountdownStatus::Elapsed ||
        status == ResetCountdownStatus::TimeUnavailable;
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// view: Prepared account observation and reset status.
// Exception: None. Elapsed and saved windows cannot supply live quota.
bool has_live_quota(const ResetCountdownView &view)
{
    return !view.saved && (view.status == ResetCountdownStatus::Active ||
        view.status == ResetCountdownStatus::TimeUnavailable);
}

// fields: Validated Gregorian date displayed in the selected time zone.
// Exception: None.
const char *reset_weekday(const ResetCountdownFields &fields)
{
    constexpr const char *days[]{"Sunday", "Monday", "Tuesday", "Wednesday",
        "Thursday", "Friday", "Saturday"};
    constexpr unsigned month_offsets[]{0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    const unsigned year = fields.year - (fields.month < 3U);
    const unsigned day = year + year / 4U - year / 100U + year / 400U +
        month_offsets[fields.month - 1U] + fields.day;
    return days[day % 7U];
}

// presentation: Owns the exact quota string and its persistent digit glyphs.
// basis_points: Verified quota from 0 to 10000, including measured zero.
// font: Native reel digit face.
// Exception: Returns the original formatting, glyph or layout error.
esp_err_t prepare_quota_digits(ResetCountdownPresentation &presentation, unsigned basis_points,
    const CODY2D::MonoFont &font)
{
    auto &text = presentation.quota_text;
    const int count = MetricReadout::format_percent(basis_points, text);
    if (count <= 0 || static_cast<size_t>(count) > presentation.quota_digits.size()) return ESP_ERR_INVALID_SIZE;
    const auto slots = static_cast<uint8_t>(count);
    for (uint8_t index = 0; index < slots; ++index) {
        const auto bounds = quota_slot(slots, index);
        uint32_t width = 0;
        const CODY2D::TextSpan digit{text + index, 1};
        auto error = CODY2D::measure_text_width(font, digit, width);
        if (error != ESP_OK) return error;
        if (width > bounds.width || font.height > bounds.height) return ESP_ERR_INVALID_SIZE;
        error = CODY2D::prepare_text_line(font, digit,
            {static_cast<int16_t>(bounds.x + (bounds.width - width) / 2U),
             static_cast<int16_t>(bounds.y + (bounds.height - font.height) / 2U)},
            FlipFace::kInk, presentation.quota_digits[index]);
        if (error != ESP_OK) return error;
    }
    presentation.quota_digit_count = slots;
    return ESP_OK;
}
#endif

// presentation: Fixed owner of the reset metadata.
// view: Admitted account fields and independently valid countdown status.
// font: Native monospace font for status and allowance values.
// Exception: Returns original caption or formatting error.
esp_err_t prepare_metadata(ResetCountdownPresentation &presentation, const ResetCountdownView &view,
    const CODY2D::MonoFont &font)
{
    const char *status = nullptr;
    switch (view.status) {
    case ResetCountdownStatus::Unavailable: status = "Weekly limit unavailable"; break;
    case ResetCountdownStatus::TimeUnavailable: status = "Device time unavailable"; break;
    case ResetCountdownStatus::Stale: status = "Weekly limit out of date"; break;
    case ResetCountdownStatus::Elapsed:
        status = view.saved ? "Reset passed. Reconnect" : "Waiting for renewed limit";
        break;
    case ResetCountdownStatus::Active: break;
    }
    if (status != nullptr) {
        const uint16_t color = has_account_data(view.status) ? kMuted : kError;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        constexpr uint16_t top = kUnitTop;
#else
        const uint16_t top = view.status == ResetCountdownStatus::Elapsed ? 285 : 263;
#endif
        const esp_err_t error = add_caption(presentation, font, status, {73, top, 320, 25}, color);
        if (error != ESP_OK) { return error; }
    }
    if (!has_account_data(view.status)) { return ESP_OK; }

    const auto &fields = view.fields;
    char line[32]{};
    char timezone[10] = "UTC";
    if (view.local_time) {
        const int offset = view.utc_offset_minutes;
        const unsigned minutes = static_cast<unsigned>(offset < 0 ? -offset : offset);
        const int count = std::snprintf(timezone, sizeof(timezone), "UTC%c%02u:%02u",
            offset < 0 ? '-' : '+', minutes / 60U, minutes % 60U);
        if (count < 0 || static_cast<size_t>(count) >= sizeof(timezone)) { return ESP_ERR_INVALID_SIZE; }
    }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    const int date = std::snprintf(line, sizeof(line), "%s %u %s %u", reset_weekday(fields),
        static_cast<unsigned>(fields.day), kMonths[fields.month - 1U], static_cast<unsigned>(fields.year));
    if (date < 0 || static_cast<size_t>(date) >= sizeof(line)) return ESP_ERR_INVALID_SIZE;
    const auto &date_font = Typography::small_roller();
    auto error = prepare_caption(presentation.reset_date, date_font, line, kResetDateFace, FlipFace::kInk);
    if (error != ESP_OK) return error;
    const int time = std::snprintf(line, sizeof(line), "%02u:%02u  %s",
        static_cast<unsigned>(fields.hour), static_cast<unsigned>(fields.minute), timezone);
    if (time < 0 || static_cast<size_t>(time) >= sizeof(line)) return ESP_ERR_INVALID_SIZE;
    return prepare_caption(presentation.reset_time, date_font, line, kResetTimeFace, Theme::accent_warm);
#else
    const int date = std::snprintf(line, sizeof(line), "%u %s  %02u:%02u  %s",
        static_cast<unsigned>(fields.day), kMonths[fields.month - 1U],
        static_cast<unsigned>(fields.hour), static_cast<unsigned>(fields.minute), timezone);
    if (date < 0 || static_cast<size_t>(date) >= sizeof(line)) { return ESP_ERR_INVALID_SIZE; }
    esp_err_t error = add_caption(presentation, Typography::secondary(), line, {73, 314, 320, 26}, kMuted);
    if (error != ESP_OK) { return error; }
    if (view.status == ResetCountdownStatus::Elapsed) { return ESP_OK; }

    const unsigned basis_points = fields.remaining_basis_points;
    if (!view.saved && basis_points == 0) {
        return add_caption(presentation, font, "0% left - limit reached", {73, 346, 320, 26}, kError);
    }
    const int percent = MetricReadout::format_percent(basis_points, line, view.saved ? " left at last update" : " left");
    if (percent < 0 || static_cast<size_t>(percent) >= sizeof(line)) { return ESP_ERR_INVALID_SIZE; }
    return add_caption(presentation, font, line, {73, 346, 320, 26}, view.saved ? kMuted : kAccent);
#endif
}

// left: Current prepared screen source and projection.
// right: Next canonical source and projected flip phase.
bool same_view(const ResetCountdownView &left, const ResetCountdownView &right)
{
    const auto &a = left.fields;
    const auto &b = right.fields;
    return left.status == right.status && left.remaining_seconds == right.remaining_seconds &&
        left.previous_seconds == right.previous_seconds && left.flip_progress == right.flip_progress &&
        left.local_time == right.local_time && left.utc_offset_minutes == right.utc_offset_minutes &&
        left.saved == right.saved && left.quota_hidden == right.quota_hidden &&
        a.year == b.year && a.month == b.month && a.day == b.day && a.hour == b.hour &&
        a.minute == b.minute && a.remaining_basis_points == b.remaining_basis_points;
}

} // namespace

// fields: Reset calendar fields and reported remaining allowance in basis points.
bool valid_reset_countdown_fields(const ResetCountdownFields &fields)
{
    return fields.year >= kMinYear && fields.year <= kMaxYear && fields.month >= 1 && fields.month <= 12 &&
        fields.day >= 1 && fields.day <= days_in_month(fields.year, fields.month) && fields.hour <= 23 &&
        fields.minute <= 59 && fields.remaining_basis_points <= 10000;
}

// view: Current account observation and owner-projected flip phase.
// title_font: Immutable native headline and large-digit glyphs.
// body_font: Immutable native monospace detail glyphs.
// presentation: Fixed display-owned state between retired frames.
// content: Receives the prepared central content, excluding the independent perimeter.
// Exception: Returns original glyph/geometry errors or rejects unsupported data and phase.
esp_err_t prepare_reset_countdown(const ResetCountdownView &view,
    const CODY2D::MonoFont &title_font, const CODY2D::MonoFont &body_font,
    ResetCountdownPresentation &presentation, SceneContent &content)
{
    if (view.status > ResetCountdownStatus::Elapsed || view.flip_progress > kResetCountdownFlipComplete ||
        view.remaining_seconds > kMaxSeconds || view.previous_seconds > kMaxSeconds ||
        (view.status == ResetCountdownStatus::Active && view.remaining_seconds == 0) ||
        (view.status != ResetCountdownStatus::Active && view.remaining_seconds != 0) ||
        (view.local_time && (view.utc_offset_minutes <= -1440 || view.utc_offset_minutes >= 1440)) ||
        (has_account_data(view.status) && !valid_reset_countdown_fields(view.fields))) {
        return countdown_result("prepare countdown", ESP_ERR_INVALID_ARG);
    }
    if (presentation.valid && same_view(presentation.view, view) &&
        presentation.title_font == &title_font && presentation.body_font == &body_font) {
        return attach_content(presentation, content);
    }
    esp_err_t error = begin_preparation(presentation, title_font, body_font);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    const bool has_quota = has_live_quota(view);
    const bool has_duration = view.status == ResetCountdownStatus::Active;
    if (error == ESP_OK && has_quota)
        error = add_caption(presentation, Typography::secondary(), "Quota left", kQuotaCaption, kMuted);
    if (error == ESP_OK && has_quota)
        error = prepare_quota_digits(presentation, view.fields.remaining_basis_points, title_font);
    if (error == ESP_OK && has_duration)
        error = add_caption(presentation, Typography::secondary(), "Weekly reset in", kDurationCaption, kMuted);
#else
    const bool has_duration = view.status == ResetCountdownStatus::Active || view.status == ResetCountdownStatus::Elapsed;
    if (error == ESP_OK) error = add_caption(presentation, title_font, "Weekly limit reset", {73, 83, 320, 48}, kWhite);
#endif
    if (error == ESP_OK && has_duration) { error = prepare_tiles(presentation, view, title_font, body_font); }
    if (error == ESP_OK) { error = prepare_metadata(presentation, view, body_font); }
    if (error != ESP_OK) { return countdown_result("prepare countdown", error); }
    presentation.view = view;
    ++presentation.revision;
    presentation.valid = true;
    return attach_content(presentation, content);
}

// presentation: Prepared screen, retained until the central and perimeter draws retire.
bool reset_countdown_ring_visible(const ResetCountdownPresentation &presentation)
{
    return presentation.valid && !presentation.view.saved && presentation.view.fields.remaining_basis_points != 0 &&
        (presentation.view.status == ResetCountdownStatus::Active ||
         presentation.view.status == ResetCountdownStatus::TimeUnavailable);
}

// remaining: Canonical remaining allowance in basis points.
// strip: Borrowed RGB565 tile carrying original stride and storage byte order.
// first_row: Logical y of the tile.
// first_column: Logical x of the tile.
// Exception: Returns the original perimeter drawing error.
esp_err_t draw_reset_countdown_ring_rows(uint16_t remaining,
    CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    return PerimeterRings::draw_rows({remaining}, strip, first_row, first_column);
}

// presentation: Immutable legacy screen and exact remaining basis points.
// strip: Borrowed RGB565 tile.
// first_row: Logical y of the tile.
// first_column: Logical x of the tile.
// Exception: Returns the original perimeter drawing error.
esp_err_t draw_reset_countdown_ring_rows(const ResetCountdownPresentation &presentation,
    CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    return reset_countdown_ring_visible(presentation) ?
        draw_reset_countdown_ring_rows(presentation.view.fields.remaining_basis_points, strip, first_row, first_column) :
        ESP_OK;
}

} // namespace CODY
