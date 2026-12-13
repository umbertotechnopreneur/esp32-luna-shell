/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include <algorithm>
#include <cstdint>

namespace CODY {

// Stateful one-pole filters for a single Listen operation at 16 kHz.
// The original recording never passes through a writable filter buffer.
class ListenFilters {
    struct HighPass {
        float previous = 0;
        float output = 0;

        // input: Current PCM value before saturation.
        // a: Bilinear coefficient 1 / (1 + tan(pi * cutoff / 16000)).
        // Exception: None. The caller supplies a stable coefficient.
        float apply(float input, float a)
        {
            output = a * (input - previous) + (2.0f * a - 1.0f) * output;
            previous = input;
            return output;
        }
    };

    HighPass bass_, clarity_, treble_;
    float low_cut_, presence_, high_cut_;

public:
    // low: Validated Off, 80, 120 or 180 Hz selector.
    // presence: Validated Off, +2, +4 or +6 dB high shelf above 2 kHz.
    // high: Validated Off, 6000, 4500 or 3200 Hz selector.
    // Exception: None. Only the preference owner admits positions 0 through 3.
    ListenFilters(uint8_t low, uint8_t presence, uint8_t high)
    {
        constexpr float bass[]{0, 0.98453371f, 0.97697628f, 0.96584983f};
        constexpr float shelf[]{0, 0.25892541f, 0.58489319f, 0.99526231f};
        constexpr float treble[]{0, 0.29289322f, 0.45075430f, 0.57919222f};
        low_cut_ = bass[low];
        presence_ = shelf[presence];
        high_cut_ = treble[high];
    }

    // sample: A single signed PCM sample in recording order.
    // Exception: None. Preserve filter history across blocks and saturate only the copy.
    int16_t apply(int16_t sample)
    {
        float value = sample;
        if (low_cut_) value = bass_.apply(value, low_cut_);
        if (presence_) value += clarity_.apply(value, 0.70710678f) * presence_;
        if (high_cut_) value -= treble_.apply(value, high_cut_);
        return static_cast<int16_t>(std::clamp(value, -32768.0f, 32767.0f));
    }
};
} // namespace CODY
