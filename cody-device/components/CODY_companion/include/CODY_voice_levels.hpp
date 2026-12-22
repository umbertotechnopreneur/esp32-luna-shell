/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include "LUNASHELL_device_snapshot.hpp"
#include <algorithm>

namespace CODY {

// source: Component health including its acquisition timestamp.
// now_us: Device time after the snapshot read.
// Exception: None. Rejected measurements never drive a new expression.
inline bool current_voice_level(const LUNASHELL::ComponentSnapshot &source, int64_t now_us)
{
    return source.health == LUNASHELL::DeviceHealth::Ready && source.data_valid && !source.data_stale &&
        source.last_error == ESP_OK && source.last_success_at_us > 0 && source.last_success_at_us <= now_us &&
        now_us - source.last_success_at_us <= 250000;
}

// audio: Borrowed canonical microphone projection.
// error: Result of the containing snapshot read.
// now_us: Device time after the read.
// start_us: Earliest acquisition belonging to this capture.
// Exception: None. Zero means no animation drive, never a published measurement.
inline uint32_t microphone_mean(const LUNASHELL::AudioSnapshot &audio, esp_err_t error,
    int64_t now_us, int64_t start_us)
{
    if (error != ESP_OK || !current_voice_level(audio.microphone, now_us) ||
        audio.microphone.last_success_at_us < start_us ||
        audio.channel_count == 0 || audio.channel_count > 2) return 0;
    uint32_t peak = 0;
    for (uint8_t i = 0; i < audio.channel_count; ++i)
        peak = std::max(peak, audio.channel_mean_level[i]);
    return peak <= 32768U ? peak : 0;
}

} // namespace CODY
