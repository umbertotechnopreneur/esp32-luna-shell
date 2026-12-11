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

#pragma once

#include <array>
#include <cstdint>

#include "CODY2D.hpp"
#include "CODY_damage.hpp"
#include "LUNASHELL_device_snapshot.hpp"

namespace CODY {

// Native status chrome reserves these logical half-open bounds on firmware and Studio.
inline constexpr DamageRect kStatusOverlayBounds{171, 38, 295, 61};
// Compact connection/saved caption directly beneath the shared status bar.
inline constexpr DamageRect kStatusCaptionBounds{80, 65, 386, 72};
inline constexpr char kSettingsRetryCaption[] = "Settings not saved: retrying";
inline constexpr char kBootSoundSettingsCaption[] = "Boot sound settings not saved";

// rssi: Signal in dBm from the active connection or a measured network scan result.
// Returns zero for an unavailable reading, otherwise one to three signal bars.
constexpr uint8_t wifi_signal_bars(int8_t rssi)
{
    if (rssi >= 0) return 0;
    if (rssi >= -60) return 3;
    if (rssi >= -72) return 2;
    return 1;
}

struct StatusCaption {
    std::array<char, 32> text{};
    uint16_t color = 0;
    bool valid = false;
};

// Copies and validates the bounded text and its native RGB565 color.
esp_err_t prepare_status_caption(const char *text, uint16_t color, StatusCaption &caption);
// Draws the prepared caption into a clipped display tile.
esp_err_t draw_status_caption_rows(const StatusCaption &caption, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column);

enum class StatusTone : uint8_t {
    Ready,
    Warning,
    Missing,
    Fault,
    Muted,
    Active,
};

// Prepared text and icon semantics contain no renderer or hardware ownership.
struct StatusOverlay {
    bool codex_connected = false;
    StatusTone battery_tone = StatusTone::Muted;
    StatusTone wifi_tone = StatusTone::Muted;
    uint8_t battery_percent = 0;
    std::array<char, 5> battery_label{};
    uint8_t wifi_bars = 0;
    bool battery_percent_valid = false;
    bool battery_present = false;
    bool battery_charging = false;
};

// No parameters: return the complete half-open footprint shared by damage planning.
DamageRect status_overlay_damage_bounds();

// observation: Canonical battery and Wi-Fi observations.
// overlay: Receives a complete truthful presentation only after bounded formatting.
// codex_connected: Current open Codex app on a ready paired PC link.
// Exception: Returns a formatting or snapshot-contract error without plausible fallback values.
esp_err_t prepare_status_overlay(
    const LUNASHELL::HardwareStatus &observation,
    StatusOverlay &overlay,
    bool codex_connected
);

// left: Previously completed presentation.
// right: Current prepared presentation.
bool status_overlay_equal(const StatusOverlay &left, const StatusOverlay &right);

// overlay: Prepared immutable text and semantic icon state.
// opacity: Shared touch-chrome fade from transparent zero to opaque 255.
// background_rgb565: Authored scene color beneath the informational chrome.
// strip: Compact RGB565 destination owned by the standalone renderer.
// first_row: Logical row represented by the strip's first pixel row.
// first_column: Logical column represented by the strip's first pixel.
// Exception: Returns the real surface, geometry or glyph error.
esp_err_t draw_status_overlay_rows(
    const StatusOverlay &overlay,
    uint8_t opacity,
    uint16_t background_rgb565,
    CODY2D::Surface strip,
    uint16_t first_row,
    uint16_t first_column = 0
);

}  // namespace CODY
