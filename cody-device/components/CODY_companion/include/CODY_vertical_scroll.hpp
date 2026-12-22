#pragma once

#include <algorithm>
#include <cstdlib>

#include "CODY_cell_strip.hpp"

namespace CODY::UI::VerticalScroll {

// content: Length of the content, in pixels or rows.
// visible: Viewport capacity in the same units.
// Exception: None. A fully visible collection has no scroll range.
constexpr int limit(int content, int visible)
{
    return std::max(0, content - visible);
}

// dx: Horizontal movement in logical pixels.
// dy: Vertical movement in logical pixels.
// threshold: Minimum vertical movement admitted by the route.
// Exception: None.
inline bool is_vertical(int dx, int dy, int threshold)
{
    return std::abs(dy) >= threshold && std::abs(dy) > std::abs(dx);
}

// start: Scroll offset when the contact began.
// dy: Upward drag is a negative difference in logical pixels.
// maximum: Last scroll offset that keeps the viewport in bounds.
// Exception: None. The caller supplies a nonnegative maximum.
constexpr uint16_t drag(uint16_t start, int dy, int maximum)
{
    return static_cast<uint16_t>(std::clamp<int>(start - dy, 0, maximum));
}

// offset: Current row offset.
// dy: Nonzero direction of an admitted swipe.
// maximum: Last row offset that fills the viewport.
// Exception: None. The caller supplies a nonnegative maximum.
constexpr uint16_t step(uint16_t offset, int dy, int maximum)
{
    return drag(offset, dy < 0 ? -1 : 1, maximum);
}

// track: Logical bounds of the indicator track.
// height: Authored thumb height, up to the track height.
// offset: Current offset in pixels or rows.
// maximum: Last offset in the same units.
// Exception: None. A stationary viewport puts the thumb at the start.
constexpr CODY2D::Rect thumb(CODY2D::Rect track, uint16_t height, uint16_t offset, uint16_t maximum)
{
    auto bounds = track;
    bounds.height = std::min(track.height, height);
    if (maximum != 0) {
        const auto travel = static_cast<uint32_t>(track.height - bounds.height);
        bounds.y += travel * std::min(offset, maximum) / maximum;
    }
    return bounds;
}

} // namespace CODY::UI::VerticalScroll
