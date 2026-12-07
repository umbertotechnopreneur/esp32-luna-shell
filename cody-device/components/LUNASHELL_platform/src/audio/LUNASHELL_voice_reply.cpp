#include "LUNASHELL_voice_reply.hpp"
#include "LUNASHELL_audio_conversation.hpp"
#include "LUNASHELL_platform.h"
#include "LUNASHELL_clock.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include <algorithm>
#include <mutex>

namespace LUNASHELL::voice_reply {
#if LUNASHELL_AUDIO_HAS_SPEECH_STREAM
namespace {
struct Block {
    int16_t samples[kBlockFrames]{};
    size_t frames = 0;
};
constexpr size_t kCapacity = 3;
constexpr unsigned kHandoffAttempts = 100;
EXT_RAM_BSS_ATTR Block s_blocks[kCapacity];
std::mutex s_lock;
TaskHandle_t s_task = nullptr;
size_t s_read = 0, s_count = 0;
uint32_t s_request = 0, s_retired = 0, s_mixer_generation = 0;
bool s_active = false, s_closing = false, s_discard = false, s_releasing = false;
esp_err_t s_error = ESP_OK;

// No parameters: reuse Cody's canonical local clock and current Sounds policy before audible output.
// Exception: Preserve the clock-read error and refuse suppressed or unavailable playback.
esp_err_t output_allowed()
{
    if (!LUNASHELL_audio_user_sounds_enabled()) return ESP_ERR_INVALID_STATE;
    ClockSnapshot clock{};
    const auto error = DeviceSnapshotService::instance().readClockObservation(clock);
    if (error != ESP_OK) return error;
    return clock_cue_policy(clock) == ClockCuePolicy::Allowed ? ESP_OK : ESP_ERR_INVALID_STATE;
}

// discard: Drop blocks that have not been handed off to the mixer. Caller holds s_lock.
// Exception: None.
void close_playback(bool discard)
{
    if (!s_active) return;
    s_closing = true;
    if (discard) {
        s_discard = true;
        s_count = 0;
        if (s_mixer_generation != 0)
            discarded_conversation_generation.store(s_mixer_generation, std::memory_order_release);
    }
    xTaskNotifyGive(s_task);
}

// error: Original playback or retirement result.
// submitted: Number of source frames consumed by a successful terminal mixer drain.
// Exception: None. Session release cannot reopen synthesis while the worker still owns the mixer.
void retire_playback(esp_err_t error, uint32_t submitted)
{
    std::lock_guard<std::mutex> guard(s_lock);
    s_error = error;
    // Live does not transmit a truncation offset to the provider. After a discard,
    // submitted frames can include dropped mixer blocks and cannot be claimed as played.
    s_retired = error == ESP_OK && !s_discard ? submitted : 0;
    s_mixer_generation = 0;
    s_active = s_closing = s_discard = false;
    s_count = s_read = 0;
    if (s_releasing) {
        s_releasing = false;
        conversation_speech_reserved.store(false, std::memory_order_release);
    }
}

// request: Response segment owned by this worker.
// skipped: True if Stop or interrupt discarded the block before audio acquired it.
// Exception: Returns the original audio policy or admission error after a bounded handoff.
esp_err_t begin_playback(uint32_t request, bool &skipped)
{
    for (unsigned attempt = 0; attempt < kHandoffAttempts; ++attempt) {
        {
            std::lock_guard<std::mutex> guard(s_lock);
            if (s_discard) {
                skipped = true;
                return ESP_OK;
            }
        }
        const auto policy = output_allowed();
        if (policy != ESP_OK) return policy;
        uint32_t generation = 0;
        const auto error = begin_conversation_speech(request, generation);
        if (error == ESP_OK) {
            std::lock_guard<std::mutex> guard(s_lock);
            s_mixer_generation = generation;
            if (s_discard) discarded_conversation_generation.store(generation, std::memory_order_release);
            return ESP_OK;
        }
        if (error != ESP_ERR_NOT_FINISHED || attempt + 1 == kHandoffAttempts) return error;
        // The old synthesis owner observes the reservation and retires its stream on its own task.
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return ESP_ERR_NOT_FINISHED;
}

// unused: The single producer of the speech mixer stream is owned by this task.
// No codec wait holds the capture/CCP mutex or the network queue lock.
void play(void *unused)
{
    (void)unused;
    bool opened = false;
    uint32_t submitted = 0;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        for (;;) {
            Block block{};
            bool close = false;
            uint32_t request;
            {
                std::lock_guard<std::mutex> guard(s_lock);
                request = s_request;
                if (s_count) {
                    block = s_blocks[s_read];
                    s_read = (s_read + 1) % kCapacity;
                    --s_count;
                } else if (s_closing && s_active) close = true;
                else break;
            }
            esp_err_t error = ESP_OK;
            if (block.frames) {
                bool skipped = false;
                if (opened) {
                    std::lock_guard<std::mutex> guard(s_lock);
                    skipped = s_discard;
                }
                error = opened ? output_allowed() : begin_playback(request, skipped);
                if (skipped) continue;
                opened = opened || error == ESP_OK;
                if (opened && error == ESP_OK) {
                    error = LUNASHELL_audio_write_speech(block.samples, block.frames, request);
                    if (error == ESP_OK) submitted += static_cast<uint32_t>(block.frames);
                }
            }
            if (!close && error == ESP_OK) continue;
            if (opened) {
                const auto drain = LUNASHELL_audio_end_speech(request, error);
                if (error == ESP_OK) error = drain;
            }
            retire_playback(error, submitted);
            if (error != ESP_OK) ESP_LOGE("Cody_voice_reply", "Play or retire reply: %s", esp_err_to_name(error));
            submitted = 0;
            opened = false;
            break;
        }
    }
}
} // namespace

// No parameters: reserve the output for a new conversation.
// Exception: Refuses suppressed output or a previous conversation that is still retiring.
esp_err_t reset()
{
    const auto policy = output_allowed();
    if (policy != ESP_OK) return policy;
    std::lock_guard<std::mutex> guard(s_lock);
    if (s_active || conversation_speech_reserved.load(std::memory_order_acquire)) return ESP_ERR_NOT_FINISHED;
    s_error = ESP_OK;
    s_retired = 0;
    conversation_speech_reserved.store(true, std::memory_order_release);
    return ESP_OK;
}

// No parameters: returns the exact last successful DMA-retired response length.
Status status()
{
    std::lock_guard<std::mutex> guard(s_lock);
    return {s_active, conversation_speech_reserved.load(std::memory_order_acquire) &&
        s_count < kCapacity && !s_closing && s_error == ESP_OK, s_retired, s_error,
        conversation_speech_playing(s_mixer_generation)};
}

// pcm: Borrowed mono PCM16LE. Only the mixer-queue copy can be amplified.
// frames: Number of source frames. The caller never blocks on playback.
// gain_per_mille: Source gain applied before the mixer and the echo reference.
// Exception: Reports invalid input, task allocation, backpressure or the preserved codec error.
esp_err_t enqueue(const uint8_t *pcm, size_t frames, uint16_t gain_per_mille)
{
    if (!pcm || !frames || frames > kBlockFrames ||
        gain_per_mille < kUnityGain || gain_per_mille > kMaxPlaybackGain) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> guard(s_lock);
    if (s_error != ESP_OK) return s_error;
    if (!conversation_speech_reserved.load(std::memory_order_acquire)) return ESP_ERR_INVALID_STATE;
    if (s_closing || s_count == kCapacity) return ESP_ERR_NOT_FINISHED;
    if (!s_task && xTaskCreatePinnedToCoreWithCaps(play, "cody_reply", 6144, nullptr, 4,
            &s_task, tskNO_AFFINITY, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) return ESP_ERR_NO_MEM;
    if (!s_active) {
        if (++s_request == 0) ++s_request;
        s_active = true;
        s_retired = 0;
    }
    auto &block = s_blocks[(s_read + s_count) % kCapacity];
    block.frames = frames;
    for (size_t i = 0; i < frames; ++i) {
        const auto sample = static_cast<int16_t>(uint16_t(pcm[2 * i]) | (uint16_t(pcm[2 * i + 1]) << 8));
        block.samples[i] = sample;
        if (gain_per_mille != kUnityGain) {
            const int32_t amplified = static_cast<int32_t>(sample) * gain_per_mille / kUnityGain;
            block.samples[i] = static_cast<int16_t>(std::clamp<int32_t>(amplified, INT16_MIN, INT16_MAX));
        }
    }
    ++s_count;
    xTaskNotifyGive(s_task);
    return ESP_OK;
}

// discard: Forget network-owned frames while the mixer retires its bounded prefix.
void finish(bool discard)
{
    std::lock_guard<std::mutex> guard(s_lock);
    close_playback(discard);
}

// No parameters: end the conversation and return the reservation when its mixer output retires.
// Exception: None. An idle conversation returns the reservation synchronously.
void release()
{
    std::lock_guard<std::mutex> guard(s_lock);
    if (!conversation_speech_reserved.load(std::memory_order_acquire)) return;
    if (s_active) {
        s_releasing = true;
        close_playback(true);
    } else {
        conversation_speech_reserved.store(false, std::memory_order_release);
    }
}
#else
// No parameters: native dictation remains available on microphone-only builds.
esp_err_t reset() { return ESP_ERR_NOT_SUPPORTED; }
// No parameters: no simulated or synthesized playback is reported.
Status status() { return {false, false, 0, ESP_ERR_NOT_SUPPORTED}; }
// pcm: Unused because this profile has no speech mixer input.
// frames: Actual received frame count, never silently accepted.
// gain_per_mille: Unused because this profile has no speech mixer input.
// Exception: Always reports ESP_ERR_NOT_SUPPORTED.
esp_err_t enqueue(const uint8_t *, size_t, uint16_t) { return ESP_ERR_NOT_SUPPORTED; }
// discard: No stream exists to retain or retire in this profile.
void finish(bool discard) { (void)discard; }
// No parameters: no conversation speech reservation exists in this profile.
void release() {}
#endif
} // namespace LUNASHELL::voice_reply
