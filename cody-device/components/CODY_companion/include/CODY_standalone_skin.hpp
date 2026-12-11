#pragma once

#include "CODY_ui_navigation.hpp"

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
namespace CODY::UI {

// Broad edge light and a shorter specular highlight on the upper-left arc.
constexpr auto corner_light_mask()
{
    std::array<std::array<uint8_t, 117>, 117> mask{};
    constexpr int radius = 231;
    constexpr int inner = 166;
    constexpr int highlight_inner = 218;
    for (int y = 0; y < 117; ++y) {
        for (int x = 0; x < 117; ++x) {
            const int dx = 233 - 2 * x;
            const int dy = 233 - 2 * y;
            const int distance = dx * dx + dy * dy;
            if (distance >= radius * radius || distance <= inner * inner) continue;
            const int difference = dx >= dy ? dx - dy : dy - dx;
            const int angle = std::max(0, 158 - difference);
            const int edge = 255 * (distance - inner * inner) / (radius * radius - inner * inner);
            const int broad = edge * edge * angle / (255 * 510);
            const int from_glint = dx - dy + 25;
            const int span = std::max(0, 76 - (from_glint < 0 ? -from_glint : from_glint));
            const int depth = std::max(0, distance - highlight_inner * highlight_inner);
            const int glint = 190 * depth * span / ((radius * radius - highlight_inner * highlight_inner) * 76);
            mask[y][x] = static_cast<uint8_t>(std::min(255, broad + glint));
        }
    }
    return mask;
}

inline constexpr auto kCornerLightMask = corner_light_mask();

inline constexpr std::array<uint16_t, 3> kCornerBackgrounds{0, ElectricBlue::canvas, Theme::surface_pairing};

struct CornerLightPalette {
    uint16_t accent = 0;
    std::array<uint16_t, 256> inks{};
    std::array<std::array<uint16_t, 256>, kCornerBackgrounds.size()> flat{};
};

inline void prepare_corner_light(CornerLightPalette &palette, uint16_t accent)
{
    if (palette.accent == accent) return;
    const uint16_t highlight = CODY2D::blend_rgb565(
        accent == ElectricBlue::icon ? ElectricBlue::rgb565(0x1ed9ff) : ElectricBlue::ink, accent, 152);
    for (size_t level = 0; level < palette.inks.size(); ++level) {
        const auto opacity = static_cast<uint8_t>(level);
        const auto specular = static_cast<uint8_t>(level > 95 ? (level - 95U) * 255U / 160U : 0U);
        palette.inks[level] = CODY2D::blend_rgb565(highlight, accent, specular);
        for (size_t i = 0; i < kCornerBackgrounds.size(); ++i)
            palette.flat[i][level] = CODY2D::blend_rgb565(palette.inks[level], kCornerBackgrounds[i], opacity);
    }
    palette.accent = accent;
}

inline void draw_corner_light(CODY2D::Surface strip, uint16_t row, uint16_t column,
    const CornerLightPalette &palette, uint16_t background, bool flat_background)
{
    const uint16_t *cached = nullptr;
    if (flat_background) {
        for (size_t i = 0; i < kCornerBackgrounds.size(); ++i)
            if (background == kCornerBackgrounds[i]) cached = palette.flat[i].data();
    }
    const int bottom = std::min<int>(row + strip.height, 234);
    const int right = std::min<int>(column + strip.width, 234);
    for (int y = row; y < bottom; ++y) {
        const auto &shade = kCornerLightMask[y / 2];
        auto *pixels = strip.pixels + (y - row) * strip.stride;
        for (int x = column; x < right; ++x) {
            const auto opacity = shade[x / 2];
            if (opacity == 0) continue;
            auto &pixel = pixels[x - column];
            const auto color = cached ? cached[opacity] : CODY2D::blend_rgb565(palette.inks[opacity],
                CODY2D::rgb565_stored_to_native(pixel, strip.byte_order), opacity);
            pixel = CODY2D::rgb565_native_to_stored(color, strip.byte_order);
        }
    }
}

} // namespace CODY::UI
#endif
