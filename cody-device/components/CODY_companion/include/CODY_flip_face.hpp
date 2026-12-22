#pragma once

#include "CODY2D_paths.hpp"
#include "CODY_cell_strip.hpp"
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

inline constexpr int kRollSteps = 100;
inline constexpr int kRollPhase = kRollSteps / 3;
inline constexpr uint16_t kFlipComplete = 1000;
inline constexpr uint16_t kHalfFlip = kFlipComplete / 2;
inline constexpr uint16_t kFoldInset = 4;
inline constexpr uint16_t kFoldTop = Theme::firmware_reset_countdown_foldtop;
inline constexpr uint16_t kFoldBottom = Theme::firmware_reset_countdown_foldbottom;
inline constexpr uint16_t kHinge = Theme::firmware_reset_countdown_hinge;

// bounds: Plate rectangle in logical coordinates.
// Exception: None. The native plate primitive requires width at least equal to height.
constexpr bool valid_plate(CODY2D::Rect bounds)
{
    return bounds.height >= 2 && bounds.width >= bounds.height &&
        bounds.x + bounds.width <= 466 && bounds.y + bounds.height <= 466;
}

// bounds: Complete plate area, including its rounded edges.
// Exception: None. The nonzero aperture is checked by the rolling control before drawing.
inline CODY2D::Rect rolling_aperture(CODY2D::Rect bounds)
{
    return {static_cast<uint16_t>(bounds.x + 5), static_cast<uint16_t>(bounds.y + 6),
        static_cast<uint16_t>(bounds.width - 10), static_cast<uint16_t>(bounds.height - 12)};
}

// face: Authored plate, including any opacity adjustment by the current animation.
// strip: Borrowed native destination.
// row: Logical top of the destination tile.
// column: Logical left of the destination tile.
// hinge_visible: Whether the complete plate and its mechanical pins are visible.
// draw_glyphs: Draws each glyph inside the clipped aperture.
// Exception: Preserves the first native geometry, plate, glyph or hinge failure.
template<typename DrawGlyphs>
esp_err_t draw_roller(const CODY2D::CapsuleControl &face, CODY2D::Surface strip,
    uint16_t row, uint16_t column, bool hinge_visible, DrawGlyphs draw_glyphs)
{
    const auto bounds = face.bounds;
    if (!valid_plate(bounds) || bounds.width <= 10 || bounds.height <= 12) return ESP_ERR_INVALID_SIZE;
    auto error = CODY2D::draw_capsule_rows(face, strip, row, column);
    if (error != ESP_OK) return error;
    const auto aperture = rolling_aperture(bounds);
    const auto tile = UI::clip_tile(aperture, strip, row, column);
    if (tile.strip.width != 0) error = draw_glyphs(aperture, tile);
    if (error == ESP_OK && hinge_visible) error = draw_hinge(bounds, strip, row, column);
    return error;
}

// progress: Complete roll progress, from zero to kRollSteps.
// begin: Full roll step at which this phase starts.
// end: Full roll step after which this phase has finished.
// Exception: None. The supplied phase has positive length.
inline int roll_phase(int progress, int begin, int end)
{
    return std::clamp((progress - begin) * kRollSteps / (end - begin), 0, kRollSteps);
}

// current: Character prepared relative to the plate origin, or null if retiring.
// previous: Previous character relative to the same origin, or null if entering.
// progress: Shared calendar roll progress, zero outside the transition.
// bounds: Logical bounds of this character plate for the current frame.
// strip: Borrowed display tile.
// row: Logical top of the original tile.
// column: Logical left of the original tile.
// Exception: Preserves the first failed plate, caption or hinge operation.
inline esp_err_t draw_rolling_character(const CODY2D::TextLine *current, const CODY2D::TextLine *previous,
    int progress, CODY2D::Rect bounds, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    if (bounds.y + bounds.height <= row || bounds.y >= row + strip.height ||
        bounds.x + bounds.width <= column || bounds.x >= column + strip.width) return ESP_OK;
    int opacity = kRollSteps;
    if (current == nullptr) {
        progress = roll_phase(progress, 0, kRollPhase);
        opacity = kRollSteps - progress;
    } else if (previous == nullptr && progress != 0) {
        progress = roll_phase(progress, kRollSteps - kRollPhase, kRollSteps);
        opacity = progress;
    }
    if (opacity == 0) return ESP_OK;
    auto face = plate(bounds);
    if (opacity < kRollSteps) {
        constexpr auto canvas = UI::ElectricBlue::canvas;
        const auto alpha = static_cast<uint8_t>(opacity * 255 / kRollSteps);
        face.top_color = CODY2D::blend_rgb565(face.top_color, canvas, alpha);
        face.bottom_color = CODY2D::blend_rgb565(face.bottom_color, canvas, alpha);
        face.border_color = CODY2D::blend_rgb565(face.border_color, canvas, alpha);
        face.border_bottom_color = CODY2D::blend_rgb565(face.border_bottom_color, canvas, alpha);
    }
    return draw_roller(face, strip, row, column, opacity == kRollSteps,
        [&](CODY2D::Rect aperture, const UI::ClippedTile &clipped) {
            const auto draw_glyph = [&](const CODY2D::TextLine &line, int offset) {
                auto positioned = line;
                positioned.origin.x += bounds.x;
                positioned.origin.y += bounds.y + offset;
                return CODY2D::draw_text_rows(positioned, positioned.text.length, clipped.strip, clipped.row,
                    clipped.column);
            };
            const bool rolling = progress != 0 && (current == nullptr || previous == nullptr ||
                current->text.characters != previous->text.characters);
            const int shift = progress * aperture.height / kRollSteps;
            auto error = rolling && previous != nullptr ? draw_glyph(*previous, -shift) : ESP_OK;
            if (error == ESP_OK && current != nullptr)
                error = draw_glyph(*current, rolling ? aperture.height - shift : 0);
            return error;
        });
}

// caption: Prepositioned glyphs for the settled flap.
// bounds: Admitted slot of the complete face.
// strip: Borrowed native display tile.
// first_row: Logical top of the tile.
// first_column: Logical left of the tile.
// Exception: Returns the original face, digit or hinge draw error.
inline esp_err_t draw_settled(const CODY2D::TextLine &caption, CODY2D::Rect bounds, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column)
{
    if (!caption.valid) return ESP_OK;
    if (!valid_plate(bounds)) return ESP_ERR_INVALID_SIZE;
    if (first_row >= bounds.y + bounds.height || first_row + strip.height <= bounds.y ||
        first_column >= bounds.x + bounds.width || first_column + strip.width <= bounds.x) return ESP_OK;
    auto face = plate(bounds);
    face.caption = caption;
    const auto error = CODY2D::draw_capsule_rows(face, strip, first_row, first_column);
    return error == ESP_OK ? draw_hinge(bounds, strip, first_row, first_column) : error;
}

// line: Immutable prepared digit text.
// strip: Valid borrowed display tile.
// first_row: Logical y of the tile.
// first_column: Logical x of the tile.
// top: Inclusive logical y of the selected stationary half.
// bottom: Exclusive logical y of the selected stationary half.
// Exception: Returns the original native text draw error.
inline esp_err_t draw_digit_half(const CODY2D::TextLine &line, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column, uint16_t top, uint16_t bottom)
{
    const auto half = UI::clip_tile({first_column, top, strip.width, static_cast<uint16_t>(bottom - top)},
        strip, first_row, first_column);
    if (half.strip.height == 0) return ESP_OK;
    return CODY2D::draw_text_rows(line, line.text.length, half.strip, half.row, half.column);
}

// half_height: Pixel height of the unprojected half-card.
// phase: Half-phase progress from the flat face at zero to the hinge at 500.
inline uint16_t folded_height(uint16_t phase, uint16_t half_height)
{
    // Samples of cos(angle) for an even rotation from 0 to 90 degrees.
    constexpr uint16_t projection[]{1000, 988, 951, 891, 809, 707, 588, 454, 309, 156, 0};
    if (phase >= kHalfFlip) { return 0; }
    constexpr unsigned sample_step = kHalfFlip / 10U;
    const unsigned sample = phase / sample_step;
    const unsigned fraction = phase % sample_step;
    const unsigned scale = (projection[sample] * (sample_step - fraction) +
        projection[sample + 1U] * fraction) / sample_step;
    return static_cast<uint16_t>(half_height * scale / 1000U);
}

// line: Old upper or new lower prepared digit text.
// face: Logical bounds of the unchanged rounded tile under the flap.
// strip: Valid borrowed display tile, reused row-by-row without a scratch framebuffer.
// first_row: Logical y of the tile.
// first_column: Logical x of the tile.
// height: Apparent height of the folding half-card.
// upper: True for the old top folding toward the hinge.
// Exception: Returns original fill and glyph raster errors.
inline esp_err_t draw_fold(const CODY2D::TextLine &line, CODY2D::Rect face, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column, uint16_t height, bool upper)
{
    if (height == 0) { return ESP_OK; }
    const uint16_t half_height = face.height / 2U;
    const uint16_t hinge = static_cast<uint16_t>(face.y + half_height);
    const uint16_t fold_top = upper ? static_cast<uint16_t>(hinge - height) : hinge;
    const uint16_t source_top = upper ? face.y : hinge;
    const auto x = static_cast<uint16_t>(face.x + kFoldInset);
    const auto width = static_cast<uint16_t>(face.width - 2U * kFoldInset);
    esp_err_t error = UI::fill_rows(strip, first_row, first_column, {x, fold_top, width, height},
        upper ? kFoldTop : kFoldBottom);
    const uint16_t top = std::max(first_row, fold_top);
    const uint16_t bottom = std::min<uint16_t>(first_row + strip.height, fold_top + height);
    for (uint16_t y = top; error == ESP_OK && y < bottom; ++y) {
        const auto row = UI::clip_tile({first_column, y, strip.width, 1}, strip, first_row, first_column);
        // Use the existing glyph raster with a one-row destination and the source y
        // projected around the hinge. The two are independent of display rotation.
        const auto source_y = static_cast<uint16_t>(source_top + (y - fold_top) * half_height / height);
        error = CODY2D::draw_text_rows(line, line.text.length, row.strip, source_y, first_column);
    }
    return error;
}

// tile: Prepared plate whose bounds define both halves.
// value: Current prepared glyph or digit group.
// previous: Prior glyph or group, invalid for a settled tile.
// progress: Owner's full 200-ms animation projection in thousandths.
// strip: Valid borrowed display tile.
// first_row: Logical y of the tile.
// first_column: Logical x of the tile.
// Exception: Returns the original native face, flap or digit raster error.
inline esp_err_t draw_flap(const CODY2D::CapsuleControl &tile, const CODY2D::TextLine &value,
    const CODY2D::TextLine &previous, uint16_t progress,
    CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    const auto face = tile.bounds;
    if (!valid_plate(face) || progress > kFlipComplete ||
        (previous.valid && face.width <= 2U * kFoldInset)) return ESP_ERR_INVALID_SIZE;
    if (first_row >= face.y + face.height || first_row + strip.height <= face.y ||
        first_column >= face.x + face.width || first_column + strip.width <= face.x) {
        return ESP_OK;
    }
    esp_err_t error = CODY2D::draw_capsule_rows(tile, strip, first_row, first_column);
    if (error != ESP_OK) { return error; }
    const uint16_t half_height = face.height / 2U;
    const uint16_t hinge = static_cast<uint16_t>(face.y + half_height);
    if (previous.valid) {
        error = draw_digit_half(value, strip, first_row, first_column, face.y, hinge);
        if (error != ESP_OK) { return error; }
        error = draw_digit_half(previous, strip, first_row, first_column, hinge,
            static_cast<uint16_t>(face.y + face.height));
        if (error != ESP_OK) { return error; }
        const bool folding_top = progress < kHalfFlip;
        const uint16_t height = folded_height(folding_top ? progress : kFlipComplete - progress, half_height);
        error = draw_fold(folding_top ? previous : value, face, strip, first_row, first_column, height, folding_top);
    } else {
        error = CODY2D::draw_text_rows(value, value.text.length, strip, first_row, first_column);
    }
    if (error != ESP_OK) { return error; }
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    return draw_hinge(face, strip, first_row, first_column);
#else
    error = UI::fill_rows(strip, first_row, first_column,
        {static_cast<uint16_t>(face.x + 1U), static_cast<uint16_t>(hinge - 1U),
         static_cast<uint16_t>(face.width - 2U), 2}, 0);
    if (error != ESP_OK) { return error; }
    const uint16_t pin_top = static_cast<uint16_t>(hinge - 5U);
    error = UI::fill_rows(strip, first_row, first_column,
        {static_cast<uint16_t>(face.x + 1U), pin_top, 3, 10}, kHinge);
    if (error != ESP_OK) { return error; }
    return UI::fill_rows(strip, first_row, first_column,
        {static_cast<uint16_t>(face.x + face.width - 4U), pin_top, 3, 10}, kHinge);
#endif
}

} // namespace CODY::FlipFace
