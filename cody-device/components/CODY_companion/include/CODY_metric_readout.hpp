#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>

#include "CODY2D.hpp"

namespace CODY::MetricReadout {

// value: Exact nonnegative whole count, without abbreviated units.
// text: Receives English thousands separators within its fixed 32-byte capacity.
inline void format_grouped_count(uint64_t value, char (&text)[32])
{
    char digits[21]{};
    std::snprintf(digits, sizeof(digits), "%llu", static_cast<unsigned long long>(value));
    const size_t length = std::strlen(digits);
    size_t destination = length + (length - 1U) / 3U;
    text[destination] = '\0';
    for (size_t remaining = length; remaining > 0; --remaining) {
        text[--destination] = digits[remaining - 1U];
        if (remaining > 1U && (length - remaining + 1U) % 3U == 0) {
            text[--destination] = ',';
        }
    }
}

struct Bar {
    CODY2D::Rect bounds{};
    uint16_t top_color = 0;
    uint16_t bottom_color = 0;
};

struct ProgressTrack {
    Bar track{};
    Bar fill{};
};

// track: Complete bar geometry.
// basis_points: Current observation in hundredths of a percent.
// track_color: Native track color.
// top: First color of the fill gradient.
// bottom: Last color of the fill gradient.
// Exception: None. The caller admits and validates the underlying observation.
constexpr ProgressTrack progress_track(CODY2D::Rect track, uint16_t basis_points,
    uint16_t track_color, uint16_t top, uint16_t bottom)
{
    auto fill = track;
    fill.width = static_cast<uint16_t>(static_cast<uint32_t>(track.width) * basis_points / 10000U);
    return {{track, track_color, track_color}, {fill, top, bottom}};
}

// basis_points: Verified reading in hundredths of a percent, including measured zero.
// text: Caller-owned output. The return value follows snprintf.
// suffix: Optional unit qualifier appended after the percent sign.
// Exception: None.
template<std::size_t Capacity>
int format_percent(unsigned basis_points, char (&text)[Capacity], const char *suffix = "")
{
    const unsigned whole = basis_points / 100U;
    const unsigned fraction = basis_points % 100U;
    if (fraction == 0) return std::snprintf(text, Capacity, "%u%%%s", whole, suffix);
    if (fraction % 10U == 0) return std::snprintf(text, Capacity, "%u.%u%%%s", whole, fraction / 10U, suffix);
    return std::snprintf(text, Capacity, "%u.%02u%%%s", whole, fraction, suffix);
}

struct Percentage {
    uint16_t basis_points = 0;
    const char *status = nullptr;

    // Exception: None. A null status admits the verified value, including zero.
    bool available() const { return status == nullptr; }

    // text: Receives the formatted value or the source-specific unavailable caption.
    // suffix: Qualifier appended to a numerical value.
    // Exception: None. The return value follows snprintf.
    template<std::size_t Capacity>
    int format(char (&text)[Capacity], const char *suffix = "") const
    {
        return available() ? format_percent(basis_points, text, suffix) :
            std::snprintf(text, Capacity, "%s", status);
    }
};

// bar: Prepared logical chart or allowance bar.
// strip: Valid borrowed RGB565 tile.
// first_row: Logical y origin of the tile.
// first_column: Logical x origin of the tile.
// Exception: None. The caller validates the raster surface.
inline void draw_bar(const Bar &bar, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column)
{
    const auto bounds = bar.bounds;
    const int left = std::max<int>(first_column, bounds.x);
    const int right = std::min<int>(first_column + strip.width, bounds.x + bounds.width);
    const int top = std::max<int>(first_row, bounds.y);
    const int bottom = std::min<int>(first_row + strip.height, bounds.y + bounds.height);
    if (left >= right) { return; }
    for (int y = top; y < bottom; ++y) {
        const auto level = static_cast<uint8_t>(bar.top_color == bar.bottom_color || bounds.height == 1
            ? 0 : (y - bounds.y) * 255 / (bounds.height - 1));
        const auto native = CODY2D::blend_rgb565(bar.bottom_color, bar.top_color, level);
        const auto stored = CODY2D::rgb565_native_to_stored(native, strip.byte_order);
        auto *row = strip.pixels + (y - first_row) * strip.stride + left - first_column;
        std::fill_n(row, right - left, stored);
    }
}

} // namespace CODY::MetricReadout
