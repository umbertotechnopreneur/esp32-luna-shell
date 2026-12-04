#pragma once

#include "CODY2D_controls.hpp"
#include "CODY2D_paths.hpp"
#include "CODY_damage.hpp"
#include "CODY_theme_generated.hpp"

#include <algorithm>
#include <cmath>

namespace CODY::UI {

inline constexpr CODY2D::Rect kBackBounds{10, 203, 60, 60};
inline constexpr CODY2D::Rect kForwardBounds{396, 203, 60, 60};
enum class NavigationDirection : uint8_t { Previous, Next };

struct NavigationButton {
    CODY2D::Rect bounds; // The full touch target also bounds the narrower painted capsule.
    NavigationDirection direction;
    bool enabled = true;
    uint16_t corner_radius = 0; // Zero uses the capsule's half-height radius.

    // point: Logical acquired contact in the display orientation.
    // Exception: None. Disabled navigation does not admit touch.
    bool contains(CODY2D::Point point) const
    {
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
    return {direction == NavigationDirection::Previous ? kBackBounds : kForwardBounds, direction, enabled};
}

// direction: Side of the existing circular lateral navigation slot.
// Exception: None. The damage rectangle covers the complete control.
inline constexpr DamageRect lateral_navigation_bounds(NavigationDirection direction)
{
    const auto bounds = lateral_navigation_button(direction).bounds;
    return {bounds.x, bounds.y, static_cast<uint16_t>(bounds.x + bounds.width),
        static_cast<uint16_t>(bounds.y + bounds.height)};
}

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
    uint16_t first_row, uint16_t first_column, uint8_t opacity, uint16_t background)
{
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
    paint_navigation_capsule(bounds, strip, first_row, first_column,
        CODY2D::fade_rgb565_to_black(Theme::navigation_button_fill_top, brightness),
        CODY2D::fade_rgb565_to_black(Theme::navigation_button_fill_bottom, brightness), opacity);

    const float center_x = bounds.x + bounds.width / 2.f;
    const float center_y = bounds.y + bounds.height / 2.f;
    const float mirror = button.direction == NavigationDirection::Previous ? 1.f : -1.f;
    const float shoulder = 5.5f * mirror;
    const float tip = -6.5f * mirror;
    const float height = bounds.height * .20f;
    const CODY2D::Vec2 points[] = {{center_x + shoulder, center_y - height},
        {center_x + tip, center_y}, {center_x + shoulder, center_y + height}};
    const uint16_t ink = CODY2D::blend_rgb565(
        CODY2D::fade_rgb565_to_black(Theme::navigation_button_ink, brightness), background, opacity);
    for (uint16_t index = 0; error == ESP_OK && index < 2; ++index) {
        error = CODY2D::stroke_rows(strip, first_row, points[index], points[index + 1U], 4.f, ink, first_column);
    }
    return error;
}

} // namespace CODY::UI
