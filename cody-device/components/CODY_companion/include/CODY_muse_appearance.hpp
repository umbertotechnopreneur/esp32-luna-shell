/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include <cstdint>

namespace CODY {

// The authored Classic coat is the origin of the hue wheel. Monochrome preserves the color selection.
struct MuseAppearance {
    uint16_t hue_degrees = 0;
    uint8_t saturation_percent = 100;
    bool monochrome = false;

    // other: Second selection to compare by value; the storage layout is independent.
    constexpr bool operator==(const MuseAppearance &other) const
    {
        return hue_degrees == other.hue_degrees && saturation_percent == other.saturation_percent &&
            monochrome == other.monochrome;
    }
};

} // namespace CODY
