#pragma once

#include "CODY_title_style.hpp"

namespace CODY {

inline constexpr uint16_t kMenuPortraitWidth = 56;
inline constexpr uint16_t kMenuPortraitHeight = 52;
inline constexpr uint16_t kMenuPortraitTop = 74;
inline constexpr uint16_t kMenuPortraitGap = 14;

// title: Short title drawn at three pixels per source cell.
// Exception: None. The title and face form a centered pair on the 466 pixel display.
inline CODY2D::Rect menu_portrait_bounds(CODY2D::TextSpan title)
{
    const auto width = TitleStyleDetail::width(title.length, 3);
    const auto group_width = kMenuPortraitWidth + kMenuPortraitGap + width;
    return {static_cast<uint16_t>((466U - group_width) / 2U), kMenuPortraitTop,
        kMenuPortraitWidth, kMenuPortraitHeight};
}

// title: Same printable caption used to place its adjacent portrait.
// Exception: None. Callers reserve the header above their first row.
inline CODY2D::Rect menu_portrait_heading_bounds(CODY2D::TextSpan title)
{
    const auto portrait = menu_portrait_bounds(title);
    return {static_cast<uint16_t>(portrait.x + portrait.width + kMenuPortraitGap), 82,
        static_cast<uint16_t>(TitleStyleDetail::width(title.length, 3)), 40};
}

// No parameters. Compose the portrait before the display worker starts animation or accepts Studio requests.
// Exception: Logs and returns any fixed-pose composition failure.
esp_err_t initialize_menu_portrait();

// No parameters. Update the frozen boot portrait with the confirmed character theme.
// Exception: An unavailable theme retains the last confirmed palette.
esp_err_t prepare_menu_portrait();

// bounds: Small face slot or 192 x 192 body slot, in logical display coordinates.
// strip: Borrowed RGB565 tile.
// first_row: Logical tile y origin.
// first_column: Logical tile x origin.
// Exception: Returns original tile errors and rejects unsupported portrait geometry.
esp_err_t draw_menu_portrait_rows(CODY2D::Rect bounds, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column);

} // namespace CODY
