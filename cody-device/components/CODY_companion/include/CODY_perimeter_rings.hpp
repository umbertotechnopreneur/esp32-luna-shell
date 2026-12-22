#pragma once

#include <algorithm>
#include <cmath>

#include "CODY_ui_components.hpp"
#include "sdkconfig.h"
#include "esp_log.h"

namespace CODY::PerimeterRings {

struct Readings {
    uint16_t quota_basis_points = 0;
    int8_t battery_percent = -1; // Negative when the battery observation is unavailable.
    bool show_empty_quota = false; // A verified zero can retain the track.
};

struct Palette {
    uint16_t battery_track = Theme::perimeter_battery_track;
    uint16_t battery_green = Theme::perimeter_battery_green;
    uint16_t battery_yellow = Theme::perimeter_battery_yellow;
    uint16_t quota_track_base = UI::ElectricBlue::canvas;
};

inline constexpr uint16_t kCanvasSize = 466;
inline constexpr float kCenter = kCanvasSize / 2.f;
inline constexpr float kInnerEdge = 223.5f;
inline constexpr float kOuterEdge = 229.5f;
inline constexpr float kBatteryOuterEdge = kInnerEdge - 1.f;
inline constexpr float kBatteryInnerEdge = kBatteryOuterEdge - (kOuterEdge - kInnerEdge);
static_assert(kInnerEdge - kBatteryOuterEdge == 1.f, "Perimeter rings require a one-pixel radial gap");
inline constexpr float kTau = 6.28318530718f;

// operation: Failed raster or input operation.
// error: Original failure code returned to the caller.
// Exception: None.
inline esp_err_t raster_result(const char *operation, esp_err_t error)
{
    if (error != ESP_OK) ESP_LOGE("CODY_perimeter", "%s failed (%s)", operation, esp_err_to_name(error));
    return error;
}

// angle: Clockwise radians from twelve o'clock, excluding one full revolution.
inline uint16_t perimeter_color(float angle)
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    constexpr auto violet = UI::ElectricBlue::rgb565(0xc565f0);
    constexpr auto blue = UI::ElectricBlue::rgb565(0x43a8ff);
    return CODY2D::blend_rgb565(blue, violet, static_cast<uint8_t>(angle * 255.f / kTau));
#else
    constexpr uint16_t stops[]{Theme::perimeter_assistant_quota_stops_0, Theme::perimeter_assistant_quota_stops_1,
        Theme::perimeter_assistant_quota_stops_2, Theme::perimeter_assistant_quota_stops_3,
        Theme::perimeter_assistant_quota_stops_4};
    const float sample = angle * 4.f / kTau;
    const unsigned index = std::min(static_cast<unsigned>(sample), 3U);
    const auto level = static_cast<uint8_t>((sample - index) * 255.f);
    return CODY2D::blend_rgb565(stops[index + 1U], stops[index], level);
#endif
}
// readings: Independent caller-verified values for both rings.
// strip: Borrowed RGB565 tile carrying original stride and storage byte order.
// first_row: Logical y of the tile.
// first_column: Logical x of the tile.
// opacity: Whole-ring visibility for temporary QR chrome.
// palette: Semantic track and battery gradient colors.
// Exception: Returns the original surface or argument error.
inline esp_err_t draw_rows(Readings readings, CODY2D::Surface strip, uint16_t first_row,
    uint16_t first_column, uint8_t opacity = 255, Palette palette = {})
{
    const auto remaining = readings.quota_basis_points;
    const auto battery_percent = readings.battery_percent;
    if (remaining > 10000 || battery_percent < -1 || battery_percent > 100) {
        return raster_result("draw perimeter values", ESP_ERR_INVALID_ARG);
    }
    const bool show_battery = battery_percent >= 0;
    const bool show_quota = remaining != 0 || readings.show_empty_quota;
    if (!show_quota && !show_battery) { return ESP_OK; }
    const esp_err_t error = CODY2D::validate_surface(strip);
    if (error != ESP_OK) { return raster_result("draw perimeter tile", error); }
    const int bottom = first_row + strip.height;
    const int right = first_column + strip.width;
    if (bottom > kCanvasSize || right > kCanvasSize) {
        return raster_result("draw perimeter bounds", ESP_ERR_INVALID_SIZE);
    }
    const float quota_extent = kTau * remaining / 10000.f;
    const float battery_start = kTau * (100 - battery_percent) / 100.f;
    const float outer_edge = show_quota ? kOuterEdge : kBatteryOuterEdge;
    const float inner_edge = show_battery ? kBatteryInnerEdge : kInnerEdge;
    const float far_x = std::max(std::abs(first_column + .5f - kCenter), std::abs(right - .5f - kCenter));
    const float far_y = std::max(std::abs(first_row + .5f - kCenter), std::abs(bottom - .5f - kCenter));
    if (far_x * far_x + far_y * far_y <= inner_edge * inner_edge) return ESP_OK;
    for (int y = first_row; y < bottom; ++y) {
        const float dy = y + .5f - kCenter;
        const float outer_square = outer_edge * outer_edge - dy * dy;
        if (outer_square <= 0.f) { continue; }
        const float outer_extent = std::sqrt(outer_square);
        const float inner_square = inner_edge * inner_edge - dy * dy;
        const float inner_extent = inner_square > 0.f ? std::sqrt(inner_square) : 0.f;
        const int row_left = std::max<int>(first_column, static_cast<int>(std::ceil(kCenter - .5f - outer_extent)));
        const int row_right = std::min(right, static_cast<int>(std::floor(kCenter - .5f + outer_extent)) + 1);
        const int skip_left = static_cast<int>(std::floor(kCenter - .5f - inner_extent)) + 1;
        const int skip_right = static_cast<int>(std::ceil(kCenter - .5f + inner_extent));
        for (int x = row_left; x < row_right; ++x) {
            // Skip the entire interior chord and shade only the perimeter bands.
            if (x >= skip_left && x < skip_right) {
                x = skip_right - 1;
                continue;
            }
            const float dx = x + .5f - kCenter;
            const float radius = std::sqrt(dx * dx + dy * dy);
            const bool battery_pixel = show_battery && radius <= kBatteryOuterEdge;
            if (!battery_pixel && !show_quota) continue;
            const float coverage = battery_pixel
                ? std::min(radius - kBatteryInnerEdge, kBatteryOuterEdge - radius)
                : std::min(radius - kInnerEdge, kOuterEdge - radius);
            if (coverage <= 0.f) { continue; }
            float angle = std::atan2(dx, -dy);
            if (angle < 0.f) { angle += kTau; }
            float alpha = std::min(coverage, 1.f) * opacity / 255.f;
            uint16_t foreground = palette.battery_track;
            if (battery_pixel && battery_percent > 0) {
                // Like the quota ring, the empty arc grows clockwise from twelve.
                const float fill = battery_percent == 100 ? 1.f :
                    std::clamp((angle - battery_start) * radius + .5f, 0.f, 1.f);
                if (fill > 0.f) {
                    const float counterclockwise = kTau - angle;
                    const auto gradient = static_cast<uint8_t>(
                        std::min(counterclockwise / (kTau - battery_start), 1.f) * 255.f);
                    const auto color = CODY2D::blend_rgb565(palette.battery_yellow, palette.battery_green, gradient);
                    foreground = CODY2D::blend_rgb565(color, palette.battery_track, static_cast<uint8_t>(fill * 255.f));
                }
            } else if (!battery_pixel) {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
                // The bright arc starts at twelve and spans only the remaining quota.
                const float fill = remaining == 0 ? 0.f :
                    remaining == 10000 ? 1.f : (quota_extent - angle) * radius + .5f;
                const auto color = perimeter_color(angle);
                const auto track = CODY2D::blend_rgb565(UI::Palette::muted, palette.quota_track_base, 32);
                foreground = CODY2D::blend_rgb565(color, track,
                    static_cast<uint8_t>(std::clamp(fill, 0.f, 1.f) * 255.f));
#else
                const float fill = remaining == 0 ? 0.f :
                    remaining == 10000 ? 1.f : (angle - (kTau - quota_extent)) * radius + .5f;
                alpha = std::min(alpha, fill);
                if (alpha <= 0.f) { continue; }
                foreground = perimeter_color(angle);
#endif
            }
            auto &pixel = strip.pixels[(y - first_row) * strip.stride + x - first_column];
            const uint16_t background = CODY2D::rgb565_stored_to_native(pixel, strip.byte_order);
            const uint16_t color = CODY2D::blend_rgb565(foreground, background,
                static_cast<uint8_t>(alpha * 255.f + .5f));
            pixel = CODY2D::rgb565_native_to_stored(color, strip.byte_order);
        }
    }
    return ESP_OK;
}

} // namespace CODY::PerimeterRings
