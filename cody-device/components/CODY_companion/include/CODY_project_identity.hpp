/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include "CODY_theme_generated.hpp"

namespace CODY {

// color: Codex project palette ID from the PC; zero or an unrecognized value uses neutral grey.
inline uint16_t codex_project_color(uint8_t color) noexcept
{
    constexpr uint16_t colors[]{
        Theme::project_unknown, Theme::project_black, Theme::project_blue, Theme::project_green,
        Theme::project_orange, Theme::project_pink, Theme::project_purple, Theme::project_red,
        Theme::project_yellow, Theme::project_cyan, Theme::project_teal, Theme::project_white, Theme::project_brown};
    return color < sizeof(colors) / sizeof(colors[0]) ? colors[color] : colors[0];
}

} // namespace CODY
