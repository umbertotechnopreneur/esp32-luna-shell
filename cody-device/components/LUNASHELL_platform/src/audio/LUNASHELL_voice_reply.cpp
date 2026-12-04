#include "LUNASHELL_voice_reply.hpp"
#include "LUNASHELL_platform.h"
#include "LUNASHELL_clock.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include <mutex>

namespace LUNASHELL::voice_reply {
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
namespace {
struct Block {
    int16_t samples[kBlockFrames]{};
    size_t frames = 0;
};
constexpr size_t kCapacity = 3;
EXT_RAM_BSS_ATTR Block s_blocks[kCapacity];
std::mutex s_lock;
TaskHandle_t s_task = nullptr;
size_t s_read = 0, s_count = 0;
uint32_t s_request = 0, s_retired = 0;
bool s_active = false, s_closing = false;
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
                error = output_allowed();
                if (!opened && error == ESP_OK) {
                    error = LUNASHELL_audio_begin_speech(16000, request);
                    opened = error == ESP_OK;
                }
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
            {
                std::lock_guard<std::mutex> guard(s_lock);
                s_error = error;
                s_retired = error == ESP_OK ? submitted : 0;
                s_active = s_closing = false;
                s_count = s_read = 0;
            }
            if (error != ESP_OK) ESP_LOGE("Cody_voice_reply", "Play or retire reply: %s", esp_err_to_name(error));
            submitted = 0;
            opened = false;
            break;
        }
    }
}
} // namespace

// No parameters: a new network response cannot displace an active codec owner.
esp_err_t reset()
{
    const auto policy = output_allowed();
    if (policy != ESP_OK) return policy;
    std::lock_guard<std::mutex> guard(s_lock);
    if (s_active) return ESP_ERR_NOT_FINISHED;
    s_error = ESP_OK;
    s_retired = 0;
    return ESP_OK;
}

// No parameters: returns the exact last successful DMA-retired response length.
Status status()
{
    std::lock_guard<std::mutex> guard(s_lock);
    return {s_active, s_count < kCapacity && !s_closing && s_error == ESP_OK, s_retired, s_error};
}

// pcm: Borrowed authenticated mono PCM16LE.
// frames: Number of source frames. The network thread never blocks on playback.
// Exception: Reports task allocation, backpressure or the preserved codec error.
esp_err_t enqueue(const uint8_t *pcm, size_t frames)
{
    if (!pcm || !frames || frames > kBlockFrames) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> guard(s_lock);
    if (s_error != ESP_OK) return s_error;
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
    for (size_t i = 0; i < frames; ++i)
        block.samples[i] = static_cast<int16_t>(uint16_t(pcm[2*i]) | (uint16_t(pcm[2*i+1]) << 8));
    ++s_count;
    xTaskNotifyGive(s_task);
    return ESP_OK;
}

// discard: Forget network-owned frames while the mixer retires its bounded prefix.
void finish(bool discard)
{
    std::lock_guard<std::mutex> guard(s_lock);
    if (!s_active) return;
    s_closing = true;
    if (discard) s_count = 0;
    xTaskNotifyGive(s_task);
}
#else
// No parameters: notes and native dictation remain available on microphone-only builds.
esp_err_t reset() { return ESP_ERR_NOT_SUPPORTED; }
// No parameters: no simulated or synthesized playback is reported.
Status status() { return {false, false, 0, ESP_ERR_NOT_SUPPORTED}; }
// pcm: Unused because this profile has no speech mixer input.
// frames: Actual received frame count, never silently accepted.
esp_err_t enqueue(const uint8_t *pcm, size_t frames) { (void)pcm; (void)frames; return ESP_ERR_NOT_SUPPORTED; }
// discard: No stream exists to retain or retire in this profile.
void finish(bool discard) { (void)discard; }
#endif
} // namespace LUNASHELL::voice_reply
