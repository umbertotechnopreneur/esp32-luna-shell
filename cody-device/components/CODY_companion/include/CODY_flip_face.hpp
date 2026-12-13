#pragma once

#include "CODY2D_paths.hpp"
#include "CODY_ui_components.hpp"

namespace CODY::FlipFace {

inline constexpr auto kInk = UI::ElectricBlue::rgb565(0xf3e8dc);
inline constexpr auto kTop = UI::ElectricBlue::rgb565(0x35363a);
inline constexpr auto kBottom = UI::ElectricBlue::rgb565(0x202124);

// bounds: Complete slot in logical display coordinates.
inline CODY2D::CapsuleControl plate(CODY2D::Rect bounds)
{
    CODY2D::CapsuleControl face{bounds};
    face.corner_radius = 7;
    face.top_color = kTop;
    face.bottom_color = kBottom;
    face.border_color = UI::ElectricBlue::rgb565(0x47474a);
    face.border_bottom_color = UI::ElectricBlue::rgb565(0x141518);
    return face;
}

// bounds: Slot holding both halves of the printed glyph.
// strip: Borrowed native tile.
// row: Logical top of the tile.
// column: Logical left of the tile.
// Exception: Preserves the original antialiased stroke error.
inline esp_err_t draw_hinge(CODY2D::Rect bounds, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const float middle = bounds.y + bounds.height / 2.f;
    const float left = bounds.x + 2.f;
    const float right = bounds.x + bounds.width - 2.f;
    auto error = CODY2D::stroke_rows(strip, row, {left, middle}, {right, middle}, 2.1f,
        UI::ElectricBlue::rgb565(0x211515), column);
    for (const float pin : {left, right}) {
        if (error == ESP_OK) error = CODY2D::stroke_rows(strip, row, {pin, middle - 4.f}, {pin, middle + 4.f},
            2.1f, UI::ElectricBlue::rgb565(0x77777a), column);
    }
    return error;
}

} // namespace CODY::FlipFace
