#pragma once

#include <algorithm>
#include <cstring>

#include "CODY2D_controls.hpp"
#include "CODY_theme_generated.hpp"

namespace CODY {

// Shared flat row layout and raster behavior. The caller owns text until retirement.
class FlatMenuRow {
public:
static constexpr uint16_t kIconSize = 30;
static constexpr uint16_t kTextInset = 48;
static constexpr uint16_t kTextEndInset = 10;
static constexpr uint16_t kDetailTop = 28;

// control: Row with its final logical bounds and interaction state.
// icon: Semantic icon chosen by the screen, including any selection marker.
// color: Native color for the enabled icon.
static void prepare_icon(CODY2D::CapsuleControl &control, CODY2D::ActionIcon icon, uint16_t color)
{
    const auto &bounds = control.bounds;
    control.icon = icon;
    control.icon_color = color;
    control.icon_center = {static_cast<int16_t>(bounds.x + 18U), static_cast<int16_t>(bounds.y + bounds.height / 2U)};
}

// bounds: Complete logical row rectangle.
// font: Glyph metrics for the primary caption.
// two_lines: Reserve the lower slot for a value or another row detail.
// Returns the same caption viewport for a regular label or a scrolling label.
static CODY2D::Rect title_slot(CODY2D::Rect bounds, const CODY2D::MonoFont &font, bool two_lines)
{
    if (bounds.width <= kTextInset + kTextEndInset ||
        (two_lines && (bounds.height < kDetailTop || font.height > kDetailTop - 2U))) return {};
    return {static_cast<uint16_t>(bounds.x + kTextInset), static_cast<uint16_t>(bounds.y + (two_lines ? 2U : 0U)),
        static_cast<uint16_t>(bounds.width - kTextInset - kTextEndInset),
        static_cast<uint16_t>(two_lines ? font.height : bounds.height)};
}

// font: Immutable glyph metrics for the row label.
// text: Complete printable caption.
// bounds: Single-line slot; touch geometry belongs to the control.
// color: Caption color from the shared palette.
// storage: Caller-owned bounded buffer retained through frame retirement.
// capacity: Storage size including the terminator.
// line: Receives the measured and, when necessary, ellipsized label.
// Exception: Preserves text measurement failures and rejects undersized storage or slots.
static esp_err_t prepare_label(const CODY2D::MonoFont &font, const char *text, CODY2D::Rect bounds,
    uint16_t color, char *storage, size_t capacity, CODY2D::TextLine &line)
{
    if (text == nullptr || storage == nullptr || capacity < 5U || bounds.height < font.height || text[0] == '\0')
        return ESP_ERR_INVALID_ARG;
    const size_t original = std::strlen(text);
    size_t length = std::min(original, capacity - 1U);
    std::memcpy(storage, text, length);
    storage[length] = '\0';
    bool truncated = length < original;
    for (;;) {
        if (truncated) {
            if (length < 3U) return ESP_ERR_INVALID_SIZE;
            std::memcpy(storage + length - 3U, "...", 3U);
        }
        uint32_t width = 0;
        const auto error = CODY2D::measure_text_width(font, {storage, static_cast<uint16_t>(length)}, width);
        if (error != ESP_OK) return error;
        if (width <= bounds.width) {
            return CODY2D::prepare_text_line(font, {storage, static_cast<uint16_t>(length)},
                {static_cast<int16_t>(bounds.x), static_cast<int16_t>(bounds.y + (bounds.height - font.height) / 2U)},
                color, line);
        }
        if (length <= 3U) return ESP_ERR_INVALID_SIZE;
        --length;
        // Restore the prefix from the original before replacing its last three characters.
        std::memcpy(storage, text, length);
        storage[length] = '\0';
        truncated = true;
    }
}

// control: Prepared row bounds and availability; receives its primary caption.
// font: Glyph metrics shared by the row title and any scrolling replacement.
// text: Complete printable primary caption.
// storage: Caller-owned caption storage retained through frame retirement.
// capacity: Size of the caption storage including its terminator.
// two_lines: Whether the lower space is reserved for a value, description or swatches.
// Exception: Returns the original caption preparation error.
static esp_err_t prepare_title(CODY2D::CapsuleControl &control, const CODY2D::MonoFont &font,
    const char *text, char *storage, size_t capacity, bool two_lines)
{
    const auto slot = title_slot(control.bounds, font, two_lines);
    if (slot.width == 0) return ESP_ERR_INVALID_SIZE;
    return prepare_label(font, text, slot, control.enabled ? Theme::text_primary : Theme::text_muted,
        storage, capacity, control.caption);
}

// control: Prepared row whose secondary text shares the title inset.
// font: Immutable glyph metrics for the secondary caption.
// text: Optional printable description owned by the caller until frame retirement.
// color: Native color identifying the secondary value or status.
// detail: Receives the measured line, or is cleared when the description is absent.
// Exception: Preserves measurement errors and rejects text that cannot fit.
static esp_err_t prepare_detail(const CODY2D::CapsuleControl &control, const CODY2D::MonoFont &font,
    const char *text, uint16_t color, CODY2D::TextLine &detail)
{
    detail = {};
    if (text == nullptr || text[0] == '\0') return ESP_OK;
    const auto &bounds = control.bounds;
    if (bounds.width <= kTextInset + kTextEndInset || bounds.height < kDetailTop + font.height + 2U)
        return ESP_ERR_INVALID_SIZE;
    const auto length = std::strlen(text);
    if (length > UINT16_MAX) return ESP_ERR_INVALID_SIZE;
    const CODY2D::TextSpan span{text, static_cast<uint16_t>(length)};
    uint32_t width = 0;
    const auto error = CODY2D::measure_text_width(font, span, width);
    if (error != ESP_OK) return error;
    if (width > static_cast<uint16_t>(bounds.width - kTextInset - kTextEndInset)) return ESP_ERR_INVALID_SIZE;
    return CODY2D::prepare_text_line(font, span,
        {static_cast<int16_t>(bounds.x + kTextInset), static_cast<int16_t>(bounds.y + kDetailTop)}, color, detail);
}

// control: Prepared row, including its visible caption, bounds and availability.
// point: Touch position in the same logical coordinates as the row.
static bool contains(const CODY2D::CapsuleControl &control, CODY2D::Point point)
{
    return control.caption.valid && CODY2D::capsule_contains(control, point);
}

// control: Prepared semantic icon, optional caption and unchanged touch bounds.
// icon_size: Width and height of the standalone icon in logical pixels.
// strip: Borrowed RGB565 tile.
// first_row: Logical y origin of the tile.
// first_column: Logical x origin of the tile.
// detail: Optional prepared value or secondary status.
// show_caption: False when the caller supplies the primary caption through its scrolling viewport.
// Exception: Returns the original icon, caption, detail or separator drawing error.
static esp_err_t draw(const CODY2D::CapsuleControl &control, uint16_t icon_size,
    CODY2D::Surface strip, uint16_t first_row, uint16_t first_column, const CODY2D::TextLine &detail = {},
    bool show_caption = true)
{
    if (control.bounds.width <= kTextInset || control.bounds.height < 2U || icon_size == 0 ||
        control.icon_center.x < static_cast<int>(icon_size / 2U) ||
        control.icon_center.y < static_cast<int>(icon_size / 2U)) return ESP_ERR_INVALID_ARG;
    const CODY2D::Rect icon_bounds{
        static_cast<uint16_t>(control.icon_center.x - icon_size / 2U),
        static_cast<uint16_t>(control.icon_center.y - icon_size / 2U), icon_size, icon_size};
    const auto color = control.enabled ? control.icon_color : Theme::text_muted;
    auto error = CODY2D::draw_action_icon_rows(control.icon, icon_bounds, color, strip, first_row, first_column);
    if (error == ESP_OK && show_caption && control.caption.valid) {
        error = CODY2D::draw_text_rows(control.caption, control.caption.text.length, strip, first_row, first_column);
    }
    if (error == ESP_OK && detail.valid) {
        error = CODY2D::draw_text_rows(detail, detail.text.length, strip, first_row, first_column);
    }
    if (error == ESP_OK) {
        const auto &bounds = control.bounds;
        const CODY2D::CapsuleControl divider{
            {static_cast<uint16_t>(bounds.x + kTextInset), static_cast<uint16_t>(bounds.y + bounds.height - 2U),
             static_cast<uint16_t>(bounds.width - kTextInset), 2}, {}, Theme::chrome_row_separator,
             Theme::chrome_row_separator, true};
        error = CODY2D::draw_capsule_rows(divider, strip, first_row, first_column);
    }
    return error;
}
};

} // namespace CODY
