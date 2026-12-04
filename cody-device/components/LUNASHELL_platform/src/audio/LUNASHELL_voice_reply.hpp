#pragma once

#include <cstddef>
#include <cstdint>
#include "esp_err.h"

namespace LUNASHELL::voice_reply {

inline constexpr size_t kBlockFrames = 480;
struct Status {
    bool active;
    bool writable;
    uint32_t retired_frames;
    esp_err_t error;
};

// No parameters: reserve speech output for one conversation, including any gaps between Live segments.
// Exception: Cannot replace a conversation whose codec tail is still draining.
esp_err_t reset();
// No parameters: returns the worker's bounded playout and backpressure projection.
Status status();
// pcm: Authenticated little-endian mono PCM16 bytes at 16 kHz.
// frames: Actual decoded frame count, up to kBlockFrames.
// Exception: Returns queue or worker admission errors without dropping a block.
esp_err_t enqueue(const uint8_t *pcm, size_t frames);
// discard: Drop network blocks not submitted to the mixer. Already handed-off
// frames finish through the codec, so retired_frames can be reported accurately.
void finish(bool discard);
// No parameters: discard unaired blocks and return the reservation after mixer retirement.
// Exception: None. Terminal and pre-START cancellation paths may call this more than once.
void release();

} // namespace LUNASHELL::voice_reply
