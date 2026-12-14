#pragma once

#include "picoapi.h"
#include <stddef.h>
#include <stdint.h>

#define LUNA_TTS_PICO_MAX_TEXT_BYTES 1536U

#ifdef __cplusplus
extern "C" {
#endif

// engine: Initialized SVOX voice owned by the caller until synthesis returns.
// text: Validated plain UTF-8.
// bytes_with_nul: Exact text length including its terminator.
// rate: Cody's bounded words-per-minute setting, scaled to Pico's speed control.
// pitch: Cody's 0..100 pitch setting, scaled about Pico's neutral pitch.
// pcm: Synchronous PCM16 consumer. A nonzero return cancels synthesis.
// now_us: Monotonic clock used to bound a stall between engine progress steps.
// Exception: Returns the original SVOX error or a positive errno; the caller retires the engine.
int luna_tts_pico_synthesize(pico_Engine engine, const char *text, size_t bytes_with_nul,
                            int rate, int pitch, int (*pcm)(short *, int, void *),
                            int64_t (*now_us)(void));

#ifdef __cplusplus
}
#endif
