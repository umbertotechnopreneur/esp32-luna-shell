/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include "CODY_ui_components.hpp"
#include "CODY_theme_generated.hpp"

namespace CODY {

// project: Observed ASCII project label; use its common prefix across compact and full projections.
inline uint16_t codex_project_color(const char *project) noexcept
{
    if (!project || !*project) return UI::Palette::muted;
    uint32_t hash = 2166136261U;
    for (unsigned i = 0; i < 16 && project[i]; ++i)
        hash = (hash ^ static_cast<unsigned char>(project[i])) * 16777619U;
    constexpr uint16_t colors[]{UI::Palette::cyan, Theme::secondary_muted, UI::Palette::warning};
    return colors[hash % 3];
}

} // namespace CODY
