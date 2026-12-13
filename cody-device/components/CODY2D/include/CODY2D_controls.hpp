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

#include "CODY2D_text.hpp"

namespace CODY2D {

enum class ActionIcon : uint8_t {
    None, Link, Wifi, Gear, Check, Close, Arrow, Qr, Retry,
    Motion, Rotate, Sound, Orientation,
    WifiOff, DownloadPhone, Bluetooth, ChevronRight, Home,
    PlanFree, PlanPlus, PlanPro, PlanBusiness, PlanEnterprise, PlanEducation, PlanAccount,
    Clock, Microphone, Statistics, Drive, Branch, Image, Terminal, Dot, Play, Stop
};

struct CapsuleControl {
    Rect bounds{};
    TextLine caption{};
    uint16_t top_color = 0;
    uint16_t bottom_color = 0;
    bool enabled = true;
    uint16_t corner_radius = 0; // Zero retains the full capsule radius.
    uint16_t border_color = 0;
    ActionIcon icon = ActionIcon::None;
    Point icon_center{};
    uint16_t icon_color = 0xFFFF;
    uint16_t lip_color = 0;
    uint8_t lip_height = 0; // Zero keeps a flat face. The lip stays in the full touch bounds.
    uint16_t border_bottom_color = 0; // Zero keeps a uniform border.
    uint8_t bracket_gap = 0; // Space reserved at each end of a selected text action, zero for plain text.
};

// control: Immutable logical bounds, palette role and optional prepared caption.
// point: Logical touch position already mapped by the display rotation owner.
bool capsule_contains(const CapsuleControl &control, Point point);

// icon: Semantic glyph, or None for no drawing.
// bounds: Logical square for the glyph, scaled from the native 24 px artwork.
// color: Native RGB565 glyph color.
// strip: Borrowed RGB565 tile, retaining stride and storage byte order.
// first_row: Logical y origin of the tile.
// first_column: Logical x origin of the tile.
// Exception: Returns the original invalid surface or geometry error.
esp_err_t draw_action_icon_rows(ActionIcon icon, Rect bounds, uint16_t color,
                               Surface strip, uint16_t first_row, uint16_t first_column);

// control: Immutable capsule; the same bounds also define its full touch target.
// strip: Borrowed RGB565 tile, retaining stride and storage byte order.
// first_row: Logical y origin of the tile.
// first_column: Logical x origin of the tile.
esp_err_t draw_capsule_rows(const CapsuleControl &control, Surface strip,
                           uint16_t first_row, uint16_t first_column);

} // namespace CODY2D
