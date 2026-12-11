#pragma once

#include <algorithm>
#include <cstdint>
#include <initializer_list>

#include "CODY2D.hpp"
#include "CODY2D_paths.hpp"
#include "CODY_theme_generated.hpp"
#include "CODY_ui_components.hpp"
#include "../../../assets/cody/boot-menu-icons/generated/boot_icons.hpp"

namespace CODY {

enum class BootIcon : uint8_t { Settings, Events, Counters, About, Codex, Wifi };

inline esp_err_t draw_standalone_boot_icon(BootIcon icon, CODY2D::Rect bounds, uint16_t ink,
    CODY2D::Surface strip, uint16_t row, uint16_t column, uint16_t samples_per_axis = 1)
{
    if (row >= bounds.y + bounds.height || row + strip.height <= bounds.y ||
        column >= bounds.x + bounds.width || column + strip.width <= bounds.x) return ESP_OK;
    using CODY2D::Vec2;
    const auto stroke = [&](std::initializer_list<Vec2> points, float width = 2.7f) -> esp_err_t {
        auto it = points.begin();
        const auto map = [&](Vec2 point) -> Vec2 {
            return {bounds.x + point.x * samples_per_axis, bounds.y + point.y * samples_per_axis};
        };
        for (auto previous = it++; it != points.end(); previous = it++) {
            const auto error = CODY2D::stroke_rows(strip, row, map(*previous), map(*it),
                width * samples_per_axis, ink, column);
            if (error != ESP_OK) return error;
        }
        return ESP_OK;
    };
    esp_err_t error = ESP_OK;
    switch (icon) {
    case BootIcon::Settings:
        error = stroke({{18,3},{26,3},{27,9},{31,11},{37,9},{41,15},{37,20},{37,24},{41,29},
            {37,35},{31,33},{27,35},{26,41},{18,41},{17,35},{13,33},{7,35},{3,29},{7,24},
            {7,20},{3,15},{7,9},{13,11},{17,9},{18,3}});
        if (error == ESP_OK) error = stroke({{22,14},{27,16},{30,22},{27,28},{22,30},{17,28},{14,22},{17,16},{22,14}});
        return error;
    case BootIcon::Events:
        error = stroke({{5,30},{10,24},{10,16},{12,11},{16,7},{22,6},{28,7},{32,11},{34,16},{34,24},{39,30},{5,30}});
        if (error == ESP_OK) error = stroke({{17,32},{19,36},{22,37},{25,36},{27,32}});
        if (error == ESP_OK) error = stroke({{22,3},{22,6}});
        return error;
    case BootIcon::Counters:
        error = stroke({{7,34},{4,34},{4,28},{6,20},{11,14},{17,10},{22,9},{27,10},{33,14},{38,20},{40,28},{40,34},{37,34}});
        if (error == ESP_OK) error = stroke({{22,10},{22,15}});
        if (error == ESP_OK) error = stroke({{10,16},{13,20}});
        if (error == ESP_OK) error = stroke({{33,16},{30,20}});
        if (error == ESP_OK) error = stroke({{22,31},{31,22}}, 3.5f);
        return error;
    case BootIcon::About:
        error = stroke({{22,3},{30,5},{36,10},{40,17},{41,22},{39,30},{34,36},{27,40},{22,41},
            {14,39},{8,34},{4,27},{3,22},{5,14},{10,8},{17,4},{22,3}});
        if (error == ESP_OK) error = stroke({{22,14},{22,14.5f}}, 3.6f);
        if (error == ESP_OK) error = stroke({{18,22},{22,22},{22,32},{26,32}});
        return error;
    case BootIcon::Codex:
        error = stroke({{24,24},{25,27},{23,31},{16,38},{11,41},{6,40},{3,37},{3,32},{6,27},{13,20},{17,18},{20,19}});
        if (error == ESP_OK) error = stroke({{20,20},{19,17},{21,13},{28,6},{33,3},{38,4},{41,7},
            {41,12},{38,17},{31,24},{27,26},{24,25}});
        return error;
    case BootIcon::Wifi:
        error = stroke({{3,15},{10,10},{16,8},{22,7},{28,8},{34,10},{41,15}}, 3.4f);
        if (error == ESP_OK) error = stroke({{9,22},{15,18},{22,17},{29,18},{35,22}}, 3.4f);
        if (error == ESP_OK) error = stroke({{15,29},{19,26},{22,25},{25,26},{29,29}}, 3.4f);
        if (error == ESP_OK) error = stroke({{22,35},{22,35.5f}}, 5.f);
        return error;
    }
    return ESP_ERR_INVALID_ARG;
}

// icon: Explicit menu action artwork, never inferred from a label.
// bounds: Square logical icon area; the radial menu displays 16x16 artwork at 4x.
// enabled: Disabled artwork is dimmed while its existing hit target remains inactive.
// strip: Borrowed RGB565 tile with its original stride and byte order.
// first_row: Logical tile y origin.
// first_column: Logical tile x origin.
// Exception: Preserves surface failures and rejects invalid identities or geometry.
inline esp_err_t draw_boot_icon_rows(BootIcon icon, CODY2D::Rect bounds, bool enabled,
    CODY2D::Surface strip, uint16_t first_row, uint16_t first_column, uint16_t accent = 0)
{
    const auto error = CODY2D::validate_surface(strip);
    if (error != ESP_OK) return error;
    if (bounds.width == 0 || bounds.width != bounds.height || bounds.width > 64 ||
        static_cast<uint32_t>(bounds.x) + bounds.width > 466U ||
        static_cast<uint32_t>(bounds.y) + bounds.height > 466U ||
        static_cast<uint32_t>(first_column) + strip.width > 466U ||
        static_cast<uint32_t>(first_row) + strip.height > 466U) return ESP_ERR_INVALID_ARG;
    if (accent) return draw_standalone_boot_icon(icon, bounds,
        enabled ? accent : UI::ElectricBlue::tint(accent, 126), strip, first_row, first_column);
    const uint8_t *cells = nullptr;
    const uint16_t *palette = nullptr;
    switch (icon) {
    case BootIcon::Settings: cells = BootIconData::settings_cells; palette = BootIconData::settings_palette; break;
    case BootIcon::Events: cells = BootIconData::events_cells; palette = BootIconData::events_palette; break;
    case BootIcon::Counters: cells = BootIconData::counters_cells; palette = BootIconData::counters_palette; break;
    case BootIcon::About: cells = BootIconData::about_cells; palette = BootIconData::about_palette; break;
    case BootIcon::Codex:
        return CODY2D::draw_action_icon_rows(CODY2D::ActionIcon::Link, bounds,
            enabled ? Theme::primary_muted : Theme::text_muted,
            strip, first_row, first_column);
    case BootIcon::Wifi:
        return CODY2D::draw_action_icon_rows(CODY2D::ActionIcon::Wifi, bounds,
            enabled ? Theme::accent_cyan : Theme::text_muted,
            strip, first_row, first_column);
    default: return ESP_ERR_INVALID_ARG;
    }
    const uint32_t left = std::max<uint32_t>(bounds.x, first_column);
    const uint32_t top = std::max<uint32_t>(bounds.y, first_row);
    const uint32_t right = std::min<uint32_t>(bounds.x + bounds.width, first_column + strip.width);
    const uint32_t bottom = std::min<uint32_t>(bounds.y + bounds.height, first_row + strip.height);
    for (uint32_t y = top; y < bottom; ++y) {
        auto *destination = strip.pixels + (y - first_row) * strip.stride;
        const uint32_t source_y = ((y - bounds.y) * 16U / bounds.height) * 2U + 1U;
        for (uint32_t x = left; x < right; ++x) {
            const uint32_t source_x = ((x - bounds.x) * 16U / bounds.width) * 2U + 1U;
            const uint32_t cell = source_y * 32U + source_x;
            const uint8_t packed = cells[cell / 2U];
            const uint8_t index = cell % 2U == 0 ? packed >> 4U : packed & 0x0fU;
            if (index == 0) continue;
            auto &pixel = destination[x - first_column];
            const uint16_t back = CODY2D::rgb565_stored_to_native(pixel, strip.byte_order);
            uint16_t color = palette[index];
            if (!enabled) color = CODY2D::blend_rgb565(color, back, 96);
            pixel = CODY2D::rgb565_native_to_stored(color, strip.byte_order);
        }
    }
    return ESP_OK;
}

} // namespace CODY
