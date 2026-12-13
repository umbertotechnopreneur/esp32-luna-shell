#pragma once

#include "CODY2D_controls.hpp"
#include "CODY2D_paths.hpp"
#include "CODY_damage.hpp"
#include "CODY_theme_generated.hpp"
#include "CODY_ui_components.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include "sdkconfig.h"

namespace CODY::UI {

inline constexpr CODY2D::Rect kBackBounds{10, 203, 60, 60};
inline constexpr CODY2D::Rect kForwardBounds{396, 203, 60, 60};
inline constexpr int kWingWidth = 68;
inline constexpr int kPanelSize = 466;
inline constexpr int kPanelCenter = kPanelSize / 2;
inline constexpr int kWingOuterDiameter = 430; // Leave clearance inside both perimeter rings.
enum class NavigationDirection : uint8_t { Previous, Next };

// Display-owner state shared by drawing and hit testing. Gesture admission stays route-owned.
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
inline bool side_buttons_visible = false;
#else
inline constexpr bool side_buttons_visible = true;
#endif

struct NavigationButton {
    CODY2D::Rect bounds; // The full touch target also bounds the narrower painted capsule.
    NavigationDirection direction;
    bool enabled = true;
    uint16_t corner_radius = 0; // Zero uses the capsule's half-height radius.
    bool wing = false;

    // point: Logical acquired contact in the display orientation.
    // Exception: None. Disabled navigation does not admit touch.
    bool contains(CODY2D::Point point) const
    {
        if (wing) {
            if (!side_buttons_visible) return false;
            const int x = direction == NavigationDirection::Previous ? point.x : kPanelSize - 1 - point.x;
            const int dx = 2 * x + 1 - kPanelSize;
            const int dy = 2 * point.y + 1 - kPanelSize;
            return enabled && x >= 0 && x < kWingWidth && point.y >= 0 && point.y < kPanelSize &&
                dx * dx + dy * dy < kWingOuterDiameter * kWingOuterDiameter;
        }
        CODY2D::CapsuleControl shape{bounds};
        shape.enabled = enabled;
        shape.corner_radius = corner_radius;
        return CODY2D::capsule_contains(shape, point);
    }
};

// direction: Semantic previous or next destination.
// enabled: Route-owned admission for an existing control.
// Exception: None.
inline constexpr NavigationButton lateral_navigation_button(NavigationDirection direction, bool enabled = true)
{
    return {direction == NavigationDirection::Previous ? kBackBounds : kForwardBounds, direction, enabled, 0,
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        true
#else
        false
#endif
    };
}

// direction: Side of the existing circular lateral navigation slot.
// Exception: None. The rectangular control bounds fit inside the panel chord.
inline constexpr DamageRect lateral_navigation_bounds(NavigationDirection direction)
{
    const auto bounds = lateral_navigation_button(direction).bounds;
    return {bounds.x, bounds.y, static_cast<uint16_t>(bounds.x + bounds.width),
        static_cast<uint16_t>(bounds.y + bounds.height)};
}

// The raster itself clips the curved wing against the panel perimeter.
inline constexpr DamageRect lateral_navigation_raster_bounds(NavigationDirection direction)
{
    const auto button = lateral_navigation_button(direction);
    if (button.wing) {
        const uint16_t left = direction == NavigationDirection::Previous ? 0 : kPanelSize - kWingWidth;
        return {left, kWingWidth, static_cast<uint16_t>(left + kWingWidth), kPanelSize - kWingWidth};
    }
    return lateral_navigation_bounds(direction);
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// One mirrored shade map, generated at compile time from the panel chord.
constexpr auto wing_shades()
{
    std::array<std::array<uint8_t, kWingWidth>, kPanelCenter> shades{};
    for (int y = kWingWidth; y < kPanelCenter; ++y) {
        const int dy = 2 * y + 1 - kPanelSize;
        int edge = 0;
        while (edge < kWingWidth) {
            const int dx = 2 * edge + 1 - kPanelSize;
            if (dx * dx + dy * dy < kWingOuterDiameter * kWingOuterDiameter) break;
            ++edge;
        }
        edge += 3;
        const int width = kWingWidth - edge;
        const int shoulder = 255 - (kPanelCenter - 1 - y) * 143 / (kPanelCenter - kWingWidth);
        for (int x = edge; x < kWingWidth; ++x) {
            const int depth = x - edge;
            const int rolloff = (width - depth) * 86 / width;
            const int lip_depth = std::max(0, 12 - (depth < 3 ? 3 - depth : depth - 3));
            const int highlight = lip_depth * lip_depth * 139 / 144;
            const int shade = 18 + (rolloff + highlight) * shoulder / 255;
            shades[y][x] = static_cast<uint8_t>(shade);
        }
    }
    return shades;
}

inline constexpr auto kWingShades = wing_shades();

constexpr auto wing_inner_coverage()
{
    std::array<uint8_t, kWingWidth> coverage{};
    constexpr int feather = 18;
    for (int x = 0; x < kWingWidth; ++x) {
        const int t = std::clamp(kWingWidth - 1 - x - 3, 0, feather);
        coverage[x] = static_cast<uint8_t>(255 * t * t * (3 * feather - 2 * t) / (feather * feather * feather));
    }
    return coverage;
}

inline constexpr auto kWingInnerCoverage = wing_inner_coverage();

struct WingPalette {
    uint16_t accent = 0;
    std::array<uint16_t, 256> shades{};
    std::array<uint16_t, kWingWidth * (kPanelSize - 2 * kWingWidth)> raster{};
};

inline esp_err_t paint_navigation_wing(CODY2D::Surface strip, const WingPalette &palette)
{
    for (int y = kWingWidth; y < kPanelSize - kWingWidth; ++y) {
        const auto &shades = kWingShades[std::min(y, kPanelSize - 1 - y)];
        auto *pixels = strip.pixels + (y - kWingWidth) * strip.stride;
        for (int x = 0; x < kWingWidth; ++x) pixels[x] = shades[x] ? palette.shades[shades[x]] : 0;
    }
    const uint16_t colors[] = {ElectricBlue::canvas, palette.shades[183],
        CODY2D::blend_rgb565(palette.shades[230], ElectricBlue::ink, 34)};
    const float widths[] = {11.f, 8.f, 5.5f};
    for (size_t layer = 0; layer < 3; ++layer) {
        const float offset = layer == 0 ? -1.f : layer == 1 ? 1.f : 0.f;
        const CODY2D::Vec2 upper{48.f, 217.f + offset};
        const CODY2D::Vec2 tip{28.f, 233.f + offset};
        const CODY2D::Vec2 lower{48.f, 249.f + offset};
        auto error = CODY2D::stroke_rows(strip, kWingWidth, upper, tip, widths[layer], colors[layer], 0);
        if (error == ESP_OK) error = CODY2D::stroke_rows(strip, kWingWidth, tip, lower, widths[layer], colors[layer], 0);
        if (error != ESP_OK) return error;
    }
    return ESP_OK;
}

inline esp_err_t prepare_wing_palette(WingPalette &palette, uint16_t accent)
{
    if (palette.accent != accent) {
        const uint16_t cobalt = accent == ElectricBlue::icon ? ElectricBlue::rgb565(0x005dff) : accent;
        for (size_t shade = 0; shade < palette.shades.size(); ++shade) {
            const auto tint = ElectricBlue::tint(cobalt, static_cast<uint8_t>(shade));
            palette.shades[shade] = shade < 160 ? tint :
                CODY2D::blend_rgb565(accent, tint, static_cast<uint8_t>(2 * (shade - 160)));
        }
        CODY2D::Surface surface{palette.raster.data(), kWingWidth, kPanelSize - 2 * kWingWidth, kWingWidth,
            static_cast<uint32_t>(palette.raster.size()), CODY2D::Rgb565ByteOrder::Native};
        const auto error = paint_navigation_wing(surface, palette);
        if (error != ESP_OK) return error;
        palette.accent = accent;
    }
    return ESP_OK;
}

inline esp_err_t draw_navigation_wing(const NavigationButton &button, CODY2D::Surface strip,
    uint16_t row, uint16_t column, uint8_t opacity, const WingPalette &palette)
{
    if (!side_buttons_visible) return ESP_OK;
    const bool left = button.direction == NavigationDirection::Previous;
    const int edge = left ? 0 : kPanelSize - kWingWidth;
    const int x0 = std::max<int>(column, edge);
    const int x1 = std::min<int>(column + strip.width, edge + kWingWidth);
    const int y0 = std::max<int>(row, kWingWidth);
    const int y1 = std::min<int>(row + strip.height, kPanelSize - kWingWidth);
    if (x0 >= x1 || y0 >= y1 || !opacity) return ESP_OK;
    if (!button.enabled) opacity /= 2;
    for (int y = y0; y < y1; ++y) {
        const auto *raster = palette.raster.data() + (y - kWingWidth) * kWingWidth;
        auto *pixels = strip.pixels + (y - row) * strip.stride;
        for (int x = x0; x < x1; ++x) {
            const int wing_x = left ? x : kPanelSize - 1 - x;
            const auto ink = raster[wing_x];
            const auto coverage = kWingInnerCoverage[wing_x];
            if (ink == 0 || coverage == 0) continue;
            const auto alpha = static_cast<uint8_t>((coverage * opacity + 127U) / 255U);
            auto &pixel = pixels[x - column];
            pixel = CODY2D::rgb565_native_to_stored(alpha == 255 ? ink : CODY2D::blend_rgb565(ink,
                CODY2D::rgb565_stored_to_native(pixel, strip.byte_order), alpha), strip.byte_order);
        }
    }
    return ESP_OK;
}
#endif

// bounds: Full touch bounds enclosing the centered vertical capsule.
// strip: Valid RGB565 destination tile in its native byte order.
// first_row: Logical tile y origin.
// first_column: Logical tile x origin.
// top_color: Native mint value at the first row, shaded when disabled.
// bottom_color: Native ice blue value at the last row, shaded when disabled.
// opacity: Overall capsule visibility in 0..255.
// Exception: None. The caller validates the drawing surface and button bounds.
inline void paint_navigation_capsule(CODY2D::Rect bounds, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column, uint16_t top_color, uint16_t bottom_color, uint8_t opacity)
{
    // Keep the reference's 3:5 profile and an even width so the lateral pair mirrors pixel-for-pixel.
    const int width = 2 * ((bounds.height * 3 + 5) / 10);
    const int left = bounds.x + (bounds.width - width) / 2;
    const float radius = width / 2.f;
    const float center_x = bounds.x + bounds.width / 2.f;
    const float center_y = bounds.y + bounds.height / 2.f;
    const float half_segment = bounds.height / 2.f - radius;
    const float solid = (radius - .5f) * (radius - .5f);
    const float outer = (radius + .5f) * (radius + .5f);
    const int right = std::min<int>(left + width, first_column + strip.width);
    const int bottom = std::min<int>(bounds.y + bounds.height, first_row + strip.height);
    for (int y = std::max<int>(bounds.y, first_row); y < bottom; ++y) {
        const auto level = static_cast<uint8_t>((y - bounds.y) * 255 / (bounds.height - 1));
        const auto fill = CODY2D::blend_rgb565(bottom_color, top_color, level);
        const float dy = std::max(0.f, std::fabs(y + .5f - center_y) - half_segment);
        for (int x = std::max<int>(left, first_column); x < right; ++x) {
            const float dx = x + .5f - center_x;
            const float distance_squared = dx * dx + dy * dy;
            if (distance_squared >= outer) continue;
            const auto coverage = distance_squared <= solid ? opacity :
                static_cast<uint8_t>((radius + .5f - std::sqrt(distance_squared)) * opacity + .5f);
            auto &pixel = strip.pixels[(y - first_row) * strip.stride + x - first_column];
            if (coverage == 255) {
                pixel = CODY2D::rgb565_native_to_stored(fill, strip.byte_order);
            } else {
                const auto under = CODY2D::rgb565_stored_to_native(pixel, strip.byte_order);
                pixel = CODY2D::rgb565_native_to_stored(CODY2D::blend_rgb565(fill, under, coverage), strip.byte_order);
            }
        }
    }
}

// button: Logical geometry, glyph direction and admission shared by drawing and touch.
// strip: Caller-owned destination tile, including the lateral region.
// first_row: Logical tile y origin.
// first_column: Logical tile x origin.
// opacity: Current visibility across the navigation fade.
// background: Native RGB565 scene color.
// Exception: Returns the first invalid geometry, surface or stroke drawing error.
inline esp_err_t draw_navigation_button(const NavigationButton &button, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column, uint8_t opacity, uint16_t background, uint16_t accent = 0)
{
    if (button.wing && !side_buttons_visible) return ESP_OK;
    const auto &bounds = button.bounds;
    if (opacity == 0 || first_row >= bounds.y + bounds.height || first_row + strip.height <= bounds.y ||
        first_column >= bounds.x + bounds.width || first_column + strip.width <= bounds.x) {
        return ESP_OK;
    }
    if (bounds.width < bounds.height || bounds.height < 24 || bounds.x + bounds.width > 466 ||
        bounds.y + bounds.height > 466) return ESP_ERR_INVALID_SIZE;
    esp_err_t error = CODY2D::validate_surface(strip);
    if (error != ESP_OK) return error;
    const uint8_t brightness = button.enabled ? 255 : 128;
    const auto top = accent ? UI::ElectricBlue::action_fill(accent) : Theme::navigation_button_fill_top;
    const auto bottom = accent ? UI::ElectricBlue::tint(accent, 121) : Theme::navigation_button_fill_bottom;
    paint_navigation_capsule(bounds, strip, first_row, first_column,
        CODY2D::fade_rgb565_to_black(top, brightness),
        CODY2D::fade_rgb565_to_black(bottom, brightness), opacity);

    const float center_x = bounds.x + bounds.width / 2.f;
    const float center_y = bounds.y + bounds.height / 2.f;
    const float mirror = button.direction == NavigationDirection::Previous ? 1.f : -1.f;
    const float shoulder = 5.5f * mirror;
    const float tip = -6.5f * mirror;
    const float height = bounds.height * .20f;
    const CODY2D::Vec2 points[] = {{center_x + shoulder, center_y - height},
        {center_x + tip, center_y}, {center_x + shoulder, center_y + height}};
    const uint16_t ink = CODY2D::blend_rgb565(
        CODY2D::fade_rgb565_to_black(accent ? UI::ElectricBlue::ink : Theme::navigation_button_ink, brightness),
        background, opacity);
    for (uint16_t index = 0; error == ESP_OK && index < 2; ++index) {
        error = CODY2D::stroke_rows(strip, first_row, points[index], points[index + 1U], 4.f, ink, first_column);
    }
    return error;
}

} // namespace CODY::UI
