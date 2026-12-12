/* VBWR B
 *
 * Project: ESP32 Luna Shell
 * Repository: https://github.com/umbertotechnopreneur/esp32-luna-shell
 * Creator: Umberto Giacobbi | https://umbertogiacobbi.biz
 *
 * VibeWare: Human intent, AI execution, and plenty of tokens
 * Manifesto: https://umbertogiacobbi.biz/vibeware/manifesto
 *
 * Modified with AI: OpenAI Codex; added VibeWare branding on 2026-10-10.
 * Human guidance: Umberto Giacobbi; requested VibeWare branding.
 *
 * Copyright (c) 2026 Umberto Giacobbi
 *
 * VBWR E */

#include "CODY_status_overlay.hpp"
#include "CODY_theme_generated.hpp"
#include "CODY_pixel_glyphs.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "esp_log.h"
#include "sdkconfig.h"

namespace CODY {
namespace {

constexpr char kTag[] = "CODY_status";
constexpr uint16_t kPanelSize = 466;
using pixel_glyphs::find_glyph;
using pixel_glyphs::kGlyphColumns;
using pixel_glyphs::kGlyphRows;
using pixel_glyphs::MonoGlyph;
constexpr uint16_t kCharacterAdvance = 6;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
constexpr bool kShowPcStatus = false;
#else
constexpr bool kShowPcStatus = true;
#endif
// Center the active group below the arcs. The damage bounds cover both layouts.
constexpr uint16_t kBatteryLeft = 171;
constexpr uint16_t kBatteryTop = 40;
constexpr uint16_t kBatteryLabelLeft = 205;
constexpr uint16_t kBatteryLabelTop = 42;
constexpr uint16_t kWifiLeft = kShowPcStatus ? 221 : 264;
constexpr uint16_t kWifiTop = 39;
constexpr uint16_t kWifiWidth = 24;
constexpr uint16_t kWifiHeight = 20;
constexpr uint8_t kBatteryExtraWidth = kShowPcStatus ? 0 : 3;
constexpr uint16_t kCodexLeft = 267;
constexpr uint16_t kCodexTop = 38;
constexpr uint16_t kLinkMarkLeft = kCodexLeft + 18;
constexpr uint16_t kLinkMarkTop = kCodexTop + 15;
constexpr uint16_t kReady = Theme::chrome_status_ready;
constexpr uint16_t kWarning = Theme::chrome_status_warning;
constexpr uint16_t kMissing = Theme::chrome_status_missing;
constexpr uint16_t kFault = Theme::chrome_status_fault;
constexpr uint16_t kMuted = Theme::chrome_status_muted;
constexpr uint16_t kActive = Theme::chrome_status_active;
constexpr uint16_t kChargeMark = Theme::text_bright;

// Compact icon rows are compile-time constants, so ESP-IDF keeps the glyphs in flash rodata.
struct IconGlyph {
    uint8_t width;
    uint8_t height;
    uint32_t rows[20];
};

constexpr auto kBatteryGlyph = [] {
    IconGlyph glyph{28, 18, {
        0x07FFFFC, 0x0FFFFFE, 0x1800003, 0x1800003, 0x1800003, 0x1800003, 0xF800003, 0xF800003,
        0xF800003, 0xF800003, 0xF800003, 0xF800003, 0x1800003, 0x1800003, 0x1800003, 0x1800003,
        0x0FFFFFE, 0x07FFFFC,
    }};
    constexpr uint8_t insert_at = 12;
    constexpr uint32_t left_mask = (1UL << insert_at) - 1U;
    constexpr uint32_t extra_mask = ((1UL << kBatteryExtraWidth) - 1U) << insert_at;
    glyph.width += kBatteryExtraWidth;
    for (auto &row : glyph.rows) {
        const uint32_t extension = row & (1UL << insert_at) ? extra_mask : 0;
        row = (row & left_mask) | extension | ((row & ~left_mask) << kBatteryExtraWidth);
    }
    return glyph;
}();

constexpr IconGlyph kChargeGlyph = {
    11, 14, {
        0x1C0, 0x1E0, 0x070, 0x07C, 0x07C, 0x03E, 0x7FF, 0x3FF,
        0x1F0, 0x07C, 0x03C, 0x03C, 0x01C, 0x00C,
    },
};

// The open outline with a dash denotes unknown strength. Other masks show one to three measured bars.
constexpr IconGlyph kWifiGlyphs[] = {
    {
        24, 20, {
            0x07FFE0, 0x3FFFFC, 0x78001E, 0x78001E, 0xE00007, 0x000000, 0x000000, 0x07FFE0,
            0x1E0078, 0x38001C, 0x38001C, 0x000000, 0x000000, 0x000000, 0x000000, 0x000000,
            0x00FC00, 0x00FC00, 0x00FC00, 0x000000,
        },
    },
    {
        24, 20, {
            0x000000, 0x000000, 0x000000, 0x000000, 0x000000, 0x000000, 0x000000, 0x000000,
            0x000000, 0x000000, 0x000000, 0x007E00, 0x01C380, 0x0300C0, 0x000000, 0x003C00,
            0x007E00, 0x007E00, 0x007E00, 0x003C00,
        },
    },
    {
        24, 20, {
            0x000000, 0x000000, 0x000000, 0x000000, 0x000000, 0x000000, 0x07FFE0, 0x1E0078,
            0x38001C, 0x000000, 0x000000, 0x007E00, 0x01C380, 0x0300C0, 0x000000, 0x003C00,
            0x007E00, 0x007E00, 0x007E00, 0x003C00,
        },
    },
    {
        24, 20, {
            0x07FFE0, 0x3FFFFC, 0x78001E, 0x78001E, 0xE00007, 0x000000, 0x07FFE0, 0x1E0078,
            0x38001C, 0x000000, 0x000000, 0x007E00, 0x01C380, 0x0300C0, 0x000000, 0x003C00,
            0x007E00, 0x007E00, 0x007E00, 0x003C00,
        },
    },
};

using WifiCoverage = std::array<std::array<uint8_t, kWifiWidth>, kWifiHeight>;

constexpr WifiCoverage wifi_coverage(uint8_t bars, bool disconnected = false)
{
    WifiCoverage mask{};
    constexpr unsigned samples_per_axis = 4;
    constexpr unsigned sample_count = samples_per_axis * samples_per_axis;
    for (uint16_t y = 0; y < kWifiHeight; ++y) {
        for (uint16_t x = 0; x < kWifiWidth; ++x) {
            unsigned covered = 0;
            for (unsigned sy = 0; sy < samples_per_axis; ++sy) {
                for (unsigned sx = 0; sx < samples_per_axis; ++sx) {
                    const float dx = x + (sx + 0.5f) / samples_per_axis - 12.0f;
                    const float dy = y + (sy + 0.5f) / samples_per_axis - 17.0f;
                    const float distance_squared = dx * dx + dy * dy;
                    const bool arc_sector = dy < 0 && dx * dx <= dy * dy;
                    const bool outer = (bars == 0 || bars == 3) &&
                        distance_squared >= 14.9f * 14.9f && distance_squared <= 16.9f * 16.9f;
                    const bool middle = (bars == 0 || bars >= 2) &&
                        distance_squared >= 9.5f * 9.5f && distance_squared <= 11.4f * 11.4f;
                    const bool inner = bars != 0 &&
                        distance_squared >= 4.7f * 4.7f && distance_squared <= 6.6f * 6.6f;
                    const float dash_x = dx - std::clamp(dx, -1.8f, 1.8f);
                    const bool mark = bars == 0 ? dash_x * dash_x + dy * dy <= 1.1f * 1.1f :
                        distance_squared <= 2.5f * 2.5f;
                    const float slash = dx + dy + 8.0f;
                    // Count the union so overlapping parts get the same coverage as the arcs.
                    covered += (arc_sector && (outer || middle || inner)) || mark ||
                        (disconnected && slash * slash <= 1.7f);
                }
            }
            mask[y][x] = static_cast<uint8_t>((covered * 255U + sample_count / 2U) / sample_count);
        }
    }
    return mask;
}

constexpr WifiCoverage kWifiCoverage[]{wifi_coverage(0), wifi_coverage(1), wifi_coverage(2), wifi_coverage(3),
    wifi_coverage(3, true)};

// A cloud encloses the terminal prompt. Its open lower corner leaves clear space for the link mark.
constexpr IconGlyph kCodexGlyph = {
    26, 19, {
        0x000F800, 0x003FE00, 0x0070700, 0x00E0380, 0x01C01C0, 0x03C01F8, 0x0F800FC, 0x1C0000E,
        0x38000C7, 0x3000183, 0x3000303, 0x3000603, 0x3000303, 0x3800187, 0x1C1F8CE, 0x001F81C,
        0x0000078, 0x003FFF0, 0x003FFC0,
    },
};

constexpr IconGlyph kConnectedMark = {
    10, 8, {
        0x300, 0x380, 0x1C0, 0x0E3, 0x077, 0x03E, 0x01C, 0x008,
    },
};

constexpr IconGlyph kDisconnectedMark = {
    10, 8, {
        0x000, 0x000, 0x000, 0x1FE, 0x1FE, 0x0FC, 0x000, 0x000,
    },
};

static_assert(kBatteryLeft >= kStatusOverlayBounds.left &&
    kCodexTop == kStatusOverlayBounds.top &&
    kLinkMarkTop + kConnectedMark.height == kStatusOverlayBounds.bottom &&
    kLinkMarkLeft + kConnectedMark.width == kStatusOverlayBounds.right);
static_assert(!kShowPcStatus || kWifiLeft - (kBatteryLeft + kBatteryGlyph.width) ==
              kCodexLeft - (kWifiLeft + kWifiGlyphs[3].width));
static_assert(kShowPcStatus || (kBatteryLeft + kBatteryGlyph.width < kBatteryLabelLeft &&
    kBatteryLabelLeft + (4 * kCharacterAdvance - 1) * 2 <= kWifiLeft &&
    kWifiLeft + kWifiWidth <= kStatusOverlayBounds.right && kWifiTop + kWifiHeight <= kStatusOverlayBounds.bottom));
static_assert((233 - kBatteryLeft) * (233 - kBatteryLeft) +
              (233 - kCodexTop) * (233 - kCodexTop) < 212 * 212,
              "Leave a gap inside both perimeter arcs at the outermost icon corner");

// component: Canonical health fields whose semantic color is requested.
StatusTone component_tone(const LUNASHELL::ComponentSnapshot &component)
{
    if (component.data_stale) {
        return StatusTone::Warning;
    }
    switch (component.health) {
    case LUNASHELL::DeviceHealth::Ready:
        if (component.last_error != ESP_OK) {
            return StatusTone::Fault;
        }
        return component.data_valid ? StatusTone::Ready : StatusTone::Warning;
    case LUNASHELL::DeviceHealth::Degraded:
        return StatusTone::Warning;
    case LUNASHELL::DeviceHealth::Missing:
        return StatusTone::Missing;
    case LUNASHELL::DeviceHealth::Unknown:
        if (component.last_attempt_at_us == 0 && component.last_success_at_us == 0 &&
            component.last_error == ESP_ERR_INVALID_STATE && !component.data_valid) {
            return StatusTone::Muted;
        }
        return component.last_error == ESP_OK ? StatusTone::Warning : StatusTone::Fault;
    }
    return StatusTone::Fault;
}

// tone: Typed semantic role shared with the Luna palette.
uint16_t tone_color(StatusTone tone)
{
    switch (tone) {
    case StatusTone::Ready:
        return kReady;
    case StatusTone::Warning:
        return kWarning;
    case StatusTone::Missing:
        return kMissing;
    case StatusTone::Fault:
        return kFault;
    case StatusTone::Muted:
        return kMuted;
    case StatusTone::Active:
        return kActive;
    }
    return kFault;
}


// strip: Validated compact RGB565 target.
// first_row: Logical y origin of the compact target.
// first_column: Logical x origin of the compact target.
// canvas_x: Logical display x coordinate to clip.
// canvas_y: Logical display y coordinate to clip.
// stored_color: Color already encoded for the target byte order.
void put_pixel(CODY2D::Surface strip, uint16_t first_row, uint16_t first_column,
               int canvas_x, int canvas_y, uint16_t stored_color)
{
    if (canvas_x < first_column || canvas_x >= first_column + strip.width ||
        canvas_y < first_row || canvas_y >= first_row + strip.height) {
        return;
    }
    strip.pixels[(canvas_y - first_row) * strip.stride + canvas_x - first_column] = stored_color;
}

// glyph: Immutable row-mask icon stored in flash rodata.
// left: Logical x coordinate of the icon's left edge.
// top: Logical y coordinate of the icon's top edge.
// strip: Validated compact RGB565 target.
// first_row: Logical y origin of the compact target.
// first_column: Logical x origin of the compact target.
// stored_color: Color already encoded for the target byte order.
void draw_icon_glyph(const IconGlyph &glyph, int left, int top,
                     CODY2D::Surface strip, uint16_t first_row,
                     uint16_t first_column, uint16_t stored_color)
{
    for (uint8_t row = 0; row < glyph.height; ++row) {
        if (top + row < first_row || top + row >= first_row + strip.height) continue;
        const uint32_t row_mask = glyph.rows[row];
        for (uint8_t column = 0; column < glyph.width; ++column) {
            if ((row_mask & (1UL << column)) != 0) {
                put_pixel(strip, first_row, first_column,
                          left + column, top + row, stored_color);
            }
        }
    }
}

// text: Bounded null-terminated status text.
// left: Logical x coordinate of the first glyph.
// top: Logical y coordinate of the first glyph row.
// scale: One for metadata or two for the current HH:MM clock.
// strip: Validated compact RGB565 target.
// first_row: Logical y origin of the compact target.
// first_column: Logical x origin of the compact target.
// stored_color: Color already encoded for the target byte order.
// Exception: Returns an unsupported-glyph or invalid-size error.
esp_err_t draw_text(const char *text, int left, int top, uint8_t scale, CODY2D::Surface strip,
                    uint16_t first_row, uint16_t first_column, uint16_t stored_color)
{
    const size_t length = std::strlen(text);
    if (length == 0 || length > 31 || scale < 1 || scale > 2) {
        ESP_LOGE(kTag, "Status text length rejected: %u (%s)",
                 static_cast<unsigned>(length), esp_err_to_name(ESP_ERR_INVALID_SIZE));
        return ESP_ERR_INVALID_SIZE;
    }
    const int right = left + static_cast<int>((length * kCharacterAdvance - 1) * scale) - 1;
    const int bottom = top + kGlyphRows * scale - 1;
    const int farthest_x = std::max(std::abs(left - 233), std::abs(right - 233));
    const int farthest_y = std::max(std::abs(top - 233), std::abs(bottom - 233));
    if (farthest_x * farthest_x + farthest_y * farthest_y >= 233 * 233) {
        ESP_LOGE(kTag, "Status text exceeds circular layout: x=%d y=%d scale=%u (%s)",
                 left, top, static_cast<unsigned>(scale), esp_err_to_name(ESP_ERR_INVALID_SIZE));
        return ESP_ERR_INVALID_SIZE;
    }
    for (size_t index = 0; index < length; ++index) {
        const MonoGlyph *glyph = find_glyph(text[index]);
        if (glyph == nullptr) {
            ESP_LOGE(kTag, "Status glyph rejected: ASCII=%u (%s)",
                     static_cast<unsigned>(static_cast<uint8_t>(text[index])),
                     esp_err_to_name(ESP_ERR_NOT_SUPPORTED));
            return ESP_ERR_NOT_SUPPORTED;
        }
        for (uint16_t column = 0; column < kGlyphColumns; ++column) {
            for (uint16_t row = 0; row < kGlyphRows; ++row) {
                const int glyph_top = top + row * scale;
                if (glyph_top + scale <= first_row || glyph_top >= first_row + strip.height) continue;
                if ((glyph->columns[column] & (1U << row)) != 0) {
                    for (uint8_t dy = 0; dy < scale; ++dy) {
                        for (uint8_t dx = 0; dx < scale; ++dx) {
                            put_pixel(strip, first_row, first_column,
                                left + static_cast<int>((index * kCharacterAdvance + column) * scale) + dx,
                                top + row * scale + dy, stored_color);
                        }
                    }
                }
            }
        }
    }
    return ESP_OK;
}

// overlay: Prepared battery level, validity and charging state.
// strip: Validated compact RGB565 target.
// first_row: Logical y origin of the compact target.
// first_column: Logical x origin of the compact target.
// stored_color: Semantic battery color encoded for the target byte order.
// charge_color: Charging bolt color encoded for the target byte order.
void draw_battery(const StatusOverlay &overlay, CODY2D::Surface strip,
                  uint16_t first_row, uint16_t first_column,
                  uint16_t stored_color, uint16_t charge_color)
{
    draw_icon_glyph(
        kBatteryGlyph, kBatteryLeft, kBatteryTop,
        strip, first_row, first_column, stored_color
    );
    if (overlay.battery_present && overlay.battery_percent_valid) {
        constexpr int interior_width = 17 + kBatteryExtraWidth;
        const int fill_width =
            (overlay.battery_percent * interior_width + 99) / 100;
        for (int y = 4; y <= 13; ++y) {
            for (int x = 0; x < fill_width; ++x) {
                put_pixel(strip, first_row, first_column, kBatteryLeft + 4 + x,
                          kBatteryTop + y, stored_color);
            }
        }
    }
    if (overlay.battery_charging) {
        draw_icon_glyph(
            kChargeGlyph, kBatteryLeft + 7 + kBatteryExtraWidth / 2, kBatteryTop + 2,
            strip, first_row, first_column, charge_color
        );
    }
}

// bars: Zero selects unavailable/offline artwork; one through three are measured levels.
// disconnected: A confirmed lost connection crosses all three arcs.
// strip: Validated compact RGB565 target.
// first_row: Logical y origin of the compact target.
// first_column: Logical x origin of the compact target.
// stored_color: Semantic Wi-Fi color encoded for the target byte order.
void draw_wifi(uint8_t bars, bool disconnected, CODY2D::Surface strip, uint16_t first_row,
               uint16_t first_column, uint16_t stored_color)
{
    const uint8_t visible_bars = disconnected ? 3 : std::min<uint8_t>(bars, 3);
    if constexpr (!kShowPcStatus) {
        const auto &coverage = kWifiCoverage[disconnected ? 4 : visible_bars];
        const int left = std::max<int>(kWifiLeft, first_column);
        const int right = std::min<int>(kWifiLeft + kWifiWidth, first_column + strip.width);
        const int top = std::max<int>(kWifiTop, first_row);
        const int bottom = std::min<int>(kWifiTop + kWifiHeight, first_row + strip.height);
        const auto color = CODY2D::rgb565_stored_to_native(stored_color, strip.byte_order);
        for (int y = top; y < bottom; ++y) {
            auto *row = strip.pixels + (y - first_row) * strip.stride;
            for (int x = left; x < right; ++x) {
                const auto alpha = coverage[y - kWifiTop][x - kWifiLeft];
                if (alpha == 0) continue;
                auto &pixel = row[x - first_column];
                const auto background = CODY2D::rgb565_stored_to_native(pixel, strip.byte_order);
                pixel = CODY2D::rgb565_native_to_stored(CODY2D::blend_rgb565(color, background, alpha), strip.byte_order);
            }
        }
        return;
    }
    draw_icon_glyph(
        kWifiGlyphs[visible_bars], kWifiLeft, kWifiTop,
        strip, first_row, first_column, stored_color
    );
    if (disconnected) {
        for (int y = 0; y < kWifiGlyphs[3].height; ++y) {
            const int x = kWifiGlyphs[3].width - 3 - y;
            put_pixel(strip, first_row, first_column, kWifiLeft + x, kWifiTop + y, stored_color);
            put_pixel(strip, first_row, first_column, kWifiLeft + x - 1, kWifiTop + y, stored_color);
        }
    }
}

}  // namespace

esp_err_t prepare_status_caption(const char *text, uint16_t color, StatusCaption &caption)
{
    if (text == nullptr) return ESP_ERR_INVALID_ARG;
    StatusCaption next{};
    size_t length = 0;
    while (length < next.text.size() && text[length] != '\0') {
        if (find_glyph(text[length]) == nullptr) return ESP_ERR_NOT_SUPPORTED;
        ++length;
    }
    if (length == 0 || length == next.text.size()) return ESP_ERR_INVALID_SIZE;
    std::memcpy(next.text.data(), text, length + 1);
    next.color = color;
    next.valid = true;
    caption = next;
    return ESP_OK;
}

esp_err_t draw_status_caption_rows(const StatusCaption &caption, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column)
{
    if (!caption.valid) return ESP_ERR_INVALID_STATE;
    const esp_err_t surface_error = CODY2D::validate_surface(strip);
    if (surface_error != ESP_OK) return surface_error;
    if (first_column + strip.width > kPanelSize || first_row + strip.height > kPanelSize) {
        return ESP_ERR_INVALID_SIZE;
    }
    size_t length = 0;
    while (length < caption.text.size() && caption.text[length] != '\0') ++length;
    if (length == 0 || length == caption.text.size()) return ESP_ERR_INVALID_SIZE;
    const int width = static_cast<int>(length * kCharacterAdvance - 1);
    return draw_text(caption.text.data(), (kPanelSize - width) / 2, kStatusCaptionBounds.top, 1,
        strip, first_row, first_column, CODY2D::rgb565_native_to_stored(caption.color, strip.byte_order));
}

// No parameters: return the complete half-open footprint shared by damage planning.
DamageRect status_overlay_damage_bounds()
{
    return kStatusOverlayBounds;
}

// observation: Current battery and Wi-Fi hardware snapshots.
// overlay: Receives the complete icon presentation.
// codex_connected: Fresh PC-link and Codex application presence from the device model.
// Returns ESP_OK after projecting the observed state.
esp_err_t prepare_status_overlay(const LUNASHELL::HardwareStatus &observation,
                                 StatusOverlay &overlay, bool codex_connected)
{
    StatusOverlay next;
    const auto &battery = observation.battery;
    next.battery_tone = component_tone(battery);
    if (!battery.data_stale && battery.health == LUNASHELL::DeviceHealth::Ready &&
        battery.last_error == ESP_OK && battery.data_valid) {
        next.battery_present = battery.battery_present;
        if (!battery.battery_present) {
            next.battery_tone = StatusTone::Muted;
        } else if (battery.level_percent_valid && battery.level_percent >= 0 && battery.level_percent <= 100) {
            next.battery_percent_valid = true;
            next.battery_percent = static_cast<uint8_t>(battery.level_percent);
            if constexpr (!kShowPcStatus)
                std::snprintf(next.battery_label.data(), next.battery_label.size(), "%u%%",
                    static_cast<unsigned>(next.battery_percent));
            next.battery_tone = battery.level_percent <= 15 ? StatusTone::Fault :
                battery.level_percent <= 50 ? StatusTone::Warning : StatusTone::Ready;
        } else {
            next.battery_tone = StatusTone::Fault;
        }
        next.battery_charging = battery.battery_present && battery.usb_present &&
            std::strcmp(battery.power_state, "charging") == 0;
        if (next.battery_charging) next.battery_tone = StatusTone::Active;
    } else if (battery.health == LUNASHELL::DeviceHealth::Missing && !battery.data_stale) {
        next.battery_tone = StatusTone::Muted;
    }

    const auto &wifi = observation.wifi;
    next.wifi_tone = component_tone(wifi);
    if (wifi.connection_state_valid && !wifi.data_stale && wifi.last_attempt_at_us > 0 &&
        (!wifi.connected || !wifi.ip_acquired)) {
        next.wifi_tone = StatusTone::Missing;
    } else if (wifi.health == LUNASHELL::DeviceHealth::Ready && wifi.last_error == ESP_OK &&
        wifi.data_valid && !wifi.data_stale) {
        if (!wifi.connected || !wifi.ip_acquired) {
            next.wifi_tone = StatusTone::Missing;
        } else if (wifi.rssi_valid && wifi.rssi_error == ESP_OK && wifi.rssi < 0) {
            next.wifi_tone = wifi.rssi <= -80 ? StatusTone::Warning : StatusTone::Ready;
            next.wifi_bars = wifi_signal_bars(wifi.rssi);
        } else {
            // An associated link without a fresh measurement has unknown strength.
            next.wifi_tone = wifi.rssi_error == ESP_OK || wifi.rssi_error == ESP_ERR_TIMEOUT
                ? StatusTone::Warning : StatusTone::Fault;
        }
    } else if (wifi.health == LUNASHELL::DeviceHealth::Missing) {
        next.wifi_tone = StatusTone::Missing;
    }

    // A known local outage supersedes a PC lease that has not yet expired.
    next.codex_connected = codex_connected && next.wifi_tone != StatusTone::Missing;
    overlay = next;
    return ESP_OK;
}

// left: Previously completed presentation.
// right: Current prepared presentation.
bool status_overlay_equal(const StatusOverlay &left, const StatusOverlay &right)
{
    return left.codex_connected == right.codex_connected &&
        left.battery_tone == right.battery_tone &&
        left.wifi_tone == right.wifi_tone &&
        left.battery_percent == right.battery_percent &&
        left.wifi_bars == right.wifi_bars &&
        left.battery_percent_valid == right.battery_percent_valid &&
        left.battery_present == right.battery_present &&
        left.battery_charging == right.battery_charging;
}

namespace {

// overlay: Prepared battery level and observed Wi-Fi and Codex connection states.
// strip: Validated RGB565 target for the complete row or one of its compact tiles.
// first_row: Logical y origin of the target.
// first_column: Logical x origin of the target.
// Returns ESP_OK after writing the opaque artwork in display byte order.
esp_err_t draw_opaque_status_rows(const StatusOverlay &overlay,
    CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    const uint16_t battery_color = CODY2D::rgb565_native_to_stored(
        tone_color(overlay.battery_tone), strip.byte_order);
    const uint16_t wifi_color = CODY2D::rgb565_native_to_stored(
        tone_color(overlay.wifi_tone), strip.byte_order);
    const uint16_t charge_color = CODY2D::rgb565_native_to_stored(
        kChargeMark, strip.byte_order);

    draw_battery(overlay, strip, first_row, first_column, battery_color, charge_color);
    if constexpr (kShowPcStatus) {
        const uint16_t codex_ink = overlay.codex_connected ? Theme::primary_muted : kMuted;
        draw_icon_glyph(kCodexGlyph, kCodexLeft, kCodexTop, strip, first_row, first_column,
                        CODY2D::rgb565_native_to_stored(codex_ink, strip.byte_order));
        draw_icon_glyph(overlay.codex_connected ? kConnectedMark : kDisconnectedMark,
                        kLinkMarkLeft, kLinkMarkTop, strip, first_row, first_column,
                        CODY2D::rgb565_native_to_stored(overlay.codex_connected ? kReady : kMuted, strip.byte_order));
    }
    draw_wifi(overlay.wifi_bars, overlay.wifi_tone == StatusTone::Missing, strip, first_row, first_column, wifi_color);
    if constexpr (!kShowPcStatus) {
        if (overlay.battery_percent_valid)
            return draw_text(overlay.battery_label.data(), kBatteryLabelLeft, kBatteryLabelTop, 2,
                strip, first_row, first_column, battery_color);
    }
    return ESP_OK;
}

} // namespace

// overlay: Prepared immutable text and semantic icon state.
// opacity: Shared touch-chrome fade from transparent zero to opaque 255.
// background_rgb565: Authored background supplied by the common chrome draw interface.
// strip: Compact RGB565 destination containing the actual underlying scene.
// first_row: Logical row represented by the strip's first pixel row.
// first_column: Logical column represented by the strip's first pixel.
// Exception: Returns the real surface, geometry or glyph error.
esp_err_t draw_status_overlay_rows(const StatusOverlay &overlay, uint8_t opacity,
                                   uint16_t /*background_rgb565*/, CODY2D::Surface strip,
                                   uint16_t first_row, uint16_t first_column)
{
    const esp_err_t surface_error = CODY2D::validate_surface(strip);
    if (surface_error != ESP_OK) return surface_error;
    if (first_column + strip.width > kPanelSize || first_row + strip.height > kPanelSize) {
        ESP_LOGE(kTag, "Status strip rejected: column=%u width=%u row=%u height=%u (%s)",
                 first_column, strip.width, first_row, strip.height,
                 esp_err_to_name(ESP_ERR_INVALID_SIZE));
        return ESP_ERR_INVALID_SIZE;
    }
    if (opacity == 0) return ESP_OK;
    if (opacity == 255) {
        return draw_opaque_status_rows(overlay, strip, first_row, first_column);
    }

    // Compose the complete opaque row once over the saved scene. This avoids
    // blending overlapping strokes twice (for example the charging bolt).
    std::array<uint16_t, kPanelSize> scene_row{};
    const uint16_t top = std::max<uint16_t>(first_row, kStatusOverlayBounds.top);
    const uint16_t bottom = std::min<uint16_t>(first_row + strip.height, kStatusOverlayBounds.bottom);
    for (uint16_t y = top; y < bottom; ++y) {
        uint16_t *const pixels = strip.pixels + (y - first_row) * strip.stride;
        std::copy_n(pixels, strip.width, scene_row.begin());
        CODY2D::Surface row{pixels, strip.width, 1, strip.width, strip.width, strip.byte_order};
        const esp_err_t result = draw_opaque_status_rows(overlay, row, y, first_column);
        for (uint16_t x = 0; x < strip.width; ++x) {
            if (pixels[x] != scene_row[x]) {
                const uint16_t foreground = CODY2D::rgb565_stored_to_native(pixels[x], strip.byte_order);
                const uint16_t background = CODY2D::rgb565_stored_to_native(scene_row[x], strip.byte_order);
                pixels[x] = CODY2D::rgb565_native_to_stored(
                    CODY2D::blend_rgb565(foreground, background, opacity), strip.byte_order);
            }
        }
        if (result != ESP_OK) return result;
    }
    return ESP_OK;
}

}  // namespace CODY
