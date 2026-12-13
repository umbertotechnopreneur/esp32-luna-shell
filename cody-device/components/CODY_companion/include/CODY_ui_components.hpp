#pragma once

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>

#include "CODY2D_controls.hpp"
#include "CODY_theme_generated.hpp"

namespace CODY::UI {

namespace ElectricBlue {
constexpr uint16_t rgb565(uint32_t rgb)
{
    return static_cast<uint16_t>(((rgb >> 8U) & 0xf800U) | ((rgb >> 5U) & 0x07e0U) | ((rgb >> 3U) & 0x001fU));
}

inline constexpr uint16_t canvas = 0x0863;
inline constexpr uint16_t surface = 0x10e6;
inline constexpr uint16_t selected = 0x112c;
inline constexpr uint16_t border = 0x4353;
inline constexpr uint16_t icon = rgb565(0x3b81ff);
inline constexpr uint16_t action = 0x1b1b;
inline constexpr uint16_t ink = 0xf7bf;
inline constexpr uint16_t muted = 0x8cb6;

// Shared stable IDs with the Themes settings page. The Classic UI uses cobalt.
inline uint16_t accent(uint8_t theme)
{
    constexpr uint16_t colors[] = {icon, rgb565(0xb088ff), rgb565(0x42d6ef), rgb565(0x53cb78),
        rgb565(0xff8a62), rgb565(0xf577b8), rgb565(0x83a8d2), rgb565(0xf4be53)};
    return theme < sizeof(colors) / sizeof(colors[0]) ? colors[theme] : icon;
}

inline uint16_t action_fill(uint16_t accent_color)
{
    return accent_color == icon ? action : CODY2D::blend_rgb565(accent_color, canvas, 138);
}

inline uint16_t tint(uint16_t accent_color, uint8_t opacity)
{
    return CODY2D::blend_rgb565(accent_color, canvas, opacity);
}

inline CODY2D::CapsuleControl menu_tile(CODY2D::Rect bounds, uint16_t color, bool selected)
{
    CODY2D::CapsuleControl face{bounds};
    face.top_color = face.bottom_color = tint(color, selected ? 59 : 32);
    face.border_color = selected ? color : tint(color, 165);
    face.border_bottom_color = tint(color, selected ? 180 : 110);
    face.corner_radius = 10;
    return face;
}
}

// RGB565 roles mirror the matching device entries in assets/cody/palette/theme.json.
namespace Palette {
inline constexpr uint16_t text = Theme::text_default;
inline constexpr uint16_t muted = Theme::text_muted;
inline constexpr uint16_t cyan = Theme::accent_cyan;
inline constexpr uint16_t positive = Theme::secondary_bright;
inline constexpr uint16_t warning = Theme::status_warning_content;
}

enum class TextAlignment : uint8_t { Center, Left, Right };

// font: Preferred immutable native glyphs retained by the display owner.
// text: Caption borrowed through frame retirement; null is always rejected.
// bounds: Admitted logical text slot.
// color: Native RGB565 foreground.
// line: Receives the prepared borrowed text line; admitted empty text leaves it unchanged.
// maximum: Maximum accepted caption length for the calling view.
// fallback: Optional face used only when the preferred face is too wide.
// alignment: Horizontal placement within the slot.
// allow_empty: Whether an absent optional caption is successful without preparing a line.
// Exception: Preserves glyph errors and rejects text that cannot fit.
inline esp_err_t prepare_text_with_fallback(const CODY2D::MonoFont &font, const char *text, CODY2D::Rect bounds,
    uint16_t color, CODY2D::TextLine &line, size_t maximum, const CODY2D::MonoFont *fallback,
    TextAlignment alignment = TextAlignment::Center, bool allow_empty = false)
{
    if (text == nullptr || (alignment != TextAlignment::Center && alignment != TextAlignment::Left &&
        alignment != TextAlignment::Right)) return ESP_ERR_INVALID_ARG;
    const auto length = std::strlen(text);
    if (length == 0) return allow_empty ? ESP_OK : ESP_ERR_INVALID_SIZE;
    if (length > maximum || length > std::numeric_limits<uint16_t>::max()) return ESP_ERR_INVALID_SIZE;
    const CODY2D::TextSpan span{text, static_cast<uint16_t>(length)};
    uint32_t width = 0;
    auto error = CODY2D::measure_text_width(font, span, width);
    if (error != ESP_OK) return error;
    const auto *selected = &font;
    if (width > bounds.width && fallback != nullptr && fallback != selected) {
        selected = fallback;
        error = CODY2D::measure_text_width(*selected, span, width);
        if (error != ESP_OK) return error;
    }
    if (width > bounds.width || selected->height > bounds.height) return ESP_ERR_INVALID_SIZE;
    uint32_t x = bounds.x;
    if (alignment == TextAlignment::Center) x += (bounds.width - width) / 2U;
    if (alignment == TextAlignment::Right) x += bounds.width - width;
    return CODY2D::prepare_text_line(*selected, span,
        {static_cast<int16_t>(x),
         static_cast<int16_t>(bounds.y + (bounds.height - selected->height) / 2U)}, color, line);
}

// font: Immutable native glyphs retained by the display owner.
// text: Nonempty caption borrowed through frame retirement.
// bounds: Admitted logical text slot.
// color: Native RGB565 foreground.
// line: Receives the prepared borrowed text line.
// maximum: Maximum accepted caption length for the calling view.
// alignment: Horizontal placement within the slot.
// Exception: Preserves glyph errors and rejects text that cannot fit without font substitution.
inline esp_err_t prepare_text(const CODY2D::MonoFont &font, const char *text, CODY2D::Rect bounds,
    uint16_t color, CODY2D::TextLine &line, size_t maximum, TextAlignment alignment = TextAlignment::Center)
{
    return prepare_text_with_fallback(font, text, bounds, color, line, maximum, nullptr, alignment);
}

// strip: Borrowed RGB565 tile in logical orientation.
// first_row: Tile's logical y origin.
// first_column: Tile's logical x origin.
// bounds: Complete logical rectangle, clipped only to the borrowed tile.
// color: Native RGB565 fill color.
// Exception: Returns the original surface failure.
inline esp_err_t fill_rows(CODY2D::Surface strip, uint16_t first_row, uint16_t first_column,
    CODY2D::Rect bounds, uint16_t color)
{
    const int left = std::max<int>(bounds.x, first_column);
    const int top = std::max<int>(bounds.y, first_row);
    const int right = std::min<int>(bounds.x + bounds.width, first_column + strip.width);
    const int bottom = std::min<int>(bounds.y + bounds.height, first_row + strip.height);
    if (left >= right || top >= bottom) return ESP_OK;
    return CODY2D::fill_rect(strip,
        {static_cast<uint16_t>(left - first_column), static_cast<uint16_t>(top - first_row),
         static_cast<uint16_t>(right - left), static_cast<uint16_t>(bottom - top)}, color);
}

// bounds: Square shared by the visible circle and capsule_contains.
// accent: Active interface theme.
// enabled: Whether the step is available.
// Exception: None. A zero corner radius selects the capsule's full half-height.
inline CODY2D::CapsuleControl adjustment_button(CODY2D::Rect bounds, uint16_t accent, bool enabled)
{
    auto button = ElectricBlue::menu_tile(bounds, accent, enabled);
    button.corner_radius = 0;
    button.enabled = enabled;
    return button;
}

// button: A square adjustment control.
// increase: Add the vertical stroke for plus.
// strip: Borrowed display tile.
// first_row: Tile origin along Y.
// first_column: Tile origin along X.
// Exception: Preserves surface and geometry errors. Strokes share the same optical center.
inline esp_err_t draw_adjustment_button(const CODY2D::CapsuleControl &button, bool increase,
    CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    const auto &b = button.bounds;
    if (b.width != b.height || b.width < 16) return ESP_ERR_INVALID_SIZE;
    if (first_row >= b.y + b.height || first_row + strip.height <= b.y ||
        first_column >= b.x + b.width || first_column + strip.width <= b.x) return ESP_OK;
    auto error = CODY2D::draw_capsule_rows(button, strip, first_row, first_column);
    const auto ink = button.enabled ? ElectricBlue::ink : ElectricBlue::muted;
    const auto length = static_cast<uint16_t>((b.width / 5U) * 2U);
    const auto inset = (b.width - length) / 2U;
    const auto center = (b.width - 4U) / 2U;
    if (error == ESP_OK) error = fill_rows(strip, first_row, first_column,
        {static_cast<uint16_t>(b.x + inset), static_cast<uint16_t>(b.y + center), length, 4}, ink);
    if (error == ESP_OK && increase) error = fill_rows(strip, first_row, first_column,
        {static_cast<uint16_t>(b.x + center), static_cast<uint16_t>(b.y + inset), 4, length}, ink);
    return error;
}

enum class ButtonTone : uint8_t { Primary, Secondary, Positive, Attention, Destructive };

struct ButtonMaterial {
    uint16_t top;
    uint16_t bottom;
    uint16_t lip;
    uint16_t border;
};

inline constexpr uint8_t kRaisedButtonLipHeight = 4;
inline constexpr uint16_t kRaisedButtonCornerRadius = 12;
inline constexpr uint16_t kKeyboardActionRadius = 20;

// tone: Semantic action role. The keyboard and other action views use the same faces.
constexpr ButtonMaterial raised_button_material(ButtonTone tone)
{
    switch (tone) {
    case ButtonTone::Secondary:
        return {Theme::keyboard_nav_top, Theme::keyboard_nav_bottom,
            Theme::keyboard_nav_lip, Theme::keyboard_nav_border};
    case ButtonTone::Positive:
        return {Theme::keyboard_connect_top, Theme::keyboard_connect_bottom,
            Theme::keyboard_connect_lip, Theme::keyboard_connect_border};
    case ButtonTone::Attention:
        return {Theme::keyboard_peach_top, Theme::keyboard_peach_bottom,
            Theme::keyboard_peach_lip, Theme::keyboard_peach_border};
    case ButtonTone::Destructive:
        return {Theme::chrome_status_missing, Theme::chrome_status_fault,
            Theme::controls_destructive_border, Theme::accent_error_icon};
    case ButtonTone::Primary:
        break;
    }
    return {Theme::keyboard_key_top, Theme::keyboard_key_bottom,
        Theme::keyboard_key_lip, Theme::keyboard_key_border};
}

// Every raised face is light, with the same high-contrast dark ink.
constexpr uint16_t raised_button_ink(ButtonTone)
{
    return Theme::keyboard_ink;
}

// control: Caller-owned action with bounds, caption and icon placement already prepared.
// tone: Independent of the action identifier, rendering size and touch bounds.
inline void style_raised_button(CODY2D::CapsuleControl &control, ButtonTone tone)
{
    const auto colors = raised_button_material(tone);
    control.top_color = colors.top;
    control.bottom_color = colors.bottom;
    control.border_color = colors.border;
    control.lip_color = colors.lip;
    control.lip_height = control.bounds.height > 2U ?
        static_cast<uint8_t>(std::min<uint16_t>(kRaisedButtonLipHeight, control.bounds.height - 2U)) : 0;
    if (control.corner_radius == 0) {
        control.corner_radius = std::min<uint16_t>(kRaisedButtonCornerRadius, control.bounds.height / 2U);
    }
    control.caption.color = raised_button_ink(tone);
    control.icon_color = raised_button_ink(tone);
}

// control: Prepared action whose hit target and caption are retained.
// tone: Visual role of this action.
// accent: Active Standalone palette color; zero uses the legacy material.
inline void style_themed_button(CODY2D::CapsuleControl &control, ButtonTone tone, uint16_t accent)
{
    if (!accent) {
        style_raised_button(control, tone);
        return;
    }
    if (tone == ButtonTone::Destructive) accent = Theme::accent_error_icon;
    if (tone == ButtonTone::Attention) accent = Theme::accent_warm;
    const bool primary = tone == ButtonTone::Primary || tone == ButtonTone::Positive;
    control.top_color = control.bottom_color = ElectricBlue::tint(accent, primary ? 88 : 35);
    control.border_color = primary ? accent : ElectricBlue::tint(accent, 140);
    control.border_bottom_color = ElectricBlue::tint(accent, primary ? 142 : 80);
    control.lip_height = 0;
    control.caption.color = control.icon_color = ElectricBlue::ink;
}

// Use the keyboard submit geometry and center the caption above the key's lip.
inline esp_err_t prepare_keyboard_action(CODY2D::CapsuleControl &control, const CODY2D::MonoFont &font,
    const char *label, CODY2D::Rect bounds, ButtonTone tone, size_t maximum)
{
    if (bounds.height <= kRaisedButtonLipHeight) return ESP_ERR_INVALID_SIZE;
    control = CODY2D::CapsuleControl{bounds};
    control.corner_radius = std::min<uint16_t>(kKeyboardActionRadius, bounds.height / 2U);
    auto face = bounds;
    face.height -= kRaisedButtonLipHeight;
    const auto error = prepare_text(font, label, face, raised_button_ink(tone), control.caption, maximum);
    if (error == ESP_OK) style_raised_button(control, tone);
    return error;
}

// Existing content-view gradients; these are distinct from the setup palette roles.
struct ControlColors { uint16_t top; uint16_t bottom; uint16_t border; };
inline constexpr ControlColors kContentPrimary{Theme::controls_content_primary_top,
    Theme::controls_content_primary_bottom, Theme::controls_content_primary_border};
inline constexpr ControlColors kContentSecondary{Theme::controls_content_secondary_top,
    Theme::controls_content_secondary_bottom, Theme::controls_content_secondary_border};
inline constexpr ControlColors kContentSelected{Theme::controls_content_selected_top,
    Theme::controls_content_selected_bottom, Theme::controls_content_selected_border};

// control: Caller-owned control; geometry, caption and enabled state are preserved.
// colors: Exact gradient and border values for its existing visual role.
inline void apply_control_colors(CODY2D::CapsuleControl &control, ControlColors colors)
{
    control.top_color = colors.top;
    control.bottom_color = colors.bottom;
    control.border_color = colors.border;
}

// control: Caller-owned button with bounds and enabled state already set.
// font: Immutable caption glyphs.
// text: Nonempty caption retained through frame retirement.
// color: Native RGB565 caption color.
// maximum: Maximum accepted caption length for the calling view.
// colors: Existing semantic gradient and border.
// Exception: Returns the original text measurement or preparation failure.
inline esp_err_t prepare_button(CODY2D::CapsuleControl &control, const CODY2D::MonoFont &font,
    const char *text, uint16_t color, size_t maximum, ControlColors colors)
{
    apply_control_colors(control, colors);
    return prepare_text(font, text, control.bounds, color, control.caption, maximum);
}

// control: Prepared action and unchanged interaction geometry.
// strip: Borrowed RGB565 tile.
// first_row: Logical tile y origin.
// first_column: Logical tile x origin.
// size: Square icon side in logical pixels; defaults to the standard 24-pixel action icon.
// Exception: Returns the original icon raster error or rejects an out-of-bounds icon.
inline esp_err_t draw_action_icon(const CODY2D::CapsuleControl &control, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column, uint16_t size = 24)
{
    if (control.icon == CODY2D::ActionIcon::None) return CODY2D::validate_surface(strip);
    if (size == 0) return ESP_ERR_INVALID_SIZE;
    const int left = control.icon_center.x - static_cast<int>(size / 2U);
    const int top = control.icon_center.y - static_cast<int>(size / 2U);
    const auto &bounds = control.bounds;
    if (left < bounds.x || top < bounds.y || left + size > bounds.x + bounds.width ||
        top + size > bounds.y + bounds.height) return ESP_ERR_INVALID_SIZE;
    return CODY2D::draw_action_icon_rows(control.icon,
        {static_cast<uint16_t>(left), static_cast<uint16_t>(top), size, size},
        control.enabled ? control.icon_color : Palette::muted, strip, first_row, first_column);
}

// control: Prepared action; a lip or two border stops specify a filled face.
inline bool has_button_face(const CODY2D::CapsuleControl &control)
{
    return control.lip_height != 0 || control.border_bottom_color != 0;
}

// control: Centered label, optionally preceded by a 24 px icon. The gap includes the bracket.
// strip: Borrowed native tile.
// first_row: Tile y origin.
// first_column: Tile x origin.
// Exception: Returns the first native fill failure.
inline esp_err_t draw_choice_brackets(const CODY2D::CapsuleControl &control, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column)
{
    const auto &label = control.caption.bounds;
    const int start = control.icon == CODY2D::ActionIcon::None ? label.x : control.icon_center.x - 12;
    const int left = start - control.bracket_gap;
    const int right = label.x + label.width + control.bracket_gap;
    const int top = label.y + (static_cast<int>(label.height) - 20) / 2;
    if (first_row >= top + 20 || first_row + strip.height <= top) return ESP_OK;
    for (int side = 0; side < 2; ++side) {
        const auto x = static_cast<uint16_t>(side ? right - 6 : left);
        const auto stem = static_cast<uint16_t>(side ? right - 2 : left);
        const auto y = static_cast<uint16_t>(top);
        for (const auto part : {CODY2D::Rect{stem, y, 2, 20}, CODY2D::Rect{x, y, 6, 2},
                CODY2D::Rect{x, static_cast<uint16_t>(y + 18), 6, 2}}) {
            const auto error = fill_rows(strip, first_row, first_column, part, control.caption.color);
            if (error != ESP_OK) return error;
        }
    }
    return ESP_OK;
}

// control: Prepared face, optional existing icon and unchanged interaction geometry.
// strip: Borrowed RGB565 tile.
// first_row: Logical tile y origin.
// first_column: Logical tile x origin.
// icon_size: Square side for the optional icon, without changing touch bounds.
// Exception: Returns the original icon, text or surface raster error.
inline esp_err_t draw_text_action(const CODY2D::CapsuleControl &control, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column, uint16_t icon_size = 24)
{
    if (has_button_face(control)) {
        auto face = control;
        face.icon = CODY2D::ActionIcon::None;
        const auto error = CODY2D::draw_capsule_rows(face, strip, first_row, first_column);
        return error == ESP_OK ? draw_action_icon(control, strip, first_row, first_column, icon_size) : error;
    }
    auto error = draw_action_icon(control, strip, first_row, first_column, icon_size);
    if (error == ESP_OK && control.enabled && control.bracket_gap)
        error = draw_choice_brackets(control, strip, first_row, first_column);
    if (error != ESP_OK || !control.caption.valid) return error;
    return CODY2D::draw_text_rows(control.caption, control.caption.text.length, strip, first_row, first_column);
}

// control: Receives a flat action with a complete touch target, including the unpainted space.
// font: Native label font.
// label: Text borrowed until frame retirement.
// bounds: Full action area.
// accent: Active theme.
// primary: Emphasize the main choice.
// enabled: Touch admission.
// icon: Optional original 24 px glyph, centered together with the label.
// Exception: Reports invalid bounds or an unrenderable caption.
inline esp_err_t prepare_choice(CODY2D::CapsuleControl &control, const CODY2D::MonoFont &font,
    const char *label, CODY2D::Rect bounds, uint16_t accent, bool primary, bool enabled,
    CODY2D::ActionIcon icon = CODY2D::ActionIcon::None)
{
    const uint16_t prefix = icon == CODY2D::ActionIcon::None ? 0 : 32;
    if (bounds.width <= prefix || bounds.height < 20) return ESP_ERR_INVALID_SIZE;
    control = CODY2D::CapsuleControl{bounds};
    control.enabled = enabled;
    auto slot = bounds;
    slot.x += prefix;
    slot.width -= prefix;
    const auto color = !enabled ? ElectricBlue::muted : primary ?
        CODY2D::blend_rgb565(ElectricBlue::ink, accent, 38) : ElectricBlue::rgb565(0xb5bfd4);
    const auto error = prepare_text(font, label, slot, color, control.caption, 32);
    if (error != ESP_OK) return error;
    if (prefix) {
        control.icon = icon;
        control.icon_color = color;
        control.icon_center = {static_cast<int16_t>(control.caption.origin.x - 20),
            static_cast<int16_t>(bounds.y + bounds.height / 2)};
    }
    const int space = (slot.width - control.caption.bounds.width) / 2;
    if (enabled && primary && space >= 8) control.bracket_gap = static_cast<uint8_t>(std::min(16, space));
    return ESP_OK;
}

} // namespace CODY::UI
