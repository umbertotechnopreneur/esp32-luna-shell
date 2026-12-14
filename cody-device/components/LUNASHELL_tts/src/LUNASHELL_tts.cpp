/* VBWR B
 *
 * Project: ESP32 Luna Shell
 * Repository: https://github.com/umbertotechnopreneur/esp32-luna-shell
 * Creator: Umberto Giacobbi | https://umbertogiacobbi.biz
 *
 * VibeWare: Human intent, AI execution, and plenty of tokens
 * Manifesto: https://umbertogiacobbi.biz/vibeware/manifesto
 *
 * Modified with AI: OpenAI Codex; added VibeWare branding on 2026-10-10.
 * Human guidance: Umberto Giacobbi; requested VibeWare branding.
 *
 * Copyright (c) 2026 Umberto Giacobbi
 *
 * VBWR E */

#include "LUNASHELL_tts.hpp"
#include "LUNASHELL_audio_conversation.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_platform.h"
#include "LUNASHELL_tts_storage.h"
#if CONFIG_LUNASHELL_TTS_DATA_SD
#include "asset_registry.h"
#endif
#include "native_engine.h"
#include "bsp/runtime_cores.h"
#if !CONFIG_LUNASHELL_TTS_ENGINE_PICO
#include "mem_alloc.h"
#endif
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <limits>
#include <mutex>
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"

namespace {
using namespace LUNASHELL;
constexpr char TAG[] = "LUNASHELL_tts";
constexpr size_t kMaximumTextBytes = kSpeechMaximumTextBytes;
static_assert(LUNASHELL_TTS_CORE_ID != LUNASHELL_RENDER_CORE_ID);
static_assert(configNUMBER_OF_CORES == 2, "TTS requires a dedicated non-renderer core");
enum class RequestPurpose : uint8_t { Explicit, ItalianBootTest, CodexEvent };
RequestPurpose s_request_purpose = RequestPurpose::Explicit;
struct RetainedSpeechEvent {
    char event_id[33]{};
    char selected_id[13]{};
    uint64_t revision = 0;
    CodexEventKind kind = CodexEventKind::None;
    CodexEventState state = CodexEventState::None;
};
RetainedSpeechEvent s_speech_event{};
#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
EXT_RAM_BSS_ATTR CodexEventSnapshot s_speech_event_observation{};
uint32_t s_speech_sounds_revision = 0;
#endif
#if CONFIG_LUNASHELL_TTS_BOOT_TEST_ITALIAN
bool s_boot_test_requested;
constexpr int64_t kBootStorageWaitUs = 30000000;
constexpr char kItalianBootText[] = "Ciao questa è una sintesi vocale di test 5 ottobre 2026";
#endif
#if CONFIG_LUNASHELL_TTS_DATA_SD
constexpr SpeechStorage kSpeechStorage = SpeechStorage::Sd;
#else
constexpr SpeechStorage kSpeechStorage = SpeechStorage::Flash;
#endif
std::mutex s_request_mutex;
TaskHandle_t s_worker;
bool s_initialization_attempted;
esp_err_t s_initialization_error = ESP_ERR_INVALID_STATE;
bool s_busy;
// Admission and worker retirement use the same mutex; no caller borrows engine buffers.
bool s_power_off_sealed;
bool s_worker_executing;
esp_err_t s_retirement_error = ESP_OK;
constexpr uint32_t kPowerOffRetirementTimeoutMs = 5000;
uint32_t s_last_id;
uint32_t s_active_id;
std::atomic<uint32_t> s_cancel_id;
SpeechRequest s_request;
// Text is accessed only by cache-enabled admission and the PSRAM speech worker.
EXT_RAM_BSS_ATTR char s_text[kMaximumTextBytes + 1];
SpeechSnapshot s_status;
esp_err_t s_callback_error;
bool s_cancelled;
bool s_suppressed;
bool s_engine_ready;
int s_terminal_engine_error;
std::atomic<esp_err_t> s_publication_error{ESP_OK};
#if CONFIG_LUNASHELL_TTS_DATA_SD
bool s_package_ready;
EXT_RAM_BSS_ATTR uint8_t *s_package_buffers[12]{};
#endif

// bytes: Retired private speech storage to clear after engine ownership ends.
// size: Number of bytes to overwrite.
// Exception: None; performs no allocation or external I/O.
void clear_speech_storage(void *bytes, size_t size)
{
    volatile uint8_t *cursor = static_cast<volatile uint8_t *>(bytes);
    while (size-- != 0) *cursor++ = 0;
}

// language: Stable requested identity; the flash package admits only English.
const char *voice_path(SpeechLanguage language)
{
#if CONFIG_LUNASHELL_TTS_ENGINE_PICO
    return language == SpeechLanguage::English ? "en-GB" : nullptr;
#else
    switch (language) {
    case SpeechLanguage::English: return "/luna-tts/espeak-ng-data/lang/gmw/en";
#if CONFIG_LUNASHELL_TTS_DATA_SD
    case SpeechLanguage::Italian: return "/luna-tts/espeak-ng-data/lang/roa/it";
    case SpeechLanguage::Mandarin: return "/luna-tts/espeak-ng-data/lang/sit/cmn";
    case SpeechLanguage::Cantonese: return "/luna-tts/espeak-ng-data/lang/sit/yue";
#else
    case SpeechLanguage::Italian:
    case SpeechLanguage::Mandarin:
    case SpeechLanguage::Cantonese: return nullptr;
#endif
    }
    return nullptr;
#endif
}

// text: Borrowed caller input with an explicit size, never unbounded strlen.
// bytes: Exact UTF-8 length; NUL, controls, malformed and overlong sequences fail.
bool valid_text(const char *text, size_t bytes)
{
    if (text == nullptr || bytes == 0 || bytes > kMaximumTextBytes) return false;
    size_t offset = 0;
    while (offset < bytes) {
        const uint8_t first = static_cast<uint8_t>(text[offset++]);
        if (first < 0x80) {
            if (first < 0x20 || first == 0x7f) return false;
            continue;
        }
        unsigned continuation;
        uint32_t value;
        uint32_t minimum;
        if (first >= 0xc2 && first <= 0xdf) {
            continuation = 1;
            value = first & 0x1f;
            minimum = 0x80;
        } else if (first >= 0xe0 && first <= 0xef) {
            continuation = 2;
            value = first & 0x0f;
            minimum = 0x800;
        } else if (first >= 0xf0 && first <= 0xf4) {
            continuation = 3;
            value = first & 7;
            minimum = 0x10000;
        } else {
            return false;
        }
        if (continuation > bytes - offset) return false;
        for (unsigned index = 0; index < continuation; ++index) {
            const uint8_t next = static_cast<uint8_t>(text[offset++]);
            if ((next & 0xc0) != 0x80) return false;
            value = (value << 6) | (next & 0x3f);
        }
        if (value < minimum || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff) ||
            (value >= 0x80 && value <= 0x9f)) return false;
    }
    return true;
}

// state: Actual lifecycle transition, never merely an inferred playback outcome.
// error: Original operation result; engine/filesystem causes travel separately.
// Exception: Returns and latches a canonical publication failure.
esp_err_t publish(SpeechState state, esp_err_t error)
{
    s_status.state = state;
    s_status.last_error = error;
    s_status.changed_at_us = esp_timer_get_time();
    const esp_err_t result = DeviceSnapshotService::instance().reportSpeech(s_status);
    if (result != ESP_OK) {
        ESP_LOGE(TAG, "Speech state publication failed (%s)", esp_err_to_name(result));
        s_publication_error.store(result);
    }
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "Speech request %lu state=%u failed (%s, %ld), engine=%ld errno=%ld",
            static_cast<unsigned long>(s_status.request_id), static_cast<unsigned>(state),
            esp_err_to_name(error), static_cast<long>(error), static_cast<long>(s_status.engine_error),
            static_cast<long>(s_status.storage_errno));
    }
    return result;
}

// observation: Receives a coherent aged canonical view, never a sensor-side read.
// Exception: Refuses a reserved conversation speaker, standby, or unavailable SD; normal requests also require allowed clock policy.
esp_err_t read_policy(SpeechObservation &observation)
{
    if (conversation_speech_reserved.load(std::memory_order_acquire)) return ESP_ERR_INVALID_STATE;
    esp_err_t error = DeviceSnapshotService::instance().readSpeechObservation(observation);
    if (error != ESP_OK) return error;
    if (observation.operating_state != DeviceOperatingState::Active) return ESP_ERR_INVALID_STATE;
#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
    if ((s_speech_sounds_revision & 1U) == 0U ||
        LUNASHELL_audio_user_sounds_revision() != s_speech_sounds_revision) return ESP_ERR_INVALID_STATE;
    if (s_request_purpose == RequestPurpose::CodexEvent) {
        CodyOptionsObservation options{};
        error = DeviceSnapshotService::instance().readCodyOptionsObservation(options);
        if (error != ESP_OK) return error;
        if (!options.preferences.synth_voice_valid || options.preferences.synth_voice_error != ESP_OK)
            return options.preferences.synth_voice_error != ESP_OK ? options.preferences.synth_voice_error : ESP_ERR_INVALID_STATE;
        if (!options.preferences.synth_voice_enabled) return ESP_ERR_INVALID_STATE;
        CodexPresenceStatus presence{};
        error = DeviceSnapshotService::instance().readCodexPresenceStatus(presence);
        if (error != ESP_OK) return error;
        if (!presence.codex_link.data_valid || presence.codex_link.data_stale ||
            presence.codex_link.last_error != ESP_OK || !presence.codex_app_open ||
            presence.codex_link_state != CodexLinkState::Connected) return ESP_ERR_INVALID_STATE;
        error = DeviceSnapshotService::instance().readCodexEventObservation(s_speech_event_observation);
        if (error != ESP_OK) return error;
        const auto &event = s_speech_event_observation;
        const bool stale = !event.data_valid || event.data_stale || event.last_error != ESP_OK ||
            (event.expires_at_us > 0 && esp_timer_get_time() >= event.expires_at_us) ||
            event.revision != s_speech_event.revision || event.kind != s_speech_event.kind ||
            event.state != s_speech_event.state || std::strcmp(event.request_id, s_speech_event.event_id) != 0 ||
            std::strcmp(event.selected_id, s_speech_event.selected_id) != 0;
        clear_speech_storage(s_speech_event_observation.reply_speech, sizeof(s_speech_event_observation.reply_speech));
        if (stale) return ESP_ERR_INVALID_STATE;
    }
#endif
    bool boot_test = false;
#if CONFIG_LUNASHELL_TTS_BOOT_TEST_ITALIAN
    boot_test = s_request_purpose == RequestPurpose::ItalianBootTest;
#endif
    // Only the explicitly enabled diagnostic phrase may run before clock sync
    // or in quiet hours. Normal API requests retain their existing policy.
    if (!boot_test && clock_cue_policy(observation.clock) != ClockCuePolicy::Allowed) {
        return ESP_ERR_INVALID_STATE;
    }
#if CONFIG_LUNASHELL_TTS_DATA_SD
    const auto &storage = observation.storage;
    if (!storage.mounted || !storage.card_response_verified || storage.poisoned ||
        !storage.data_valid || storage.data_stale || storage.last_error != ESP_OK) {
        return storage.last_error == ESP_OK ? ESP_ERR_INVALID_STATE : storage.last_error;
    }
#endif
    return ESP_OK;
}

// No parameters: data ownership transfers only after every manifest hash succeeds.
// Exception: SD/package/PSRAM failures preserve their cause and free only unmapped buffers.
esp_err_t prepare_package()
{
#if CONFIG_LUNASHELL_TTS_DATA_SD
    if (luna_tts_asset_count != 12) return ESP_ERR_INVALID_SIZE;
    lunashell_tts_storage_file_t files[12]{};
    esp_err_t error = ESP_OK;
    for (size_t index = 0; index < luna_tts_asset_count; ++index) {
        auto &asset = luna_tts_assets[index];
        if (!s_package_ready) {
            s_package_buffers[index] = static_cast<uint8_t *>(heap_caps_malloc(asset.size,
                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            if (s_package_buffers[index] == nullptr) {
                error = ESP_ERR_NO_MEM;
                break;
            }
        }
        files[index] = {asset.path, s_package_buffers[index], asset.size, asset.sha256};
    }
    int io_errno = 0;
    if (error == ESP_OK) error = LUNASHELL_storage_load_tts(files, luna_tts_asset_count, s_package_ready, &io_errno);
    s_status.storage_errno = io_errno;
    if (error != ESP_OK) {
        if (!s_package_ready) {
            for (auto &buffer : s_package_buffers) { heap_caps_free(buffer); buffer = nullptr; }
        }
        return error;
    }
    for (size_t index = 0; index < luna_tts_asset_count; ++index) {
        luna_tts_assets[index].data = s_package_buffers[index];
    }
    // The engine borrows mapped data until restart; no free or hot-swap is admitted.
    s_package_ready = true;
#endif
    return ESP_OK;
}

// No parameters. Revalidates the active utterance before accepting or submitting PCM.
esp_err_t check_speech_policy()
{
    if (s_cancel_id.load() == s_status.request_id) {
        s_cancelled = true;
        return ESP_ERR_INVALID_STATE;
    }
    SpeechObservation observation;
    const auto error = read_policy(observation);
    if (error != ESP_OK) s_suppressed = true;
    return error;
}

#if CONFIG_LUNASHELL_TTS_ENGINE_PICO
// Pico's PCM arrives in small bursts. Buffer the complete greeting when it
// fits in 256 KiB (about eight seconds at 16 kHz) and batch longer replies.
constexpr size_t kPicoPrefetchFrames = 128U * 1024U;
constexpr size_t kPicoWriteFrames = 640;
constexpr int64_t kPicoYieldIntervalUs = 20'000;
struct PicoPlayback {
    int16_t *prefetch = nullptr;
    size_t prefetch_frames = 0;
    int16_t batch[kPicoWriteFrames]{};
    size_t batch_frames = 0;
    int64_t next_policy_check_us = 0;
    bool stream_open = false;
};
PicoPlayback s_pico_playback;

// No parameters. Takes the normal mixer path after the first PCM is ready.
esp_err_t begin_pico_playback()
{
    auto error = check_speech_policy();
    if (error == ESP_OK) {
        error = LUNASHELL_audio_begin_speech(s_status.sample_rate_hz, s_status.request_id,
            s_request.volume_percent);
        s_pico_playback.stream_open = error == ESP_OK;
    }
    return error;
}

// samples: Complete or final partial batch of the active utterance.
// frames: Exact sample count. The mixer makes its own copy before returning.
esp_err_t write_pico_pcm(const int16_t *samples, size_t frames)
{
    if (frames > UINT32_MAX - s_status.pcm_samples) return ESP_ERR_INVALID_SIZE;
    auto error = check_speech_policy();
    if (error == ESP_OK) error = LUNASHELL_audio_write_speech(samples, frames, s_status.request_id);
    if (error != ESP_OK) return error;
    const bool first_pcm = s_status.pcm_samples == 0;
    s_status.pcm_samples += static_cast<uint32_t>(frames);
    return first_pcm ? publish(SpeechState::Playing, ESP_OK) : ESP_OK;
}

// No parameters. Releases the bounded prefetch buffer after copying its PCM.
esp_err_t play_pico_prefetch()
{
    auto &playback = s_pico_playback;
    esp_err_t error = ESP_OK;
    for (size_t offset = 0; offset < playback.prefetch_frames && error == ESP_OK;) {
        const size_t frames = std::min(kPicoWriteFrames, playback.prefetch_frames - offset);
        error = write_pico_pcm(playback.prefetch + offset, frames);
        offset += frames;
    }
    heap_caps_free(playback.prefetch);
    playback.prefetch = nullptr;
    playback.prefetch_frames = 0;
    return error;
}

// samples: Short borrowed Pico PCM, or null on an intermediate synthesis step.
// count: Exact PCM frames generated on this step.
// events: Unused by Pico.
// Exception: Reports cancellation and canonical policy, engine or mixer failures.
int consume_pico_pcm(short *samples, int count, void *events)
{
    (void)events;
    auto &playback = s_pico_playback;
    const int64_t now = esp_timer_get_time();
    if (now >= playback.next_policy_check_us || s_cancel_id.load() == s_status.request_id) {
        s_callback_error = check_speech_policy();
        if (s_callback_error != ESP_OK) return 1;
        playback.next_policy_check_us = now + kPicoYieldIntervalUs;
        // Give system owners time on this core without a sleep for every tiny Pico block.
        vTaskDelay(1);
    }
    if (count == 0) return 0;
    if (samples == nullptr || count < 0 || static_cast<size_t>(count) > kPicoWriteFrames) {
        s_callback_error = ESP_ERR_INVALID_SIZE;
        return 1;
    }
    const auto frames = static_cast<size_t>(count);
    if (playback.prefetch && playback.batch_frames == 0 &&
        frames <= kPicoPrefetchFrames - playback.prefetch_frames) {
        std::memcpy(playback.prefetch + playback.prefetch_frames, samples, frames * sizeof(int16_t));
        playback.prefetch_frames += frames;
        return 0;
    }
    const size_t head = std::min(frames, kPicoWriteFrames - playback.batch_frames);
    std::memcpy(playback.batch + playback.batch_frames, samples, head * sizeof(int16_t));
    playback.batch_frames += head;
    if (playback.batch_frames != kPicoWriteFrames) return 0;

    if (!playback.stream_open) s_callback_error = begin_pico_playback();
    if (s_callback_error == ESP_OK && playback.prefetch) s_callback_error = play_pico_prefetch();
    if (s_callback_error == ESP_OK) s_callback_error = write_pico_pcm(playback.batch, playback.batch_frames);
    playback.batch_frames = frames - head;
    std::memcpy(playback.batch, samples + head, playback.batch_frames * sizeof(int16_t));
    return s_callback_error == ESP_OK ? 0 : 1;
}

// No parameters. Retires the engine before playing a completely buffered utterance.
int retire_pico_speech_engine()
{
    if (!s_engine_ready) return 0;
    s_engine_ready = false;
    const int retirement = luna_tts_pico_retire();
    if (retirement != 0) {
        s_terminal_engine_error = retirement;
        if (s_status.engine_error == 0) s_status.engine_error = retirement;
    }
    return retirement;
}

// No parameters. Synthesizes one request and retires any acquired mixer session.
esp_err_t execute_pico_speech()
{
    auto &playback = s_pico_playback;
    playback = {};
    auto error = publish(SpeechState::Synthesizing, ESP_OK);
    if (error == ESP_OK) {
        playback.prefetch = static_cast<int16_t *>(heap_caps_malloc(kPicoPrefetchFrames * sizeof(int16_t),
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        const int result = luna_tts_engine_synthesize(voice_path(s_request.language), s_text,
            s_request.text_bytes + 1, s_request.words_per_minute, s_request.pitch,
            s_request.pitch_range, consume_pico_pcm);
        s_status.engine_error = result;
        error = s_callback_error != ESP_OK ? s_callback_error :
            result == ENOMEM ? ESP_ERR_NO_MEM : static_cast<esp_err_t>(result);
    }
    const int retirement = retire_pico_speech_engine();
    if (error == ESP_OK && retirement != 0) error = static_cast<esp_err_t>(retirement);
    if (error == ESP_OK && !playback.stream_open) {
        error = playback.prefetch_frames != 0 || playback.batch_frames != 0 ?
            begin_pico_playback() : ESP_ERR_INVALID_RESPONSE;
    }
    if (error == ESP_OK && playback.prefetch) error = play_pico_prefetch();
    if (error == ESP_OK && playback.batch_frames != 0) {
        error = write_pico_pcm(playback.batch, playback.batch_frames);
    }
    if (error == ESP_OK) error = check_speech_policy();
    if (playback.stream_open) error = LUNASHELL_audio_end_speech(s_status.request_id, error);
    heap_caps_free(playback.prefetch);
    playback = {};
    return error;
}
#else
// samples: Borrowed synchronous engine PCM; no pointer survives this callback.
// count: Actual sample count; zero/null denotes an engine event, never speaker completion.
// events: Opaque upstream event list, unused by this service.
// Exception: Stops synthesis on cancellation, policy, transport or publication errors.
int consume_pcm(short *samples, int count, void *events)
{
    (void)events;
    s_callback_error = check_speech_policy();
    if (s_callback_error != ESP_OK) return 1;
    if (samples == nullptr || count == 0) return 0;
    if (count < 0 || static_cast<uint32_t>(count) > UINT32_MAX - s_status.pcm_samples) {
        s_callback_error = ESP_ERR_INVALID_SIZE;
        return 1;
    }
    s_callback_error = LUNASHELL_audio_write_speech(samples, static_cast<size_t>(count), s_status.request_id);
    if (s_callback_error != ESP_OK) return 1;
    s_status.pcm_samples += static_cast<uint32_t>(count);
    s_callback_error = publish(SpeechState::Playing, ESP_OK);
    // Let other owners run between bounded engine blocks without queueing PCM.
    vTaskDelay(1);
    return s_callback_error == ESP_OK ? 0 : 1;
}
#endif

// state: Terminal result from the sole worker, published before accepting another request.
// error: Original operation cause; a late cancellation never overwrites a real failure.
// Exception: Canonical publication failure remains latched for subsequent admissions.
void finish_request(SpeechState state, esp_err_t error)
{
#if CONFIG_LUNASHELL_TTS_ENGINE_PICO
    const int retirement = retire_pico_speech_engine();
    if (retirement != 0 && error == ESP_OK) {
        state = SpeechState::Failed;
        error = static_cast<esp_err_t>(retirement);
    }
#endif
    std::lock_guard<std::mutex> lock(s_request_mutex);
    if (s_cancel_id.load() == s_status.request_id && error == ESP_OK) {
        state = SpeechState::Cancelled;
        error = ESP_ERR_INVALID_STATE;
    }
    const esp_err_t publication_error = publish(state, error);
    // Explicit cancellation is an expected terminal outcome, not a failed shutdown.
    // Other engine/storage/transport errors remain available to the power owner.
    s_retirement_error = publication_error != ESP_OK ? publication_error :
        state == SpeechState::Cancelled && error == ESP_ERR_INVALID_STATE ? ESP_OK : error;
    clear_speech_storage(s_text, sizeof(s_text));
    clear_speech_storage(&s_speech_event, sizeof(s_speech_event));
#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
    clear_speech_storage(&s_speech_event_observation, sizeof(s_speech_event_observation));
#endif
    s_request = {};
    s_busy = false;
    s_active_id = 0;
}

#if CONFIG_LUNASHELL_TTS_BOOT_TEST_ITALIAN
// No parameters: waits only for the canonical storage owner's initial mount report.
// Exception: Returns cancellation, power, publication, actual mount errors or a bounded timeout.
esp_err_t wait_for_boot_storage()
{
    esp_err_t error = publish(SpeechState::WaitingForStorage, ESP_OK);
    if (error != ESP_OK) return error;
    const int64_t deadline = esp_timer_get_time() + kBootStorageWaitUs;
    for (;;) {
        if (s_cancel_id.load() == s_status.request_id) {
            s_cancelled = true;
            return ESP_ERR_INVALID_STATE;
        }
        SpeechObservation observation;
        error = DeviceSnapshotService::instance().readSpeechObservation(observation);
        if (error != ESP_OK) return error;
        if (observation.operating_state != DeviceOperatingState::Active) {
            s_suppressed = true;
            return ESP_ERR_INVALID_STATE;
        }
        const auto &storage = observation.storage;
        if (storage.mount_outcome != StorageMountOutcome::NotAttempted || storage.poisoned) {
            // A completed failed mount is terminal for this one-shot request.
            // No card insertion retry, format request or alternate medium is admitted.
            return read_policy(observation);
        }
        if (storage.last_attempt_at_us > 0 && storage.last_error != ESP_OK &&
            storage.last_error != ESP_ERR_INVALID_STATE) {
            return storage.last_error;
        }
        if (esp_timer_get_time() >= deadline) return ESP_ERR_TIMEOUT;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}
#endif

// No parameters: sole worker serializes the non-reentrant engine and mixer stream.
// Exception: Pico arena exhaustion and absent SD can be retried explicitly.
void execute_request()
{
    s_callback_error = ESP_OK;
    s_cancelled = false;
    s_suppressed = false;
    esp_err_t error = ESP_OK;
#if CONFIG_LUNASHELL_TTS_BOOT_TEST_ITALIAN
    if (s_request_purpose == RequestPurpose::ItalianBootTest) {
        error = wait_for_boot_storage();
        if (error != ESP_OK) {
            const SpeechState state = s_cancelled ? SpeechState::Cancelled :
                s_suppressed ? SpeechState::Suppressed : SpeechState::Failed;
            finish_request(state, error);
            return;
        }
    }
#endif
    SpeechObservation observation;
    error = read_policy(observation);
    if (error == ESP_OK && s_cancel_id.load() == s_status.request_id) {
        s_cancelled = true;
        error = ESP_ERR_INVALID_STATE;
    }
    if (error != ESP_OK) {
        finish_request(s_cancelled ? SpeechState::Cancelled : SpeechState::Suppressed, error);
        return;
    }
    if (s_terminal_engine_error != 0) {
        s_status.engine_error = s_terminal_engine_error;
        error = s_terminal_engine_error == ENOMEM ? ESP_ERR_NO_MEM :
            static_cast<esp_err_t>(s_terminal_engine_error);
        finish_request(SpeechState::Failed, error);
        return;
    }
    error = publish(SpeechState::Preparing, ESP_OK);
    if (error == ESP_OK) error = prepare_package();
    if (error == ESP_OK && !s_engine_ready) {
        const int result = s_terminal_engine_error != 0 ? s_terminal_engine_error : luna_tts_engine_initialize();
        s_status.engine_error = result;
        if (result != 0) {
#if CONFIG_LUNASHELL_TTS_ENGINE_PICO
            // Pico releases its partial arena on failure. A later request may have enough PSRAM.
            if (result != ENOMEM) s_terminal_engine_error = result;
#else
            s_terminal_engine_error = result;
#endif
            error = result == ENOMEM ? ESP_ERR_NO_MEM : static_cast<esp_err_t>(result);
        } else {
            s_engine_ready = true;
        }
    }
    if (error != ESP_OK) {
        finish_request(SpeechState::Failed, error);
        return;
    }
    s_status.sample_rate_hz = static_cast<uint32_t>(luna_tts_engine_sample_rate());
    error = read_policy(observation);
    if (s_cancel_id.load() == s_status.request_id) {
        s_cancelled = true;
        error = ESP_ERR_INVALID_STATE;
    }
    if (error != ESP_OK) {
        finish_request(s_cancelled ? SpeechState::Cancelled : SpeechState::Suppressed, error);
        return;
    }
#if CONFIG_LUNASHELL_TTS_ENGINE_PICO
    error = execute_pico_speech();
#else
    error = LUNASHELL_audio_begin_speech(s_status.sample_rate_hz, s_status.request_id, s_request.volume_percent);
    if (error != ESP_OK) {
        finish_request(SpeechState::Failed, error);
        return;
    }
    error = publish(SpeechState::Synthesizing, ESP_OK);
    if (error == ESP_OK) {
        const int result = luna_tts_engine_synthesize(voice_path(s_request.language), s_text,
            s_request.text_bytes + 1, s_request.words_per_minute, s_request.pitch,
            s_request.pitch_range, consume_pcm);
        s_status.engine_error = result;
        error = s_callback_error != ESP_OK ? s_callback_error :
            result == 0 ? ESP_OK : result == ENOMEM ? ESP_ERR_NO_MEM : static_cast<esp_err_t>(result);
        if (luna_espeak_poisoned()) s_terminal_engine_error = result;
    }
    if (s_cancel_id.load() == s_status.request_id && error == ESP_OK) {
        s_cancelled = true;
        error = ESP_ERR_INVALID_STATE;
    }
    error = LUNASHELL_audio_end_speech(s_status.request_id, error);
#endif
    const SpeechState state = s_cancelled ? SpeechState::Cancelled : s_suppressed ? SpeechState::Suppressed :
        error == ESP_OK ? SpeechState::Completed : SpeechState::Failed;
    finish_request(state, error);
}

// context: Unused; all engine calls and PCM ownership belong to this single worker.
void speech_worker(void *context)
{
    (void)context;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        {
            std::lock_guard<std::mutex> lock(s_request_mutex);
            if (!s_busy) continue;
            s_worker_executing = true;
            s_status = {};
            s_status.storage = kSpeechStorage;
            s_status.request_id = s_active_id;
            s_status.language = s_request.language;
        }
        execute_request();
        {
            std::lock_guard<std::mutex> lock(s_request_mutex);
            // Only this point proves that engine, PCM cleanup and terminal publication returned.
            s_worker_executing = false;
        }
    }
}
// request: Explicit validated UTF-8 request; a private bounded copy is made on admission.
// request_id: Receives stable identity only after successful queue publication/notification.
// purpose: Private identity; only the fixed boot diagnostic may bypass clock policy.
// Exception: Returns rejected input, unsupported language, busy, lifecycle or publication failure.
esp_err_t admit_speech(const SpeechRequest &request, uint32_t &request_id, RequestPurpose purpose,
    const SpeechEventIdentity *event = nullptr)
{
    request_id = 0;
    esp_err_t error = ESP_OK;
    if (!valid_text(request.text, request.text_bytes) || request.words_per_minute < 80 ||
        request.words_per_minute > 450 || request.pitch > 100 || request.pitch_range > 100 ||
        !request.volume_percent || request.volume_percent > 100) {
        error = ESP_ERR_INVALID_ARG;
    } else if (voice_path(request.language) == nullptr) {
        error = ESP_ERR_NOT_SUPPORTED;
    }
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "Speech input rejected: language=%u bytes=%u rate=%u pitch=%u range=%u (%s)",
            static_cast<unsigned>(request.language), static_cast<unsigned>(request.text_bytes),
            static_cast<unsigned>(request.words_per_minute), static_cast<unsigned>(request.pitch),
            static_cast<unsigned>(request.pitch_range), esp_err_to_name(error));
        return error;
    }
    if (purpose == RequestPurpose::CodexEvent &&
        (event == nullptr || event->event_id == nullptr || event->selected_id == nullptr || event->revision == 0 ||
         strnlen(event->event_id, sizeof(s_speech_event.event_id)) == 0 ||
         strnlen(event->event_id, sizeof(s_speech_event.event_id)) >= sizeof(s_speech_event.event_id) ||
         strnlen(event->selected_id, sizeof(s_speech_event.selected_id)) >= sizeof(s_speech_event.selected_id) ||
         !((event->kind == CodexEventKind::Question &&
            (event->state == CodexEventState::Pending || event->state == CodexEventState::Delivered)) ||
           (event->kind == CodexEventKind::ReplyReady && event->state == CodexEventState::Pending))))
        return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> lock(s_request_mutex);
    if (conversation_speech_reserved.load(std::memory_order_acquire)) {
        ESP_LOGE(TAG, "Speech admission rejected: conversation has priority (%s)", esp_err_to_name(ESP_ERR_NOT_FINISHED));
        return ESP_ERR_NOT_FINISHED;
    }
    if (s_power_off_sealed) {
        ESP_LOGE(TAG, "Speech admission rejected: power-off sealed (%s)", esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
#if CONFIG_LUNASHELL_TTS_BOOT_TEST_ITALIAN
    if (purpose == RequestPurpose::ItalianBootTest) {
        if (s_boot_test_requested) {
            ESP_LOGE(TAG, "Italian boot speech rejected: already requested this boot");
            return ESP_ERR_INVALID_STATE;
        }
        s_boot_test_requested = true;
    }
#endif
    if (!s_initialization_attempted) error = ESP_ERR_NOT_FINISHED;
    else if (s_initialization_error != ESP_OK) error = s_initialization_error;
    else if (s_worker == nullptr || s_last_id == UINT32_MAX) error = ESP_ERR_INVALID_STATE;
    else if (s_busy || s_worker_executing) error = ESP_ERR_NOT_FINISHED;
    else if (s_publication_error.load() != ESP_OK) error = s_publication_error.load();
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "Speech admission rejected (%s)", esp_err_to_name(error));
        return error;
    }
    s_request_purpose = purpose;
#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
    s_speech_sounds_revision = LUNASHELL_audio_user_sounds_revision();
#endif
    s_speech_event = {};
    if (purpose == RequestPurpose::CodexEvent) {
        std::strcpy(s_speech_event.event_id, event->event_id);
        std::strcpy(s_speech_event.selected_id, event->selected_id);
        s_speech_event.revision = event->revision;
        s_speech_event.kind = event->kind;
        s_speech_event.state = event->state;
    }
    s_request = request;
    memcpy(s_text, request.text, request.text_bytes);
    s_text[request.text_bytes] = 0;
    s_request.text = s_text;
    s_active_id = ++s_last_id;
    s_cancel_id.store(0);
    s_busy = true;
    s_retirement_error = ESP_OK;
    SpeechSnapshot queued;
    queued.storage = kSpeechStorage;
    queued.state = SpeechState::Queued;
    queued.language = request.language;
    queued.request_id = s_active_id;
    queued.last_error = ESP_OK;
    queued.changed_at_us = esp_timer_get_time();
    error = DeviceSnapshotService::instance().reportSpeech(queued);
    if (error == ESP_OK && xTaskNotifyGive(s_worker) != pdPASS) error = ESP_FAIL;
    if (error != ESP_OK) {
        s_busy = false;
        s_active_id = 0;
        s_publication_error.store(error);
        ESP_LOGE(TAG, "Speech queue publication/notification failed (%s)", esp_err_to_name(error));
        // The worker was never admitted. Publish the retained failure locally.
        s_status = queued;
        publish(SpeechState::Failed, error);
        return error;
    }
    request_id = s_active_id;
    return ESP_OK;
}

}

namespace LUNASHELL {
// No parameters: starts silently and leaves engine/data allocations lazy.
// Exception: Publishes and returns optional startup worker/allocation errors.
esp_err_t initialize_speech()
{
    std::lock_guard<std::mutex> lock(s_request_mutex);
    if (s_initialization_attempted) return s_initialization_error;
    s_initialization_attempted = true;
    s_status.storage = kSpeechStorage;
    s_initialization_error = publish(SpeechState::Idle, ESP_OK);
#if CONFIG_LUNASHELL_BUILD_ENABLE_POWER_INPUTS
    if (s_initialization_error == ESP_OK) {
        s_initialization_error = LUNASHELL_power_manager_register_speech_shutdown(set_speech_power_off_sealed);
    }
#endif
    if (s_initialization_error == ESP_OK && xTaskCreatePinnedToCoreWithCaps(speech_worker, "LunaSpeech",
        CONFIG_LUNASHELL_TTS_STACK_BYTES, nullptr, 3, &s_worker, LUNASHELL_TTS_CORE_ID,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
        s_worker = nullptr;
        s_initialization_error = ESP_ERR_NO_MEM;
    }
    if (s_initialization_error != ESP_OK) {
        publish(SpeechState::Unavailable, s_initialization_error);
    } else {
        ESP_LOGI(TAG, "Speech worker pinned to core %d; renderer core %d",
                 LUNASHELL_TTS_CORE_ID, LUNASHELL_RENDER_CORE_ID);
    }
    return s_initialization_error;
}

// request: Explicit validated UTF-8 input; normal quiet-time policy always applies.
// request_id: Receives admitted request identity, not a playback completion claim.
// Exception: Returns original validation, lifecycle, busy or publication error.
esp_err_t request_speech(const SpeechRequest &request, uint32_t &request_id)
{
    return admit_speech(request, request_id, RequestPurpose::Explicit);
}

// request: Validated Codex question or answer text, copied on admission.
// event: Canonical event identity copied and revalidated for every PCM callback.
// request_id: Receives the exact admitted request identity.
// Exception: Returns the original input, lifecycle or publication failure.
esp_err_t request_codex_speech(const SpeechRequest &request, const SpeechEventIdentity &event, uint32_t &request_id)
{
    return admit_speech(request, request_id, RequestPurpose::CodexEvent, &event);
}

// No parameters: invalidates the exact active Codex request without touching explicit speech.
// Exception: None; cancellation is asynchronous and checked by the speech worker.
void cancel_codex_speech()
{
    std::lock_guard<std::mutex> lock(s_request_mutex);
    if (s_busy && s_request_purpose == RequestPurpose::CodexEvent) {
        s_cancel_id.store(s_active_id, std::memory_order_release);
    }
}

#if CONFIG_LUNASHELL_TTS_BOOT_TEST_ITALIAN
// No parameters: submits the fixed Italian diagnostic once after mandatory startup.
// Exception: Returns original admission error; startup may continue after this optional failure.
esp_err_t request_boot_speech_test()
{
    SpeechRequest request;
    request.language = SpeechLanguage::Italian;
    request.text = kItalianBootText;
    request.text_bytes = sizeof(kItalianBootText) - 1;
    uint32_t request_id = 0;
    const esp_err_t error = admit_speech(request, request_id, RequestPurpose::ItalianBootTest);
    if (error == ESP_OK) {
        ESP_LOGI(TAG, "Italian boot speech queued: request=%lu; execution core=%d",
                 static_cast<unsigned long>(request_id), LUNASHELL_TTS_CORE_ID);
    }
    return error;
}
#endif

// sealed: True seals admission and waits for cancelled work; false reopens only after retirement.
// Exception: Returns a real terminal operation/publication error or timeout, retaining the seal on failure.
esp_err_t set_speech_power_off_sealed(bool sealed)
{
    {
        std::lock_guard<std::mutex> lock(s_request_mutex);
        if (!sealed) {
            if (s_busy || s_worker_executing) {
                ESP_LOGE(TAG, "Speech admission reopen rejected: worker not retired (%s)",
                    esp_err_to_name(ESP_ERR_INVALID_STATE));
                return ESP_ERR_INVALID_STATE;
            }
            s_power_off_sealed = false;
            return ESP_OK;
        }
        s_power_off_sealed = true;
        if (!s_busy && !s_worker_executing) {
            // An earlier request's failure remains canonical history, not outstanding owned work.
            const esp_err_t error = s_publication_error.load(std::memory_order_acquire);
            if (error != ESP_OK) {
                ESP_LOGE(TAG, "Speech shutdown publication unavailable (%s)", esp_err_to_name(error));
            }
            return error;
        }
        if (s_busy) s_cancel_id.store(s_active_id, std::memory_order_release);
    }
    const TickType_t started_at = xTaskGetTickCount();
    for (;;) {
        {
            std::lock_guard<std::mutex> lock(s_request_mutex);
            if (!s_busy && !s_worker_executing) {
                if (s_retirement_error != ESP_OK) {
                    ESP_LOGE(TAG, "Speech power-off retirement failed (%s)", esp_err_to_name(s_retirement_error));
                }
                return s_retirement_error;
            }
        }
        if (xTaskGetTickCount() - started_at >= pdMS_TO_TICKS(kPowerOffRetirementTimeoutMs)) {
            // A stalled engine/storage call still owns its buffers; never delete its task or fake ACK.
            ESP_LOGE(TAG, "Speech power-off retirement timed out (%s)", esp_err_to_name(ESP_ERR_TIMEOUT));
            return ESP_ERR_TIMEOUT;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

// request_id: Exact active request identity; a later request is never cancelled accidentally.
// Exception: Returns unknown or completed identities; cancellation admission is not completion.
esp_err_t cancel_speech(uint32_t request_id)
{
    std::lock_guard<std::mutex> lock(s_request_mutex);
    if (request_id == 0 || !s_busy || request_id != s_active_id) {
        ESP_LOGE(TAG, "Speech cancellation rejected: request=%lu", static_cast<unsigned long>(request_id));
        return ESP_ERR_INVALID_STATE;
    }
    s_cancel_id.store(request_id);
    return ESP_OK;
}
} // namespace LUNASHELL
