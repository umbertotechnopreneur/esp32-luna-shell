/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include <cstddef>
#include <cstdint>
#if defined(ESP_PLATFORM)
#include "sdkconfig.h"
#endif

namespace LUNASHELL::recorded_voice {

struct Source {
    // Borrowed microphone PCM. Copy any retained frames before returning.
    void (*samples)(const int16_t *pcm, std::size_t frames, bool speech);
    // Capture ended, paused, or lost a block. Retire the affected draft.
    void (*unavailable)();
};

inline constexpr uint32_t kSampleRateHz = 16000;

#if CONFIG_LUNA_SHELL_CODY_STANDALONE && ((defined(ESP_PLATFORM) && CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD) || defined(CODY_HOST_SIMULATOR))
// source: The single standalone recording owner, bound once for the firmware lifetime.
// Both callbacks run on the AFE fetch task without locks held by the binding.
// Callbacks may update capture state but may not wait for hardware, storage or network.
void bind_source(Source source);
// True while the bound owner can acquire PCM from the active codec route.
bool source_available();
#else
inline void bind_source(Source) {}
inline bool source_available() { return false; }
#endif

} // namespace LUNASHELL::recorded_voice
