#pragma once

#include <algorithm>
#include <cstddef>

#include "CODY2D.hpp"

namespace CODY::UI {

struct CellStrip {
    uint16_t width;
    uint16_t height;
    uint16_t gap;

    // count: Number of cells, including visible separators.
    // Exception: None. Empty strips occupy no width.
    constexpr int extent(size_t count) const
    {
        return count == 0 ? 0 : static_cast<int>(count) * (width + gap) - gap;
    }

    // origin: First cell position in display coordinates.
    // index: Cell position in logical order.
    // backwards: Lay the following cells to the left of origin.
    // Exception: None. Callers admit all cells into their viewport before drawing.
    constexpr CODY2D::Rect slot(CODY2D::Point origin, size_t index, bool backwards = false) const
    {
        const int direction = backwards ? -1 : 1;
        const auto x = static_cast<uint16_t>(origin.x + direction * static_cast<int>(index) * (width + gap));
        return {x, static_cast<uint16_t>(origin.y), width, height};
    }

    // bounds: Horizontal alignment region and first cell's top.
    // count: Number of cells in the centered strip.
    // index: Cell position in the strip.
    // Exception: None. The caller supplies an admitted region and index.
    constexpr CODY2D::Rect centered_slot(CODY2D::Rect bounds, size_t count, size_t index) const
    {
        const auto x = static_cast<int16_t>(bounds.x + (bounds.width - extent(count)) / 2);
        return slot({x, static_cast<int16_t>(bounds.y)}, index);
    }
};

struct ClippedTile {
    CODY2D::Surface strip{};
    uint16_t row = 0;
    uint16_t column = 0;
};

// viewport: Logical rectangle to intersect with the borrowed tile.
// strip: Valid destination with its original stride and byte order.
// row: Logical top of the destination tile.
// column: Logical left of the destination tile.
// Exception: None. An empty intersection returns an empty surface.
inline ClippedTile clip_tile(CODY2D::Rect viewport, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const auto top = std::max(row, viewport.y);
    const auto bottom = std::min<uint16_t>(row + strip.height, viewport.y + viewport.height);
    const auto left = std::max(column, viewport.x);
    const auto right = std::min<uint16_t>(column + strip.width, viewport.x + viewport.width);
    if (top >= bottom || left >= right) return {};
    const auto offset = static_cast<uint32_t>(top - row) * strip.stride + left - column;
    return {{strip.pixels + offset, static_cast<uint16_t>(right - left), static_cast<uint16_t>(bottom - top),
        strip.stride, strip.pixel_capacity - offset, strip.byte_order}, top, left};
}

} // namespace CODY::UI
