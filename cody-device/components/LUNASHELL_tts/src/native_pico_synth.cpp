#include "native_pico_synth.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>

// engine: Caller-owned Pico synthesis state.
// text: Plain UTF-8 held until this synchronous operation finishes.
// bytes_with_nul: Number of bytes available through the final NUL.
// rate: Bounded Cody word-rate setting.
// pitch: Bounded Cody pitch setting.
// pcm: Synchronous PCM sink, also called without samples to observe cancellation.
// now_us: Monotonic clock supplied by the host or firmware worker.
// Exception: Returns the first source, sink or no-progress failure.
int luna_tts_pico_synthesize(pico_Engine engine, const char *text, size_t bytes_with_nul,
                            int rate, int pitch, int (*pcm)(short *, int, void *),
                            int64_t (*now_us)(void))
{
    if (!engine || !text || !pcm || !now_us || bytes_with_nul == 0 ||
        bytes_with_nul > LUNA_TTS_PICO_MAX_TEXT_BYTES + 1U || text[bytes_with_nul - 1] != '\0' ||
        rate < 80 || rate > 450 || pitch < 0 || pitch > 100) return EINVAL;

    constexpr char suffix[] = "</pitch></speed>";
    std::array<char, LUNA_TTS_PICO_MAX_TEXT_BYTES + 64U> utterance{};
    // Cody's Pico voice is tuned above the stored speed and pitch preferences.
    constexpr int speed_offset_wpm = 10;
    constexpr int pitch_offset = 10;
    const int tuned_rate = std::min(rate + speed_offset_wpm, 450);
    const int tuned_pitch = std::min(pitch + pitch_offset, 100);
    const int speed_level = std::clamp((tuned_rate * 100 + 72) / 145, 20, 500);
    const int pitch_level = std::clamp(100 + (tuned_pitch - 40), 50, 200);
    const int prefix = std::snprintf(utterance.data(), utterance.size(),
        "<speed level=\"%d\"><pitch level=\"%d\">", speed_level, pitch_level);
    if (prefix < 0 || static_cast<size_t>(prefix) + bytes_with_nul - 1 + sizeof(suffix) > utterance.size()) {
        return EMSGSIZE;
    }
    for (size_t i = 0; i + 1 < bytes_with_nul; ++i) {
        // Only the controls above may enter the markup parser.
        utterance[prefix + i] = text[i] == '<' || text[i] == '>' ? ' ' : text[i];
    }
    const size_t text_end = static_cast<size_t>(prefix) + bytes_with_nul - 1;
    std::memcpy(utterance.data() + text_end, suffix, sizeof(suffix));
    const size_t total = text_end + sizeof(suffix);
    static_assert(utterance.size() <= PICO_INT16_MAX);

    constexpr int64_t kEngineStallUs = 2'000'000;
    size_t position = 0;
    auto last_progress = now_us();
    while (true) {
        pico_Int16 consumed = 0;
        if (position < total) {
            const auto remaining = static_cast<pico_Int16>(total - position);
            const auto status = pico_putTextUtf8(engine,
                reinterpret_cast<const pico_Char *>(utterance.data() + position), remaining, &consumed);
            if (status < PICO_OK) return status;
            if (consumed < 0 || consumed > remaining) return EIO;
            position += consumed;
        }
        short samples[128];
        pico_Int16 output = 0;
        pico_Int16 format = 0;
        const auto step = pico_getData(engine, samples, sizeof(samples), &output, &format);
        if (step != PICO_STEP_BUSY && step != PICO_STEP_IDLE) return step;
        if (output < 0 || output > static_cast<pico_Int16>(sizeof(samples)) ||
            (output != 0 && (output % sizeof(short) != 0 || format != PICO_DATA_PCM_16BIT))) return EIO;
        if (pcm(output ? samples : nullptr, output / sizeof(short), nullptr) != 0) return ECANCELED;
        if (position == total && step == PICO_STEP_IDLE) return PICO_OK;

        const auto now = now_us();
        if (consumed != 0 || output != 0) last_progress = now;
        if (now - last_progress >= kEngineStallUs) return ETIMEDOUT;
    }
}
