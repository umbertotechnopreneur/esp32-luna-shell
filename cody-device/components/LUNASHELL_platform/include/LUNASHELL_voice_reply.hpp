#pragma once

#include <cstddef>
#include <cstdint>
#include "esp_err.h"

namespace LUNASHELL::voice_reply {

inline constexpr size_t kBlockFrames = 480;
inline constexpr uint16_t kUnityGain = 1000;
inline constexpr uint16_t kMaxPlaybackGain = 8 * kUnityGain;
struct Status {
    bool active;
    bool writable;
    uint32_t retired_frames;
    esp_err_t error;
    bool playing = false;
};

// No parameters: reserve speech output for one conversation, including any gaps between Live segments.
// Exception: Cannot replace a conversation whose codec tail is still draining.
esp_err_t reset();
// No parameters: returns the worker's bounded playout and backpressure projection.
Status status();
// pcm: Borrowed little-endian mono PCM16 bytes at 16 kHz.
// frames: Actual decoded frame count, up to kBlockFrames.
// gain_per_mille: Playback gain from 1 through kMaxPlaybackGain. Muted sources are never queued.
// Exception: Returns queue or worker admission errors without dropping a block.
esp_err_t enqueue(const uint8_t *pcm, size_t frames, uint16_t gain_per_mille = kUnityGain);
// discard: Drop queued network and mixer PCM for this segment. An interrupted
// codec tail has no exact played-frame receipt and reports zero retired frames.
void finish(bool discard);
// No parameters: discard unaired blocks and return the reservation after mixer retirement.
// Exception: None. Terminal and pre-START cancellation paths may call this more than once.
void release();

} // namespace LUNASHELL::voice_reply
