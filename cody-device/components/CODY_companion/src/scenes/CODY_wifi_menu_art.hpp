#pragma once

#include "CODY_typography.hpp"
#include "CODY_ui_components.hpp"

namespace CODY::wifi_menu_art {

inline constexpr char kHeadingText[] = "Set up Wi-Fi";
inline constexpr char kConnectionHelp[] = "Choose how to connect";
inline constexpr char kPairText[] = "Use Bluetooth";
inline constexpr char kWifiText[] = "Choose a network";
inline constexpr char kNamePrefix[] = "AiGadget-";
inline constexpr size_t kNameLength = sizeof(kNamePrefix) - 1U + 6U;

// name: Retained observed Bluetooth identity, or empty if unavailable.
// line: Display-owned caption retained through frame retirement.
// Exception: Preserves glyph measurement and geometry errors.
inline esp_err_t prepare_identity(const char *name, CODY2D::TextLine &line)
{
    return UI::prepare_text(Typography::secondary(), name[0] == '\0' ? kConnectionHelp : name,
        {83, 106, 300, 27}, Theme::text_secondary, line, 31);
}

// label: Complete static action caption.
// icon: Existing Bluetooth or Wi-Fi glyph.
// color: Semantic connection color for the glyph.
// bounds: Original action hit rectangle on the circular display.
// enabled: True when the route admits the action.
// control: Retained native control used for both touch and rendering.
// Exception: Preserves native glyph errors and rejects invalid caption geometry.
inline esp_err_t prepare_choice(const char *label, CODY2D::ActionIcon icon, uint16_t color,
    CODY2D::Rect bounds, bool enabled, CODY2D::CapsuleControl &control)
{
    constexpr uint16_t label_left = 144;
    const uint16_t right = bounds.x + bounds.width;
    if (right <= label_left) return ESP_ERR_INVALID_SIZE;
    control = {bounds, {}, 0, 0, enabled};
    control.icon = icon;
    control.icon_color = color;
    control.icon_center = {120, static_cast<int16_t>(bounds.y + bounds.height / 2U)};
    return UI::prepare_text(Typography::system(), label,
        {label_left, bounds.y, static_cast<uint16_t>(right - label_left), bounds.height},
        enabled ? Theme::text_primary : Theme::text_muted, control.caption, 31, UI::TextAlignment::Left);
}

} // namespace CODY::wifi_menu_art
