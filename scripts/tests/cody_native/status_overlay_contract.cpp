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
#include "LUNASHELL_clock.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

namespace LUNASHELL {

// clock: Explicit host fixture; mirrors the time owner's current-observation gate.
// This test links the real formatter/raster, not the hardware time service.
bool clock_observation_current(const ClockSnapshot &clock)
{
    return clock.preferences_valid && clock.health == DeviceHealth::Ready &&
        clock.last_error == ESP_OK && clock.data_valid && !clock.data_stale &&
        clock.last_success_at_us > 0;
}

} // namespace LUNASHELL

namespace {

int failures = 0;
constexpr uint16_t kCanvas = 466;

// condition: Observable contract of the real status formatter or raster.
// message: Specific failed behavior retained by the native runner.
void require(bool condition, const char *message)
{
    if (!condition) {
        std::fprintf(stderr, "Status overlay failure: %s\n", message);
        ++failures;
    }
}

// component: Host fixture explicitly marked as a current measured observation.
void current(LUNASHELL::ComponentSnapshot &component)
{
    component.health = LUNASHELL::DeviceHealth::Ready;
    component.last_error = ESP_OK;
    component.data_valid = true;
    component.data_stale = false;
    component.last_success_at_us = 1000000;
}

// No parameters: return synthetic input confined to this hardware-free executable.
LUNASHELL::DeviceStatusObservation measured_observation()
{
    LUNASHELL::DeviceStatusObservation observation;
    current(observation.clock);
    observation.clock.preferences_valid = true;
    observation.clock.local_year = 2026;
    observation.clock.local_month = 10;
    observation.clock.local_day = 5;
    observation.clock.local_weekday = 1;
    observation.clock.local_minute = 9 * 60 + 7;
    observation.clock.local_second = 3;
    current(observation.battery);
    observation.battery.battery_present = true;
    observation.battery.level_percent_valid = true;
    observation.battery.level_percent = 100;
    current(observation.wifi);
    observation.wifi.started = true;
    observation.wifi.credentials_configured = true;
    observation.wifi.connected = true;
    observation.wifi.ip_acquired = true;
    observation.wifi.rssi = -51;
    observation.wifi.connection_state_valid = true;
    observation.wifi.rssi_valid = true;
    observation.wifi.rssi_error = ESP_OK;
    observation.wifi.rssi_sampled_at_us = 1000000;
    current(observation.ble);
    observation.ble.connected = true;
    return observation;
}

// overlay: Real formatted text and status masks whose complete footprint is checked.
// background: Authored black or white scene background.
// opacity: Shared chrome opacity to exercise without changing geometry.
// Exception: Host vector allocation may throw std::bad_alloc.
std::vector<uint16_t> render(const CODY::StatusOverlay &overlay, uint16_t background, uint8_t opacity)
{
    std::vector<uint16_t> pixels(kCanvas * kCanvas, background);
    CODY2D::Surface surface{pixels.data(), kCanvas, kCanvas, kCanvas,
        static_cast<uint32_t>(pixels.size())};
    require(CODY::draw_status_overlay_rows(overlay, opacity, background, surface, 0, 0) == ESP_OK,
        "prepared overlay renders without an error");
    const auto damage = CODY::status_overlay_damage_bounds();
    bool painted = false;
    for (int y = 0; y < kCanvas; ++y) {
        for (int x = 0; x < kCanvas; ++x) {
            if (pixels[y * kCanvas + x] == background) {
                continue;
            }
            painted = true;
            require(x >= damage.left && x < damage.right && y >= damage.top && y < damage.bottom,
                "every painted status pixel belongs to its shared damage footprint");
            const int dx = x - 233;
            const int dy = y - 233;
            require(dx * dx + dy * dy < 233 * 233,
                "every painted status pixel stays inside the physical circle");
        }
    }
    require(painted == (opacity != 0), "chrome opacity zero suppresses all status pixels");
    return pixels;
}

// overlay: Valid presentation drawn across narrow compact tiles.
// reference: Complete-frame raster from the same opacity and background.
// Exception: Host vector allocation may throw std::bad_alloc.
void compact_tile_parity(const CODY::StatusOverlay &overlay, const std::vector<uint16_t> &reference)
{
    constexpr uint16_t guard = 0x1357;
    for (uint16_t top = 0; top < CODY::kStatusOverlayBounds.bottom; top += 9) {
        for (uint16_t left = 0; left < kCanvas; left += 43) {
            const uint16_t width = std::min<uint16_t>(43, kCanvas - left);
            const uint16_t stride = width + 2;
            constexpr uint16_t height = 9;
            std::vector<uint16_t> pixels(stride * (height + 2), guard);
            for (uint16_t y = 1; y <= height; ++y) {
                std::fill_n(pixels.data() + y * stride + 1, width, 0);
            }
            CODY2D::Surface tile{pixels.data() + stride + 1, width, height, stride,
                static_cast<uint32_t>(pixels.size() - stride - 1)};
            require(CODY::draw_status_overlay_rows(overlay, 128, 0, tile, top, left) == ESP_OK,
                "status compact tile renders successfully");
            for (uint16_t y = 0; y < height + 2; ++y) {
                for (uint16_t x = 0; x < stride; ++x) {
                    const bool interior = y > 0 && y <= height && x > 0 && x <= width;
                    const uint16_t expected = interior
                        ? reference[(top + y - 1) * kCanvas + left + x - 1] : guard;
                    require(pixels[y * stride + x] == expected,
                        "compact status tiles match full raster and preserve all sentinel padding");
                }
            }
        }
    }
}

} // namespace

// No parameters: exercise only the portable native status formatter and raster.
// Exception: Host raster allocations may throw std::bad_alloc.
int check_status_overlay_contract()
{
    failures = 0;
    CODY::StatusCaption startup_caption{};
    require(CODY::prepare_status_caption(CODY::kSettingsRetryCaption, 0, startup_caption) == ESP_OK,
        "settings retry caption uses supported glyphs and fits");
    require(CODY::prepare_status_caption(CODY::kBootSoundSettingsCaption, 0, startup_caption) == ESP_OK,
        "boot sound settings caption uses supported glyphs and fits");
    auto observation = measured_observation();
    CODY::StatusOverlay overlay;
    require(CODY::prepare_status_overlay(observation, overlay, true) == ESP_OK,
        "current status formatting succeeds");
    const auto pixels = render(overlay, 0, 255);
    std::vector<std::pair<int, int>> icon_spans;
    for (int x = 0; x < kCanvas; ++x) {
        for (int y = CODY::kStatusOverlayBounds.top; y < CODY::kStatusOverlayBounds.bottom; ++y) {
            if (pixels[y * kCanvas + x] == 0) continue;
            if (icon_spans.empty() || icon_spans.back().second != x) icon_spans.emplace_back(x, x);
            icon_spans.back().second = x + 1;
            break;
        }
    }
    require(icon_spans == std::vector<std::pair<int, int>>{{171, 199}, {221, 245}, {267, 295}},
        "battery, Wi-Fi and Codex center on the round display with equal spaces");
    auto bluetooth_changed = observation;
    bluetooth_changed.ble = {};
    CODY::StatusOverlay without_bluetooth;
    require(CODY::prepare_status_overlay(bluetooth_changed, without_bluetooth, true) == ESP_OK &&
        CODY::status_overlay_equal(overlay, without_bluetooth) && pixels == render(without_bluetooth, 0, 255),
        "a Bluetooth-only change leaves the toolbar presentation and pixels identical");
    CODY::StatusOverlay disconnected;
    require(CODY::prepare_status_overlay(observation, disconnected, false) == ESP_OK &&
        !CODY::status_overlay_equal(overlay, disconnected) && render(overlay, 0, 255) != render(disconnected, 0, 255),
        "Codex disconnect changes the terminal badge independently of Wi-Fi");
    require(overlay.wifi_bars == 3 && overlay.wifi_tone == CODY::StatusTone::Ready,
        "strong measured RSSI renders three arcs");
    auto signal = observation;
    CODY::StatusOverlay medium_signal;
    signal.wifi.rssi = -65;
    require(CODY::prepare_status_overlay(signal, medium_signal, true) == ESP_OK && medium_signal.wifi_bars == 2 &&
        !CODY::status_overlay_equal(overlay, medium_signal), "medium RSSI changes the retired status presentation");
    CODY::StatusOverlay weak_signal;
    signal.wifi.rssi = -85;
    require(CODY::prepare_status_overlay(signal, weak_signal, true) == ESP_OK && weak_signal.wifi_bars == 1 &&
        weak_signal.wifi_tone == CODY::StatusTone::Warning, "weak RSSI renders one warning arc");
    CODY::StatusOverlay offline;
    signal.wifi.connected = false;
    signal.wifi.ip_acquired = false;
    signal.wifi.last_error = ESP_FAIL;
    signal.wifi.data_valid = false;
    signal.wifi.last_attempt_at_us = 1000000;
    require(CODY::prepare_status_overlay(signal, offline, true) == ESP_OK && offline.wifi_bars == 0 &&
        offline.wifi_tone == CODY::StatusTone::Missing, "confirmed offline remains red despite reconnect error");
    render(offline, 0, 255);
    compact_tile_parity(offline, render(offline, 0, 128));
    signal.wifi.last_attempt_at_us = 0;
    CODY::StatusOverlay unobserved_offline;
    require(CODY::prepare_status_overlay(signal, unobserved_offline, true) == ESP_OK &&
        unobserved_offline.wifi_bars == 0 && unobserved_offline.wifi_tone == CODY::StatusTone::Fault,
        "an offline state without an observed attempt retains its error tone");
    signal.wifi.last_attempt_at_us = 1000000;
    signal.wifi.data_stale = true;
    CODY::StatusOverlay stale_offline;
    require(CODY::prepare_status_overlay(signal, stale_offline, true) == ESP_OK &&
        stale_offline.wifi_bars == 0 && stale_offline.wifi_tone == CODY::StatusTone::Warning,
        "stale offline evidence keeps its stale tone");
    signal = observation;
    signal.wifi.rssi_valid = false;
    CODY::StatusOverlay unknown_signal;
    require(CODY::prepare_status_overlay(signal, unknown_signal, true) == ESP_OK && unknown_signal.wifi_bars == 0,
        "missing signal measurement never fabricates full bars");
    require(render(overlay, 0, 255) != render(medium_signal, 0, 255) &&
        render(medium_signal, 0, 255) != render(weak_signal, 0, 255),
        "three measured levels have distinct actual rasters");
    observation.clock.local_second = 59;
    CODY::StatusOverlay second_changed;
    require(CODY::prepare_status_overlay(observation, second_changed, true) == ESP_OK &&
        CODY::status_overlay_equal(overlay, second_changed),
        "seconds alone do not redraw the visible clock");
    observation.clock.local_minute += 1;
    CODY::StatusOverlay minute_changed;
    require(CODY::prepare_status_overlay(observation, minute_changed, true) == ESP_OK &&
        CODY::status_overlay_equal(overlay, minute_changed),
        "calendar changes do not invalidate the icon-only status row");

    render(overlay, 0xFFFF, 255);
    render(overlay, 0, 0);
    compact_tile_parity(overlay, render(overlay, 0, 128));

    observation.battery.battery_present = false;
    CODY::StatusOverlay absent;
    require(CODY::prepare_status_overlay(observation, absent, true) == ESP_OK &&
        !absent.battery_percent_valid &&
        absent.battery_tone == CODY::StatusTone::Muted,
        "absent battery stays gray and never presents a numeric percentage");
    render(absent, 0, 255);

    observation = measured_observation();
    observation.battery.usb_present = true;
    std::strcpy(observation.battery.power_state, "charging");
    CODY::StatusOverlay charging;
    require(CODY::prepare_status_overlay(observation, charging, true) == ESP_OK &&
        charging.battery_charging && charging.battery_tone == CODY::StatusTone::Active,
        "charging retains the cyan semantic battery and independent white bolt");
    render(charging, 0, 255);

    observation.clock.data_stale = true;
    observation.battery.data_stale = true;
    observation.wifi.data_stale = true;
    observation.ble.data_stale = true;
    CODY::StatusOverlay stale;
    require(CODY::prepare_status_overlay(observation, stale, true) == ESP_OK &&
        stale.battery_tone == CODY::StatusTone::Warning &&
        !stale.battery_percent_valid && stale.wifi_tone == CODY::StatusTone::Warning &&
        stale.wifi_bars == 0,
        "stale samples do not produce a current charge level or signal");
    render(stale, 0, 255);

    observation = {};
    CODY::StatusOverlay unavailable;
    require(CODY::prepare_status_overlay(observation, unavailable, true) == ESP_OK &&
        !unavailable.battery_percent_valid && unavailable.wifi_bars == 0,
        "missing hardware has no fabricated battery or signal level");
    render(unavailable, 0, 255);
    return failures;
}
