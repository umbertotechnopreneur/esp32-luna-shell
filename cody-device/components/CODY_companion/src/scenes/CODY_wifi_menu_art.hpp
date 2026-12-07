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
// tone: Keyboard key material for this connection choice.
// bounds: Shared visual and touch rectangle on the circular display.
// enabled: True when the route admits the action.
// control: Retained native control used for both touch and rendering.
// Exception: Preserves native glyph errors and rejects invalid caption geometry.
inline esp_err_t prepare_choice(const char *label, CODY2D::ActionIcon icon, UI::ButtonTone tone,
    CODY2D::Rect bounds, bool enabled, CODY2D::CapsuleControl &control)
{
    constexpr uint16_t label_inset = 61;
    constexpr uint16_t right_inset = 17;
    if (bounds.width <= label_inset + right_inset || bounds.height <= UI::kRaisedButtonLipHeight)
        return ESP_ERR_INVALID_SIZE;
    control = CODY2D::CapsuleControl{bounds};
    control.enabled = enabled;
    control.corner_radius = std::min<uint16_t>(UI::kKeyboardActionRadius, bounds.height / 2U);
    UI::style_raised_button(control, tone);
    const auto face_height = static_cast<uint16_t>(bounds.height - control.lip_height);
    control.icon = icon;
    control.icon_center = {static_cast<int16_t>(bounds.x + 37), static_cast<int16_t>(bounds.y + face_height / 2U)};
    return UI::prepare_text(Typography::system(), label,
        {static_cast<uint16_t>(bounds.x + label_inset), bounds.y,
         static_cast<uint16_t>(bounds.width - label_inset - right_inset), face_height},
        UI::raised_button_ink(tone), control.caption, 31, UI::TextAlignment::Left);
}

} // namespace CODY::wifi_menu_art
