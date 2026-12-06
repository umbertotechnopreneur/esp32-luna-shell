#pragma once

#include <atomic>
#include <cstdint>
#include "esp_err.h"

namespace LUNASHELL {

// The conversation reply worker owns this reservation, including between Live segments.
// Local synthesis observes it at admission and at each engine PCM callback.
inline std::atomic<bool> conversation_speech_reserved{false};

// A generation belongs to exactly one mixer stream for this boot. The capture task can
// discard its reply without touching the codec, a subsequent segment or local synthesis.
inline std::atomic<uint32_t> discarded_conversation_generation{0};

// request: Nonzero identity from the conversation playback worker.
// generation: Receives the mixer generation after successful admission.
// Exception: Returns the original mixer admission failure.
esp_err_t begin_conversation_speech(uint32_t request, uint32_t &generation);
// generation: Exact mixer stream identity returned by the conversation admission.
// True from the first successful audible codec write until its DMA tail expires.
bool conversation_speech_playing(uint32_t generation);

} // namespace LUNASHELL
