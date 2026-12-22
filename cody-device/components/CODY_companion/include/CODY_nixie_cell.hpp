#pragma once

#include <algorithm>
#include <array>
#include <initializer_list>
#include <string_view>

#include "CODY_cell_strip.hpp"
#include "CODY_ui_components.hpp"

namespace CODY::NixieCell {

inline constexpr uint16_t kWidth = 22;
inline constexpr uint16_t kHeight = 30;
inline constexpr uint16_t kGap = 2;

using Tube = std::array<uint16_t, kWidth * kHeight>;
using UI::ElectricBlue::rgb565;

// sample: Integer tube pixel center.
// start: First vertex of a wire segment.
// end: Last vertex of a wire segment, or the same point for a glowing dot.
// Exception: None. Squared distance is scaled by 64 for the glow bands.
constexpr int wire_distance(CODY2D::Point sample, CODY2D::Point start, CODY2D::Point end)
{
    const int dx = end.x - start.x;
    const int dy = end.y - start.y;
    const int x = sample.x - start.x;
    const int y = sample.y - start.y;
    const int length = dx * dx + dy * dy;
    const int projection = x * dx + y * dy;
    if (projection <= 0) return 64 * (x * x + y * y);
    if (projection >= length) return 64 * ((x - dx) * (x - dx) + (y - dy) * (y - dy));
    const int cross = x * dy - y * dx;
    return 64 * cross * cross / length;
}

// sample: Pixel within the tube silhouette.
// wire: Polyline with a negative x to lift the wire between strokes.
// Exception: None. Flash stores the glass, colored glow and bright cathode together.
constexpr uint16_t tube_pixel(CODY2D::Point sample, std::initializer_list<CODY2D::Point> wire)
{
    const int x = sample.x;
    const int y = sample.y;
    const int edge_x = std::min<int>(x, kWidth - 1 - x);
    const int edge_y = std::min<int>(y, kHeight - 1 - y);
    const int corner_x = std::max(0, 4 - edge_x);
    const int corner_y = std::max(0, 4 - edge_y);
    const int corner = corner_x * corner_x + corner_y * corner_y;
    if (corner > 20) return 0;
    if (wire.size() == 0) {
        if (edge_x == 0 || edge_y == 0 || corner >= 16) return rgb565(0x312b27);
        if (y == 2 || x == 2 || y == 26) return rgb565(0x3b322b);
        if (x % 4 == 1 && y >= 5 && y <= 24) return rgb565(0x231e1a);
        return rgb565(0x171412);
    }
    if (edge_x == 0 || edge_y == 0 || corner >= 16) return rgb565(0x5b311c);

    int distance = 700;
    CODY2D::Point previous{-1, 0};
    for (const auto point : wire) {
        if (previous.x >= 0 && point.x >= 0)
            distance = std::min(distance, wire_distance(sample, previous, point));
        previous = point;
    }
    if (distance <= 38) return rgb565(0xffe4a1);
    if (distance <= 88) return rgb565(0xffae34);
    if (distance <= 155) return rgb565(0xcb5513);
    if (distance <= 305) return rgb565(0x71310d);
    if (distance <= 592) return rgb565(0x3c1e0d);
    if (y >= 26) return y == 26 ? rgb565(0x60381d) : rgb565(0x211610);
    if (y == 2 || (x == 2 && y < 15)) return rgb565(0x503124);
    if (((x + y) & 3) == 0) return rgb565(0x2a1d16);
    return rgb565(0x1b110d);
}

// wire: Authored vertices in tube-local pixels, with breaks and equal-point dots.
// Exception: None. Evaluation happens at compile time.
constexpr Tube make_tube(std::initializer_list<CODY2D::Point> wire)
{
    Tube tube{};
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x)
            tube[y * kWidth + x] = tube_pixel(
                {static_cast<int16_t>(x), static_cast<int16_t>(y)}, wire);
    return tube;
}

inline constexpr Tube kTube0 = make_tube({{8, 7}, {13, 7}, {16, 10}, {16, 19},
    {13, 22}, {8, 22}, {5, 19}, {5, 10}, {8, 7}});
inline constexpr Tube kTube1 = make_tube({{7, 10}, {11, 7}, {11, 22}, {-1, 0}, {7, 22}, {15, 22}});
inline constexpr Tube kTube2 = make_tube({{5, 10}, {8, 7}, {13, 7}, {16, 10},
    {16, 12}, {5, 21}, {5, 22}, {16, 22}});
inline constexpr Tube kTube3 = make_tube({{5, 8}, {14, 8}, {16, 10}, {16, 12}, {13, 14}, {9, 14},
    {13, 14}, {16, 17}, {16, 20}, {13, 22}, {8, 22}, {5, 20}});
inline constexpr Tube kTube4 = make_tube({{13, 7}, {5, 17}, {17, 17}, {-1, 0}, {13, 7}, {13, 22}});
inline constexpr Tube kTube5 = make_tube({{16, 7}, {7, 7}, {6, 14}, {12, 13},
    {16, 16}, {16, 19}, {13, 22}, {8, 22}, {5, 20}});
inline constexpr Tube kTube6 = make_tube({{15, 7}, {9, 8}, {5, 13}, {5, 19}, {8, 22},
    {13, 22}, {16, 19}, {16, 16}, {13, 13}, {8, 13}, {5, 16}});
inline constexpr Tube kTube7 = make_tube({{5, 7}, {16, 7}, {16, 9}, {11, 15}, {8, 22}});
inline constexpr Tube kTube8 = make_tube({{8, 7}, {13, 7}, {16, 9}, {16, 12}, {13, 14},
    {8, 14}, {5, 12}, {5, 9}, {8, 7}, {-1, 0}, {8, 14}, {5, 17}, {5, 19}, {8, 22},
    {13, 22}, {16, 19}, {16, 17}, {13, 14}});
inline constexpr Tube kTube9 = make_tube({{16, 13}, {13, 16}, {8, 16}, {5, 13}, {5, 10},
    {8, 7}, {13, 7}, {16, 10}, {16, 16}, {12, 21}, {6, 22}});
inline constexpr Tube kTubeDot = make_tube({{10, 21}, {11, 21}});
inline constexpr Tube kTubeTimes = make_tube({{6, 10}, {15, 19}, {-1, 0}, {15, 10}, {6, 19}});
inline constexpr Tube kTubeOff = make_tube({});
inline constexpr const Tube *kDigits[]{
    &kTube0, &kTube1, &kTube2, &kTube3, &kTube4, &kTube5, &kTube6, &kTube7, &kTube8, &kTube9};

// glyph: A digit, decimal point, multiplier, or blank.
// Exception: None.
constexpr const Tube &tube_for(char glyph)
{
    if (glyph >= '0' && glyph <= '9') return *kDigits[glyph - '0'];
    if (glyph == '.') return kTubeDot;
    return glyph == 'x' ? kTubeTimes : kTubeOff;
}

// glyph: Character to show, with a blank or unsupported glyph leaving the tube unlit.
// left: Tube x origin.
// top: Tube y origin.
// strip: Borrowed native tile clipped to the scrolling viewport.
// row: Logical y origin of the tile.
// column: Logical x origin of the tile.
// Exception: None. The caller validates the destination once per tile.
inline void draw(char glyph, int left, int top, CODY2D::Surface strip,
    uint16_t row, uint16_t column)
{
    const auto &value = tube_for(glyph);
    const int begin_x = std::max<int>(left, column);
    const int end_x = std::min<int>(left + kWidth, column + strip.width);
    const int end_y = std::min<int>(top + kHeight, row + strip.height);
    for (int y = std::max<int>(top, row); y < end_y; ++y) {
        for (int x = begin_x; x < end_x; ++x) {
            const auto color = value[(y - top) * kWidth + x - left];
            if (color != 0)
                strip.pixels[(y - row) * strip.stride + x - column] =
                    CODY2D::rgb565_native_to_stored(color, strip.byte_order);
        }
    }
}

// value: Glyphs to right-align, leaving leading tubes unlit.
// count: Fixed number of tube positions, including unlit ones.
// origin: Top-left position of the first tube.
// strip: Borrowed native tile checked by the caller.
// row: Logical y origin of the tile.
// column: Logical x origin of the tile.
// Exception: None. Values wider than the bank show their trailing glyphs.
inline void draw_bank(std::string_view value, size_t count, CODY2D::Point origin,
    CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    constexpr UI::CellStrip cells{kWidth, kHeight, kGap};
    if (value.size() > count) value.remove_prefix(value.size() - count);
    const size_t padding = count - value.size();
    for (size_t index = 0; index < count; ++index) {
        const auto cell = cells.slot(origin, index);
        draw(index < padding ? ' ' : value[index - padding], cell.x, cell.y, strip, row, column);
    }
}

} // namespace CODY::NixieCell
