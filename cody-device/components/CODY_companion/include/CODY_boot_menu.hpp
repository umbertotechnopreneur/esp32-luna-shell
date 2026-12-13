#pragma once

#include <algorithm>
#include <array>
#include <cstring>
#include "sdkconfig.h"

#include "CODY_flat_menu.hpp"
#include "CODY_boot_icons.hpp"
#include "CODY_screen_content.hpp"
#include "CODY_screen_resources.hpp"
#include "CODY_typography.hpp"

namespace CODY {

enum class BootMenuAction : uint8_t { None, Settings, Events, Counters, About, Codex, Wifi };
enum class BootMeterLabel : uint8_t { Counters, Mascot, Meter, Clock };
inline constexpr size_t kBootMenuActionCount = static_cast<size_t>(BootMenuAction::Wifi);
inline constexpr BootIcon kBootIcons[]{BootIcon::Settings, BootIcon::Events, BootIcon::Counters,
    BootIcon::About, BootIcon::Codex, BootIcon::Wifi};

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
inline constexpr uint16_t kBootIconSize = 44;
inline constexpr uint16_t kBootTileHeight = 64;
inline constexpr uint16_t kBootIconCenterY = 36;
inline constexpr CODY2D::Rect kModeRow{74, 200, 318, 97};
inline constexpr uint16_t kModeTileWidth = 248;
inline constexpr uint16_t kModeIconCenterX = 42;
static_assert(kBootIconSize <= kBootTileHeight && kModeIconCenterX >= kBootIconSize / 2);

struct BootMenuTheme {
    uint16_t accent = 0;
    // Only the four round icon wells and the mode selector need cached pixels.
    std::array<uint16_t, (4 * kBootTileHeight + kModeTileWidth) * kBootTileHeight> tiles{};
};

// index: Stable action slot, including the hidden Companion-only Events slot.
// Exception: None. Skip Events both when baking and when compositing the theme.
constexpr uint16_t boot_tile_width(size_t index)
{
    return kBootIcons[index] == BootIcon::Events ? 0 :
        kBootIcons[index] == BootIcon::Counters ? kModeTileWidth : kBootTileHeight;
}

// index: Stable action slot.
// Exception: None. Offsets are measured in RGB565 pixels.
constexpr size_t boot_tile_offset(size_t index)
{
    size_t offset = 0;
    for (size_t i = 0; i < index; ++i) offset += boot_tile_width(i) * kBootTileHeight;
    return offset;
}
static_assert(boot_tile_offset(kBootMenuActionCount) == (4 * kBootTileHeight + kModeTileWidth) * kBootTileHeight);

// icon: Existing command glyph.
// bounds: Square inset in the cached face, sized to kBootIconSize.
// color: Theme-adjusted stroke.
// tile: Display-owned native RGB565 face.
// Exception: Returns the original supersampled glyph raster error.
inline esp_err_t rasterize_boot_tile_icon(BootIcon icon, CODY2D::Rect bounds, uint16_t color, CODY2D::Surface tile)
{
    constexpr uint16_t samples_per_axis = 4;
    constexpr uint16_t sample_count = samples_per_axis * samples_per_axis;
    constexpr uint16_t sample_width = kBootIconSize * samples_per_axis;
    constexpr CODY2D::Rect sample_bounds{0, 0, sample_width, sample_width};
    std::array<uint16_t, sample_width * samples_per_axis> samples;
    const CODY2D::Surface sample_rows{samples.data(), sample_width, samples_per_axis, sample_width,
        static_cast<uint32_t>(samples.size()), CODY2D::Rgb565ByteOrder::Native};

    // Rasterize one output row at a time. Shared stroke samples count once at joins.
    for (uint16_t y = 0; y < kBootIconSize; ++y) {
        samples.fill(0);
        const auto error = draw_standalone_boot_icon(icon, sample_bounds, UINT16_MAX, sample_rows,
            y * samples_per_axis, 0, samples_per_axis);
        if (error != ESP_OK) return error;
        auto *tile_row = tile.pixels + (bounds.y + y) * tile.stride + bounds.x;
        for (uint16_t x = 0; x < kBootIconSize; ++x) {
            const auto *first = samples.data() + x * samples_per_axis;
            unsigned covered = 0;
            for (uint16_t sy = 0; sy < samples_per_axis; ++sy) {
                for (uint16_t sx = 0; sx < samples_per_axis; ++sx) {
                    covered += first[sy * sample_width + sx] != 0;
                }
            }
            if (covered != 0) {
                const auto opacity = static_cast<uint8_t>((covered * 255U + sample_count / 2U) / sample_count);
                tile_row[x] = CODY2D::blend_rgb565(color, tile_row[x], opacity);
            }
        }
    }
    return ESP_OK;
}

// theme: Display-owned Standalone menu pixels.
// accent: Current interface accent.
// Exception: Returns the first face or icon raster failure.
inline esp_err_t prepare_boot_theme(BootMenuTheme &theme, uint16_t accent)
{
    if (theme.accent == accent) return ESP_OK;
    namespace Colors = UI::ElectricBlue;
    constexpr uint16_t action_colors[] = {
        Colors::rgb565(0x548dff), // Settings
        0, // No Standalone inbox.
        Colors::rgb565(0xba91ff), // Mode
        Colors::rgb565(0x5ed5e7), // About
        Colors::rgb565(0xff80b2), // Pairing
        Colors::rgb565(0x51dfa0), // Wi-Fi
    };
    static_assert(std::size(action_colors) == kBootMenuActionCount);
    for (size_t index = 0; index < kBootMenuActionCount; ++index) {
        const auto width = boot_tile_width(index);
        if (!width) continue;
        const auto icon = kBootIcons[index];
        const bool mode = icon == BootIcon::Counters;
        const auto center = mode ? kModeIconCenterX : width / 2U;
        const CODY2D::Rect icon_bounds{static_cast<uint16_t>(center - kBootIconSize / 2U),
            (kBootTileHeight - kBootIconSize) / 2U, kBootIconSize, kBootIconSize};
        const auto color = CODY2D::blend_rgb565(action_colors[index], accent, 220);
        auto *tile = theme.tiles.data() + boot_tile_offset(index);
        const auto pixels = static_cast<uint32_t>(width) * kBootTileHeight;
        std::fill_n(tile, pixels, 0);
        CODY2D::CapsuleControl face{{0, 0, width, kBootTileHeight}};
        face.top_color = Colors::tint(color, mode ? 65 : 78);
        face.bottom_color = Colors::tint(color, mode ? 34 : 24);
        if (mode) {
            face.border_color = Colors::tint(color, 128);
            face.border_bottom_color = Colors::tint(color, 48);
        }
        const CODY2D::Surface surface{tile, width, kBootTileHeight, width, pixels, CODY2D::Rgb565ByteOrder::Native};
        auto error = CODY2D::draw_capsule_rows(face, surface, 0, 0);
        const auto stroke = CODY2D::blend_rgb565(Colors::ink, color, 36);
        if (error == ESP_OK) error = rasterize_boot_tile_icon(icon, icon_bounds, stroke, surface);
        if (error != ESP_OK) return error;
    }
    theme.accent = accent;
    return ESP_OK;
}

inline void blit_boot_tile(const uint16_t *source, CODY2D::Rect bounds, CODY2D::Surface strip,
    uint16_t row, uint16_t column, bool enabled)
{
    const int left = std::max<int>(bounds.x, column);
    const int right = std::min<int>(bounds.x + bounds.width, column + strip.width);
    const int top = std::max<int>(bounds.y, row);
    const int bottom = std::min<int>(bounds.y + bounds.height, row + strip.height);
    for (int y = top; y < bottom; ++y) {
        const auto *input = source + (y - bounds.y) * bounds.width;
        auto *output = strip.pixels + (y - row) * strip.stride;
        for (int x = left; x < right; ++x) {
            const auto pixel = input[x - bounds.x];
            if (pixel == 0) continue;
            auto &destination = output[x - column];
            const auto color = enabled ? pixel : CODY2D::blend_rgb565(pixel,
                CODY2D::rgb565_stored_to_native(destination, strip.byte_order), 135);
            destination = CODY2D::rgb565_native_to_stored(color, strip.byte_order);
        }
    }
}
#endif

// Display-owned controls retain their text buffers until the frame retires.
struct BootMenuView {
    std::array<CODY2D::CapsuleControl, kBootMenuActionCount> rows{};
    CODY2D::TextLine native_title{};
    char labels[kBootMenuActionCount][20]{};
    uint32_t revision = 1;
    bool events_available = false;
    bool routes_available = false;
    bool settings_available = false;
    bool wifi_available = false;
    bool prepared = false;
    BootMeterLabel meter_label = BootMeterLabel::Counters;
    uint16_t accent = 0;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    BootMenuTheme theme{};
#endif
    bool animation_phase = false;
    int8_t artwork_x = 0;
    int8_t artwork_y = 0;
};

// state: Immutable menu retained by the display owner.
// strip: Destination RGB565 tile.
// first_row: Tile y origin.
// first_column: Tile x origin.
// Exception: Returns the original menu raster error.
inline esp_err_t draw_boot_menu_rows(const void *state, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column)
{
    if (state == nullptr) return ESP_ERR_INVALID_ARG;
    const auto &view = *static_cast<const BootMenuView *>(state);
    const auto surface_error = CODY2D::validate_surface(strip);
    if (surface_error != ESP_OK) return surface_error;
    const bool standalone = view.meter_label != BootMeterLabel::Counters;
    if (standalone) {
        const auto error = CODY2D::draw_text_rows(view.native_title, view.native_title.text.length,
            strip, first_row, first_column);
        if (error != ESP_OK) return error;
    }
    // Quiet background stars move less than the foreground artwork; captions
    // and hit targets stay fixed. Coordinates remain within the menu content.
    constexpr CODY2D::Point stars[] = {{113, 120}, {351, 123}, {139, 184}, {325, 185},
        {100, 278}, {365, 281}, {132, 350}, {337, 348}, {231, 201}, {233, 297}};
    const auto star_color = CODY2D::rgb565_native_to_stored(0x2108, strip.byte_order);
    if (!standalone) for (const auto &star : stars) {
        const int x = star.x + view.artwork_x / 2;
        const int y = star.y + view.artwork_y / 2;
        if (x >= first_column && y >= first_row && x < first_column + strip.width && y < first_row + strip.height)
            strip.pixels[(y - first_row) * strip.stride + (x - first_column)] = star_color;
    }
    const auto count = standalone ? kBootMenuActionCount : kBootMenuActionCount - 1U;
    return FlatMenu::draw_custom(count, true, [&](size_t index) {
        const auto &row = view.rows[index];
        esp_err_t error = ESP_OK;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (standalone) {
            const auto width = boot_tile_width(index);
            if (!width) return ESP_OK;
            const CODY2D::Rect tile{static_cast<uint16_t>(row.bounds.x + (row.bounds.width - width) / 2U),
                static_cast<uint16_t>(row.icon_center.y - kBootTileHeight / 2U), width, kBootTileHeight};
            blit_boot_tile(view.theme.tiles.data() + boot_tile_offset(index), tile, strip, first_row, first_column, row.enabled);
        } else
#endif
        {
            constexpr uint16_t icon_size = 64;
            const auto offset_y = std::clamp<int16_t>(view.artwork_y, -3, 3);
            const int16_t drift = view.artwork_x + (((index + (view.animation_phase ? 1U : 0U)) % 2U == 0U) ? 1 : -1);
            const CODY2D::Rect bounds{static_cast<uint16_t>(row.icon_center.x - icon_size / 2 + drift),
                static_cast<uint16_t>(row.icon_center.y - icon_size / 2 + offset_y), icon_size, icon_size};
            error = draw_boot_icon_rows(kBootIcons[index], bounds, row.enabled, strip, first_row, first_column);
        }
        if (error == ESP_OK && row.caption.valid)
            error = CODY2D::draw_text_rows(row.caption, row.caption.text.length, strip, first_row, first_column);
        return error;
    });
}

// view: Display-owned row and text storage.
// font: Existing immutable body font.
// events_available: Current authenticated inbox is available.
// routes_available: The existing route owner admits a section change.
// settings_available: The settings owner admits its route.
// content: Receives the borrowed menu scene contract.
// meter_label: Selects the Companion counter entry or displays the current Standalone mode.
// wifi_available: The Standalone Wi-Fi flow can open safely from the menu.
// accent: Current theme tint for the cached Standalone artwork.
// Exception: Returns the original caption or title preparation failure.
inline esp_err_t prepare_boot_menu(BootMenuView &view, const CODY2D::MonoFont &font,
    bool events_available, bool routes_available, bool settings_available, SceneContent &content,
    BootMeterLabel meter_label = BootMeterLabel::Counters, bool wifi_available = false, uint16_t accent = 0)
{
    if (!view.prepared || view.events_available != events_available || view.routes_available != routes_available ||
        view.settings_available != settings_available || view.meter_label != meter_label ||
        view.wifi_available != wifi_available || view.accent != accent) {
        const bool standalone = meter_label != BootMeterLabel::Counters;
        if (standalone) {
            const auto error = UI::prepare_text(Typography::system(), "Menu", {78, 70, 310, 32},
                UI::ElectricBlue::ink, view.native_title, 4);
            if (error != ESP_OK) return error;
        }
        const char *counter_label = meter_label == BootMeterLabel::Mascot ? "Mode: Mascot" :
            meter_label == BootMeterLabel::Meter ? "Mode: Meter" :
            meter_label == BootMeterLabel::Clock ? "Mode: Clock" : "Counters";
        const char *codex_label = standalone ? "Pairing" : ScreenText::kCodex;
        const char *labels[] = {"Settings", ScreenText::kNotifications, counter_label, "About", codex_label, "Wi-Fi"};
        constexpr CODY2D::ActionIcon icons[] = {CODY2D::ActionIcon::Gear,
            CODY2D::ActionIcon::PlanAccount, CODY2D::ActionIcon::Statistics, CODY2D::ActionIcon::PlanPro,
            CODY2D::ActionIcon::Link, CODY2D::ActionIcon::Wifi};
        namespace Layout = ScreenLayout::BootMenu;
        CODY2D::Rect bounds[] = {standalone ? Layout::kStandaloneSettings : Layout::kSettings,
            Layout::kNotifications, Layout::kCounters, Layout::kAbout, Layout::kCodex, Layout::kWifi};
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        if (standalone) bounds[static_cast<size_t>(BootMenuAction::Counters) - 1] = kModeRow;
#endif
        const bool enabled[] = {settings_available, routes_available && events_available, routes_available,
            routes_available, routes_available, standalone && wifi_available};
        for (size_t i = 0; i < view.rows.size(); ++i) {
            auto &row = view.rows[i];
            row = {};
            if (standalone && kBootIcons[i] == BootIcon::Events) {
                row.enabled = false;
                continue;
            }
            row.bounds = bounds[i];
            row.enabled = enabled[i];
            // The visible face is inset from this shared rectangular touch area.
            row.corner_radius = 1;
            row.icon = icons[i];
            row.icon_color = Theme::accent_cyan;
            row.icon_center = {static_cast<int16_t>(bounds[i].x + bounds[i].width / 2U),
                static_cast<int16_t>(bounds[i].y + 35U)};
            CODY2D::Rect caption{bounds[i].x, static_cast<uint16_t>(bounds[i].y + 71U), bounds[i].width, 26};
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
            if (standalone) {
                row.icon_center.y = static_cast<int16_t>(bounds[i].y + kBootIconCenterY);
                if (kBootIcons[i] == BootIcon::Counters) {
                    const auto left = bounds[i].x + (bounds[i].width - kModeTileWidth) / 2U;
                    row.icon_center = {static_cast<int16_t>(left + kModeIconCenterX),
                        static_cast<int16_t>(bounds[i].y + bounds[i].height / 2U)};
                    caption = {static_cast<uint16_t>(left + 68U), static_cast<uint16_t>(row.icon_center.y - 13),
                        kModeTileWidth - 90U, 26};
                }
            }
#endif
            const auto &caption_font = standalone ? Typography::system() : font;
            const auto error = FlatMenuRow::prepare_label(caption_font, labels[i], caption,
                standalone ? (enabled[i] ? UI::ElectricBlue::ink : UI::ElectricBlue::muted) :
                    (enabled[i] ? Theme::text_primary : Theme::text_muted),
                view.labels[i], sizeof(view.labels[i]), row.caption);
            if (error != ESP_OK) return error;
            uint32_t width = 0;
            const auto measured = CODY2D::measure_text_width(caption_font, row.caption.text, width);
            if (measured != ESP_OK) return measured;
            const auto x = static_cast<uint16_t>(caption.x + (caption.width - width) / 2U);
            row.caption.origin.x = static_cast<int16_t>(x);
            row.caption.bounds.x = x;
        }
        view.events_available = events_available;
        view.routes_available = routes_available;
        view.settings_available = settings_available;
        view.wifi_available = wifi_available;
        view.meter_label = meter_label;
        view.accent = accent;
        view.prepared = true;
        if (++view.revision == 0) ++view.revision;
    }
    ScreenHeader header{};
    header.title = {"Menu", 4};
    header.title_bounds = {73, 71, 320, 32};
    header.title_visible = meter_label == BootMeterLabel::Counters;
    return ScreenContent::attach(content, {73, 70, 393, 400}, &view, view.revision, draw_boot_menu_rows, header);
}

// view: Last successfully retired menu controls.
// point: Logical touch position from the same display revision.
// Exception: None; disabled rows are never admitted.
inline BootMenuAction boot_menu_action_at(const BootMenuView &view, CODY2D::Point point)
{
    for (size_t i = 0; i < view.rows.size(); ++i)
        if (CODY2D::capsule_contains(view.rows[i], point)) return static_cast<BootMenuAction>(i + 1U);
    return BootMenuAction::None;
}

} // namespace CODY
