#pragma once

#include <algorithm>
#include <cstring>

#include "CODY2D.hpp"
#include "CODY_theme_generated.hpp"
#include "esp_log.h"

namespace CODY::QrPanel {

inline constexpr uint16_t kMaxSide = 77; // QR version 15.
inline constexpr uint16_t kByteCount = (kMaxSide * kMaxSide + 7U) / 8U;
inline constexpr uint16_t kQuietModules = 4;

struct Modules {
    uint8_t bits[kByteCount]{};
    uint16_t side = 0;
};
// qr: Compact immutable module map from the encoder.
// bounds: Route-owned square viewport; quiet zones and integer modules stay intact.
// strip: Already clipped caller-owned content tile.
// first_row: Logical y origin of the tile.
// first_column: Logical x origin of the tile.
// trim_padding: Draw the integral grid and quiet zone without extra panel padding.
// Exception: Rejects unsupported QR geometry before grid arithmetic or pixel writes.
inline esp_err_t draw_rows(const Modules &qr, CODY2D::Rect bounds, CODY2D::Surface strip,
                       uint16_t first_row, uint16_t first_column, bool trim_padding = false)
{
    if (qr.side == 0) {
        return ESP_OK;
    }
    if (qr.side < 21 || qr.side > kMaxSide || (qr.side - 21U) % 4U != 0 ||
        bounds.width != bounds.height || bounds.x + bounds.width > 466 || bounds.y + bounds.height > 466) {
        ESP_LOGE("CODY_qr_panel", "QR module extent rejected: side=%u (%s)", qr.side, esp_err_to_name(ESP_ERR_INVALID_SIZE));
        return ESP_ERR_INVALID_SIZE;
    }
    const uint16_t grid_side = qr.side + 2U * kQuietModules;
    const uint16_t scale = bounds.width / grid_side;
    if (scale == 0) {
        ESP_LOGE("CODY_qr_panel", "QR viewport cannot fit side=%u (%s)", qr.side, esp_err_to_name(ESP_ERR_INVALID_SIZE));
        return ESP_ERR_INVALID_SIZE;
    }
    uint16_t inset = (bounds.width - grid_side * scale) / 2U;
    if (trim_padding) {
        bounds.x += inset;
        bounds.y += inset;
        bounds.width = bounds.height = grid_side * scale;
        inset = 0;
    }
    const uint16_t top = std::max(first_row, bounds.y);
    const uint16_t bottom = std::min<uint16_t>(first_row + strip.height, bounds.y + bounds.height);
    const uint16_t left = std::max(first_column, bounds.x);
    const uint16_t right = std::min<uint16_t>(first_column + strip.width, bounds.x + bounds.width);
    if (left >= right) return ESP_OK;
    for (uint16_t row = top; row < bottom; ++row) {
        // Rows within one QR module are identical, including the quiet area.
        if (row > top && row >= bounds.y + inset && (row - bounds.y - inset) % scale != 0) {
            auto *output = strip.pixels + (row - first_row) * strip.stride + (left - first_column);
            std::memcpy(output, output - strip.stride, (right - left) * sizeof(*output));
            continue;
        }
        for (uint16_t column = left; column < right; ++column) {
            const int module_x = (static_cast<int>(column) - bounds.x - inset) / scale - kQuietModules;
            const int module_y = (static_cast<int>(row) - bounds.y - inset) / scale - kQuietModules;
            const bool inside = column >= bounds.x + inset && row >= bounds.y + inset &&
                module_x >= 0 && module_y >= 0 && module_x < qr.side && module_y < qr.side;
            const uint32_t bit = inside ? module_y * qr.side + module_x : 0;
            const bool dark = inside && (qr.bits[bit / 8U] & (1U << (bit % 8U))) != 0;
            strip.pixels[(row - first_row) * strip.stride + column - first_column] =
                CODY2D::rgb565_native_to_stored(dark ? Theme::qr_dark : Theme::qr_light, strip.byte_order);
        }
    }
    return ESP_OK;
}

} // namespace CODY::QrPanel
