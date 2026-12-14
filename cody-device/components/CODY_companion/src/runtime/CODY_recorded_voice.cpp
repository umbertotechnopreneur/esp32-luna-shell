/* Copyright (c) 2026 Umberto Giacobbi */
#include "CODY_recorded_voice.hpp"

#if defined(ESP_PLATFORM) || (defined(CODY_HOST_SIMULATOR) && CONFIG_LUNA_SHELL_CODY_STANDALONE)
#include "CODY_recorded_voice_client.hpp"
#include "CODY_audio_mix.hpp"
#include "CODY_listen_filters.hpp"
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
#include "CODY_audio_test.hpp"
#include "CODY_pet_audio.hpp"
#endif
#include "CODY_live_barge_in.hpp"
#include "CODY_standalone_profile.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_platform.h"
#include "esp_attr.h"
#include "LUNASHELL_recorded_voice.hpp"
#include "LUNASHELL_voice_reply.hpp"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#ifdef ESP_PLATFORM
#include "mbedtls/platform_util.h"
#else
static void mbedtls_platform_zeroize(void *data, size_t bytes)
{
    auto *out = static_cast<volatile unsigned char *>(data);
    while (bytes--) *out++ = 0;
}
#endif
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
#include "LUNASHELL_tts.hpp"
#endif

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>

namespace CODY {
namespace {
using Phase = RecordedVoicePhase;
namespace output = LUNASHELL::voice_reply;

constexpr auto kSampleRate = LUNASHELL::recorded_voice::kSampleRateHz;
constexpr size_t kMaxFrames = kSampleRate * kRecordedVoiceLimitMs / 1000;
constexpr size_t kMinFrames = kSampleRate * 200 / 1000;
constexpr TickType_t kPoll = pdMS_TO_TICKS(20);
enum class Job { Intro, Preview, Transcribe, ReplyAudio, ReplyText, Live };
std::mutex s_lock;
RecordedVoiceView s_view;
uint32_t s_generation = 0;
int16_t *s_audio = nullptr;
size_t s_frames = 0;
bool s_worker_running = false;
bool s_source_bound = false;
Job s_job = Job::Transcribe;
Phase s_preview_return = Phase::Draft;
bool s_preview_stop = false;
constexpr size_t kWakeOverlap = kSampleRate * 320 / 1000;
EXT_RAM_BSS_ATTR int16_t s_wake_overlap[kWakeOverlap];
size_t s_wake_head = 0, s_wake_frames = 0;
bool s_wake_armed = false;
size_t s_live_head = 0;
bool s_live_input_taken = false;
int64_t s_live_speech_us = 0;
esp_err_t s_live_input_error = ESP_OK;
LiveBargeIn s_barge;

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// This buffer has no path to the network client, draft, or wake-word overlap.
constexpr unsigned kTestSeconds = 10;
constexpr size_t kTestFrames = kSampleRate * kTestSeconds;
AudioTestState s_test;
int16_t *s_test_audio = nullptr;
size_t s_test_frames = 0;
int64_t s_test_deadline = 0;
bool s_test_stop = false;
bool s_test_erase = false;

// No parameters. Called under s_lock only when the playback reader has retired.
// Exception: None. The buffer is never persisted.
void erase_test_audio()
{
    if (s_test_audio) {
        mbedtls_platform_zeroize(s_test_audio, s_test_frames * sizeof(*s_test_audio));
        std::free(s_test_audio);
    }
    s_test_audio = nullptr;
    s_test_frames = 0;
    s_test = {};
}

// error: Original source failure, or ESP_OK on manual/automatic stop. Caller holds s_lock.
// Exception: None. Reject an empty or interrupted input instead of offering stale audio.
void finish_test_capture(esp_err_t error)
{
    s_test.phase = AudioTestPhase::Idle;
    s_test.ready = error == ESP_OK && s_test_frames > 0;
    s_test.error = !s_test_frames && error == ESP_OK ? ESP_ERR_TIMEOUT : error;
    if (s_test.ready && !s_test.tenths) s_test.tenths = 1;
}
#endif

void cut_live_reply()
{
    // Caller holds s_lock, so no further block from this socket can enter the mixer.
    const auto keep = s_barge.keep_after_cut(s_frames);
    s_live_head = (s_live_head + s_frames - keep) % kMaxFrames;
    s_frames = keep;
    s_live_input_taken = false;
    s_view.phase = Phase::LiveConnecting;
    s_view.resuming_live = true;
    s_view.announcing = false;
    output::finish(true);
}

void clear_audio()
{
    if (s_audio) {
        const auto frames_to_erase = s_view.mode == RecordedVoiceMode::Live ? kMaxFrames : s_frames;
        mbedtls_platform_zeroize(s_audio, frames_to_erase * sizeof(*s_audio));
        std::free(s_audio);
    }
    s_audio = nullptr;
    s_frames = 0;
}

// No parameters. The caller holds the state mutex.
// Exception: None.
void clear_text()
{
    if (s_view.text[0] == '\0') return;
    mbedtls_platform_zeroize(s_view.text, sizeof(s_view.text));
    ++s_view.text_revision;
}

// text: NUL-terminated text within the view capacity, owned by the caller.
// size: Validated byte count excluding the terminator.
// Exception: None. The caller holds the state mutex.
void replace_text(const char *text, size_t size)
{
    if (std::strcmp(s_view.text, text) == 0) return;
    mbedtls_platform_zeroize(s_view.text, sizeof(s_view.text));
    std::memcpy(s_view.text, text, size);
    ++s_view.text_revision;
}

bool current(uint32_t generation)
{
    return generation != 0 && s_view.generation == generation;
}

// Borrowed AFE frames are copied into a bounded volatile draft. This runs on the AFE task.
void push_ring(int16_t *ring, size_t capacity, size_t head, size_t used,
    const int16_t *samples, size_t count)
{
    const size_t tail = (head + used) % capacity;
    const auto first = std::min(count, capacity - tail);
    std::memcpy(ring + tail, samples, first * sizeof(*samples));
    if (count > first) std::memcpy(ring, samples + first, (count - first) * sizeof(*samples));
}

// frames: Borrowed 16 kHz mono AFE block.
// count: Number of samples in the block.
// speech: Voice activity flag.
// Exception: None. Test capture copies only its remaining capacity and skips all other consumers.
void accept_samples(const int16_t *frames, size_t count, bool speech)
{
    std::lock_guard<std::mutex> lock(s_lock);
    if (!count) return;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_test.phase != AudioTestPhase::Idle) {
        if (s_test.phase == AudioTestPhase::Recording) {
            const bool expired = esp_timer_get_time() >= s_test_deadline;
            if (!expired) {
                const auto take = std::min(count, kTestFrames - s_test_frames);
                std::memcpy(s_test_audio + s_test_frames, frames, take * sizeof(*frames));
                s_test_frames += take;
                s_test.tenths = static_cast<uint8_t>(s_test_frames * 10U / kSampleRate);
            }
            if (expired || s_test_frames == kTestFrames) finish_test_capture(ESP_OK);
        }
        return;
    }
#endif
    if (s_wake_armed && s_view.phase == Phase::Idle) {
        const auto take = std::min(count, kWakeOverlap);
        const auto drop = s_wake_frames + take > kWakeOverlap ? s_wake_frames + take - kWakeOverlap : 0;
        s_wake_head = (s_wake_head + drop) % kWakeOverlap;
        s_wake_frames -= drop;
        push_ring(s_wake_overlap, kWakeOverlap, s_wake_head, s_wake_frames, frames + count - take, take);
        s_wake_frames += take;
    }
    if (s_audio && (s_view.phase == Phase::LiveConnecting || s_view.phase == Phase::Live)) {
        if (speech) s_live_speech_us = esp_timer_get_time();
        if (s_live_input_error != ESP_OK) return;
        const auto take = std::min(count, kMaxFrames - s_frames);
        push_ring(s_audio, kMaxFrames, s_live_head, s_frames, frames, take);
        s_frames += take;
        if (take != count) s_live_input_error = ESP_ERR_INVALID_SIZE;
        else if (s_barge.observe(speech, take)) cut_live_reply();
        return;
    }
    if (s_view.phase != Phase::Recording || !s_audio) return;
    const auto take = std::min(count, kMaxFrames - s_frames);
    std::memcpy(s_audio + s_frames, frames, take * sizeof(*frames));
    s_frames += take;
    s_view.elapsed_ms = static_cast<uint16_t>(s_frames * 1000 / kSampleRate);
    if (s_frames == kMaxFrames) s_view.phase = Phase::Draft;
}

// Never send a partial capture after the microphone owner stops or reports unusable PCM.
void audio_unavailable()
{
    std::lock_guard<std::mutex> lock(s_lock);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_test.phase == AudioTestPhase::Recording) finish_test_capture(ESP_ERR_NOT_SUPPORTED);
#endif
    s_wake_head = s_wake_frames = 0;
    mbedtls_platform_zeroize(s_wake_overlap, sizeof(s_wake_overlap));
    if (s_view.phase == Phase::LiveConnecting || s_view.phase == Phase::Live)
        s_live_input_error = ESP_ERR_NOT_SUPPORTED;
    if (s_view.phase != Phase::Recording) return;
    s_view.phase = Phase::Error;
    s_view.error = ESP_ERR_NOT_SUPPORTED;
    clear_audio();
}

struct Operation {
    uint32_t generation = 0;
    bool reserved = false;
    bool muted = false;
    bool preview = false;
    bool played = false;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    bool local_test = false;
#endif
    uint16_t playback_gain = output::kUnityGain;
};

// context: Active playback operation.
// Exception: None. Local tests use a separate stop flag.
bool cancelled(void *context)
{
    const auto &op = *static_cast<const Operation *>(context);
    std::lock_guard<std::mutex> lock(s_lock);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (op.local_test) return s_test_stop;
#endif
    return !current(op.generation) || (op.preview && s_preview_stop);
}

// op: Active operation.
// Exception: None. A test cannot change conversation state.
void publish_playback(const Operation &op)
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (op.local_test) return;
#endif
    if (!output::status().playing) return;
    std::lock_guard<std::mutex> lock(s_lock);
    if (!current(op.generation)) return;
    if (op.preview) s_view.announcing = true;
    else s_view.phase = Phase::Speaking;
}

bool speaker_muted()
{
    LUNASHELL::CodyOptionsObservation options{};
    return LUNASHELL::DeviceSnapshotService::instance().readCodyOptionsObservation(options) == ESP_OK &&
        options.preferences.playback_volume_valid && options.preferences.playback_volume_percent == 0;
}

// context: Playback operation with its gain fixed for the entire utterance.
// frames: Borrowed mono PCM at 16 kHz.
// count: Number of source frames to enqueue without dropping samples.
// Exception: Preserves cancellation, admission and mixer timeout errors.
esp_err_t play(void *context, const int16_t *frames, size_t count)
{
    auto &op = *static_cast<Operation *>(context);
    if (cancelled(&op)) return ESP_ERR_INVALID_STATE;
    if (op.muted) return ESP_OK;
    int64_t deadline = esp_timer_get_time() + 5000000;
    while (!op.reserved) {
        if (cancelled(&op)) return ESP_ERR_INVALID_STATE;
        if (speaker_muted()) {
            op.muted = true;
            return ESP_OK;
        }
        const auto error = output::reset();
        if (error == ESP_ERR_INVALID_STATE) {
            op.muted = true;
            return ESP_OK;
        }
        if (error == ESP_OK) {
            op.reserved = true;
            deadline = esp_timer_get_time() + 5000000;
            break;
        }
        if (error != ESP_ERR_NOT_FINISHED) return error;
        if (esp_timer_get_time() >= deadline) return ESP_ERR_TIMEOUT;
        // A stopped preview may still own the codec tail. Wait on the mixer, never resend the request.
        vTaskDelay(kPoll);
    }
    while (count) {
        if (cancelled(&op)) return ESP_ERR_INVALID_STATE;
        const auto block = std::min(count, output::kBlockFrames);
        const auto error = output::enqueue(reinterpret_cast<const uint8_t *>(frames), block, op.playback_gain);
        publish_playback(op);
        if (error == ESP_OK) {
            count -= block;
            frames += block;
            deadline = esp_timer_get_time() + 5000000;
        } else if (error == ESP_ERR_NOT_FINISHED && esp_timer_get_time() < deadline) {
            vTaskDelay(kPoll);
        } else {
            return error == ESP_ERR_NOT_FINISHED ? ESP_ERR_TIMEOUT : error;
        }
    }
    return ESP_OK;
}

esp_err_t retire_playback(Operation &op, esp_err_t error)
{
    if (!op.reserved) return error;
    if (error == ESP_OK) {
        output::finish(false);
        const int64_t deadline = esp_timer_get_time() + 5000000;
        while (output::status().active && !cancelled(&op) && esp_timer_get_time() < deadline) {
            publish_playback(op);
            vTaskDelay(kPoll);
        }
        const auto status = output::status();
        if (cancelled(&op)) error = ESP_ERR_INVALID_STATE;
        else if (status.active) error = ESP_ERR_TIMEOUT;
        else if (status.error != ESP_OK) error = status.error;
        else op.played = status.retired_frames > 0;
    }
    output::release();
    return error;
}

bool wifi_ready()
{
    LUNASHELL::HardwareStatus status{};
    return LUNASHELL::DeviceSnapshotService::instance().readHardwareStatus(status) == ESP_OK &&
        status.wifi.connection_state_valid && status.wifi.connected && status.wifi.ip_acquired;
}

// op: Current recording owner and cancellation generation.
// name: User-selected name for the optional local greeting.
// Exception: Muted or unavailable speech leaves recording usable.
esp_err_t introduce(Operation &op, const char *name)
{
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
    if (speaker_muted() || cancelled(&op)) return ESP_OK;
    char cue[80]{};
    const int length = std::snprintf(cue, sizeof(cue), "I'm %s. I'm listening.", name);
    if (length <= 0 || static_cast<size_t>(length) >= sizeof(cue)) return ESP_ERR_INVALID_SIZE;
    LUNASHELL::SpeechRequest request{};
    request.language = LUNASHELL::SpeechLanguage::English;
    request.text = cue;
    request.text_bytes = static_cast<size_t>(length);
    uint32_t id = 0;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (request_local_voice(request, id) != ESP_OK) return ESP_OK;
#else
    if (LUNASHELL::request_speech(request, id) != ESP_OK) return ESP_OK;
#endif
    auto &snapshots = LUNASHELL::DeviceSnapshotService::instance();
    const auto deadline = esp_timer_get_time() + 7500000;
    while (!cancelled(&op) && esp_timer_get_time() < deadline) {
        LUNASHELL::SpeechObservation view{};
        if (snapshots.readSpeechObservation(view) == ESP_OK && view.speech.request_id == id) {
            using State = LUNASHELL::SpeechState;
            const auto state = view.speech.state;
            if (state == State::Completed || state == State::Cancelled || state == State::Suppressed ||
                state == State::Failed || state == State::Unavailable) {
                // Let the local speaker's tail settle before admitting microphone samples.
                vTaskDelay(pdMS_TO_TICKS(150));
                return ESP_OK;
            }
            if (state == State::Playing) {
                std::lock_guard<std::mutex> lock(s_lock);
                if (current(op.generation)) s_view.announcing = true;
            }
        }
        vTaskDelay(kPoll);
    }
    (void)LUNASHELL::cancel_speech(id);
    return cancelled(&op) ? ESP_ERR_INVALID_STATE : ESP_ERR_TIMEOUT;
#else
    (void)op;
    (void)name;
    return ESP_OK;
#endif
}

// audio: Immutable mono draft held by the current worker.
// frames: Length of the admitted draft in samples.
// maximum: User-selected normalization ceiling, in thousandths.
// Exception: None. Near-silence and loud drafts stay at unity.
uint16_t draft_playback_gain(const int16_t *audio, size_t frames, uint16_t maximum)
{
    constexpr int32_t kTargetPeak = 16384; // -6 dBFS leaves mixer headroom.
    constexpr int32_t kQuietFloor = 96;    // Avoid amplifying near-silent input.
    int32_t peak = 0;
    for (size_t i = 0; i < frames; ++i) {
        const int32_t sample = audio[i];
        peak = std::max(peak, sample < 0 ? -sample : sample);
    }
    if (peak < kQuietFloor || peak >= kTargetPeak) return output::kUnityGain;
    return static_cast<uint16_t>(std::min<int32_t>(
        maximum, kTargetPeak * output::kUnityGain / peak));
}

// op: Current preview operation and cancellation owner.
// audio: Immutable mono draft; transcription and Send share the original samples.
// frames: Exact duration of the draft in samples.
// Exception: Preserves cancellation, muted output and mixer errors.
esp_err_t replay_draft(Operation &op, const int16_t *audio, size_t frames)
{
    op.preview = true;
    LUNASHELL::CodyAudioMixSnapshot mix{};
    auto error = read_audio_mix(PreferenceId::ListenLevel, mix);
    if (error != ESP_OK) return error;
    const auto filters_error = mix.errors[audio_mix_index(PreferenceId::ListenBoost) / mix.kBankSize];
    if (filters_error != ESP_OK) return filters_error;
    const auto level = mix.values[audio_mix_index(PreferenceId::ListenLevel)];
    if (!level) return kRecordedVoicePlaybackMuted;
    const auto boost = mix.values[audio_mix_index(PreferenceId::ListenBoost)];
    const auto maximum = static_cast<uint16_t>(output::kUnityGain << boost);
    const auto automatic = boost ? draft_playback_gain(audio, frames, maximum) : output::kUnityGain;
    op.playback_gain = static_cast<uint16_t>(automatic * level / 100U);
    ListenFilters filters(mix.values[audio_mix_index(PreferenceId::ListenLowCut)],
        mix.values[audio_mix_index(PreferenceId::ListenPresence)], mix.values[audio_mix_index(PreferenceId::ListenHighCut)]);
    int16_t copy[160];
    while (frames && error == ESP_OK && !op.muted) {
        const auto count = std::min<size_t>(frames, 160);
        for (size_t i = 0; i < count; ++i) copy[i] = filters.apply(audio[i]);
        error = play(&op, copy, count);
        frames -= count;
        audio += count;
    }
    mbedtls_platform_zeroize(copy, sizeof(copy));
    if (op.muted) return kRecordedVoicePlaybackMuted;
    return retire_playback(op, error);
}

struct LiveAudio {
    static constexpr size_t capacity = kSampleRate * sizeof(int16_t) * 2;
    Operation &operation;
    uint8_t *pcm = nullptr;
    size_t head = 0;
    size_t count = 0;
    int64_t last_audio = 0;
    bool draining = false;
    int64_t audible_until = 0;
    bool ready = false;


    ~LiveAudio()
    {
        if (!pcm) return;
        mbedtls_platform_zeroize(pcm, capacity);
        heap_caps_free(pcm);
    }
};

bool live_cancelled(void *context)
{
    auto &live = *static_cast<LiveAudio *>(context);
    return cancelled(&live.operation);
}

size_t consume_live(void *context, int16_t *out, size_t capacity)
{
    const auto &live = *static_cast<LiveAudio *>(context);
    std::lock_guard<std::mutex> lock(s_lock);
    if (!current(live.operation.generation) || s_live_input_error != ESP_OK) return 0;
    const auto count = std::min(s_barge.sendable(s_frames), capacity);
    const auto first = std::min(count, kMaxFrames - s_live_head);
    std::memcpy(out, s_audio + s_live_head, first * sizeof(*out));
    if (count > first) std::memcpy(out + first, s_audio, (count - first) * sizeof(*out));
    s_live_head = (s_live_head + count) % kMaxFrames;
    s_frames -= count;
    s_live_input_taken = s_live_input_taken || count != 0;
    return count;
}

esp_err_t queue_live(void *context, const uint8_t *pcm, size_t bytes, bool voiced)
{
    auto &live = *static_cast<LiveAudio *>(context);
    {
        std::lock_guard<std::mutex> lock(s_lock);
        if (!current(live.operation.generation)) return ESP_ERR_INVALID_STATE;
        if (s_barge.pending()) return RecordedVoiceClient::kLiveInterrupted;
    }
    const auto now = esp_timer_get_time();
    if (voiced) live.last_audio = now;
    else if (!live.last_audio || now - live.last_audio >= 300000) return ESP_OK;
    if (live.operation.muted) return ESP_OK;
    if (bytes > live.capacity - live.count) return ESP_ERR_INVALID_SIZE;
    const auto tail = (live.head + live.count) % live.capacity;
    const auto first = std::min(bytes, live.capacity - tail);
    std::memcpy(live.pcm + tail, pcm, first);
    if (bytes > first) std::memcpy(live.pcm, pcm + first, bytes - first);
    live.count += bytes;
    return ESP_OK;
}

// context: Current Live operation and its bounded output queue.
// Exception: Preserves cancellation, capture, transport and playback errors.
esp_err_t service_live(void *context)
{
    auto &live = *static_cast<LiveAudio *>(context);
    auto &op = live.operation;
    const auto now = esp_timer_get_time();
    int64_t speech_us = 0;
    {
        std::lock_guard<std::mutex> lock(s_lock);
        if (!current(op.generation)) return ESP_ERR_INVALID_STATE;
        if (s_live_input_error != ESP_OK) return s_live_input_error;
        if (s_barge.pending()) return RecordedVoiceClient::kLiveInterrupted;
        speech_us = s_live_speech_us;
    }
    if (live.count && !op.reserved) {
        if (op.muted || speaker_muted()) op.muted = true;
        else {
            const auto error = output::reset();
            if (error == ESP_ERR_NOT_FINISHED) return ESP_OK;
            if (error == ESP_ERR_INVALID_STATE) op.muted = true;
            else if (error != ESP_OK) return error;
            else op.reserved = true;
        }
    }
    if (op.muted) live.count = 0;
    if (op.reserved) {
        std::lock_guard<std::mutex> lock(s_lock);
        if (!current(op.generation)) return ESP_ERR_INVALID_STATE;
        if (s_barge.pending()) return RecordedVoiceClient::kLiveInterrupted;
        const auto status = output::status();
        if (status.error != ESP_OK) return status.error;
        if (status.playing) live.audible_until = now + 120000;
        s_barge.set_output(status.playing || (status.active && now < live.audible_until));
        s_view.announcing = status.playing;
        if (!status.active) live.draining = false;
        if (live.count && status.writable && !live.draining) {
            const auto bytes = std::min({live.count, live.capacity - live.head, output::kBlockFrames * sizeof(int16_t)});
            const auto error = output::enqueue(live.pcm + live.head, bytes / sizeof(int16_t), op.playback_gain);
            if (error == ESP_OK) {
                live.head = (live.head + bytes) % live.capacity;
                live.count -= bytes;
            } else if (error != ESP_ERR_NOT_FINISHED) return error;
        }
        if (!live.count && status.active && !live.draining && now - live.last_audio >= 300000) {
            output::finish(false);
            live.draining = true;
        }

    }
    if (op.muted) {
        std::lock_guard<std::mutex> lock(s_lock);
        if (current(op.generation)) s_view.error = kRecordedVoicePlaybackMuted;
    }
    if (now - std::max(speech_us, live.last_audio) >= 20000000 &&
        !live.count && (!op.reserved || !output::status().active)) return ESP_ERR_NOT_FINISHED;
    return ESP_OK;
}

void ready_live(void *context)
{
    auto &live = *static_cast<LiveAudio *>(context);

    std::lock_guard<std::mutex> lock(s_lock);
    if (current(live.operation.generation)) {
        live.ready = true;
        s_barge = {};
        s_view.phase = Phase::Live;
        s_view.resuming_live = false;
        s_live_speech_us = esp_timer_get_time();
    }
}

esp_err_t run_live(Operation &operation, const char *name)
{
    if (cancelled(&operation)) return ESP_ERR_INVALID_STATE;
    if (!wifi_ready()) (void)LUNASHELL_wifi_expedite_reconnect();
    const auto deadline = esp_timer_get_time() + 8000000;
    while (!cancelled(&operation) && esp_timer_get_time() < deadline) {
        {
            std::lock_guard<std::mutex> lock(s_lock);
            if (s_live_input_error != ESP_OK) return s_live_input_error;
        }
        if (wifi_ready() && std::time(nullptr) >= 1704067200) {
            LiveAudio live{operation};
            live.pcm = static_cast<uint8_t *>(heap_caps_malloc(LiveAudio::capacity, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
            if (!live.pcm) return ESP_ERR_NO_MEM;
            const RecordedVoiceClient::LiveCallbacks stream{{&live, live_cancelled, nullptr},
                consume_live, queue_live, service_live, ready_live};
            RecordedVoiceClient::LiveHistory history{};
            const auto call_deadline = esp_timer_get_time() + 300LL * 1000000;
            bool resumed = false;
            esp_err_t error;
            do {
                live.ready = false;
                error = RecordedVoiceClient::live(name, history, resumed, call_deadline, stream);
                {
                    std::lock_guard<std::mutex> lock(s_lock);
                    // If the old socket failed while a deliberate cut was arriving, honor the cut.
                    // A replacement which never became ready must still report its own failure.
                    if (current(operation.generation) && live.ready && s_barge.pending())
                        error = RecordedVoiceClient::kLiveInterrupted;
                }
                if (operation.reserved) output::release();
                operation.reserved = false;
                live.head = live.count = 0;
                live.last_audio = live.audible_until = 0;
                live.draining = false;
                resumed = true;
                if (cancelled(&operation)) {
                    error = ESP_ERR_INVALID_STATE;
                    break;
                }
                if (esp_timer_get_time() >= call_deadline && error == RecordedVoiceClient::kLiveInterrupted) {
                    error = ESP_OK;
                    break;
                }
            } while (error == RecordedVoiceClient::kLiveInterrupted);
            mbedtls_platform_zeroize(&history, sizeof(history));
            return error;
        }
        vTaskDelay(pdMS_TO_TICKS(60));
    }
    return ESP_ERR_INVALID_STATE;
}

// No parameters. The worker holds the state mutex and owns the pending PCM ring.
// Exception: None. Only initialized samples are moved.
void make_live_draft_contiguous()
{
    if (!s_live_head) return;
    const auto first = std::min(s_frames, kMaxFrames - s_live_head);
    const auto remainder = s_frames - first;
    // Move the end segment beside the wrapped segment before rotating the valid samples.
    if (remainder != s_live_head)
        std::memmove(s_audio + remainder, s_audio + s_live_head, first * sizeof(*s_audio));
    if (remainder)
        std::rotate(s_audio, s_audio + remainder, s_audio + s_frames);
    s_live_head = 0;
}

// Unused task argument. The worker captures source levels once per admitted job.
// Exception: Retains the operation failure and any recoverable draft in the view.
void worker(void *)
{
    Operation op{};
    Job job;
    const int16_t *audio;
    size_t frames;
    char text[kRecordedVoiceTextCapacity]{};
    char answer[kRecordedVoiceTextCapacity]{};
    {
        std::lock_guard<std::mutex> lock(s_lock);
        op.generation = s_generation;
        job = s_job;
        audio = s_audio;
        frames = s_frames;
        if (current(op.generation) && job == Job::ReplyText) std::memcpy(text, s_view.text, sizeof(text));
    }

    esp_err_t error = ESP_ERR_INVALID_STATE;
    const RecordedVoiceClient::Callbacks callbacks{&op, cancelled, play};
    StandaloneProfile profile{};
    (void)read_standalone_profile(profile);
    if (job == Job::Live || job == Job::ReplyAudio || job == Job::ReplyText) {
        const auto id = job == Job::Live ? PreferenceId::LiveLevel : PreferenceId::ReplyLevel;
        LUNASHELL::CodyAudioMixSnapshot mix{};
        const auto settings_error = read_audio_mix(id, mix);
        op.playback_gain = settings_error == ESP_OK ? mix.values[audio_mix_index(id)] * 10U : 0;
        op.muted = op.playback_gain == 0;
    }
    if (job == Job::Live) {
        error = run_live(op, profile.name);
    } else if (job == Job::Intro) {
        error = introduce(op, profile.name);
    } else if (job == Job::Preview) {
        error = replay_draft(op, audio, frames);
    } else if (!cancelled(&op) && wifi_ready()) {
        if (job == Job::Transcribe) {
            error = RecordedVoiceClient::transcribe(audio, frames, answer, sizeof(answer), callbacks);
        } else {
            const bool speech = job == Job::ReplyAudio;
            error = RecordedVoiceClient::reply(speech ? audio : nullptr, speech ? frames : 0,
                speech ? nullptr : text, profile.name, answer, sizeof(answer), callbacks);
            error = retire_playback(op, error);
        }
    }
    {
        std::lock_guard<std::mutex> lock(s_lock);
        if (current(op.generation)) {
            s_view.announcing = false;
            if (job == Job::Live) {
                s_view.error = error;
                s_view.resuming_live = false;
                if (error != ESP_OK && !s_live_input_taken && s_frames >= kMinFrames) {
                    make_live_draft_contiguous();
                    s_view.elapsed_ms = static_cast<uint16_t>(s_frames * 1000 / kSampleRate);
                    s_view.phase = Phase::Draft;
                } else {
                    clear_audio();
                    s_view.phase = error == ESP_OK ? Phase::Idle : Phase::Error;
                    if (error == ESP_OK) s_view.generation = 0;
                }
            } else if (job == Job::Intro) {
                if (error == ESP_OK && !LUNASHELL::recorded_voice::source_available())
                    error = ESP_ERR_NOT_SUPPORTED;
                s_view.error = error;
                s_view.phase = error == ESP_OK ? Phase::Recording : Phase::Error;
                if (error != ESP_OK) clear_audio();
            } else if (job == Job::Preview) {
                s_view.phase = s_preview_return;
                s_view.error = s_preview_stop ? ESP_OK : error;
                s_preview_stop = false;
            } else if (error == ESP_OK && (answer[0] || op.played)) {
                if (!answer[0]) std::strcpy(answer, "Reply played.");
                replace_text(answer, std::strlen(answer));
                s_view.error = ESP_OK;
                s_view.phase = job == Job::Transcribe ? Phase::Transcript : Phase::Answer;
                if (job != Job::Transcribe) clear_audio();
            } else if (job == Job::ReplyText) {
                s_view.error = error == ESP_OK ? ESP_ERR_INVALID_RESPONSE : error;
                s_view.phase = Phase::Transcript;
            } else {
                s_view.error = error == ESP_OK ? ESP_ERR_INVALID_RESPONSE : error;
                s_view.phase = Phase::Draft;
            }
        } else {
            clear_audio();
        }
        s_worker_running = false;
    }
    mbedtls_platform_zeroize(text, sizeof(text));
    mbedtls_platform_zeroize(answer, sizeof(answer));
#ifdef ESP_PLATFORM
    vTaskDelete(nullptr);
#endif
}

// job: User operation to admit under the state mutex.
// Exception: Reject busy or failed admission. No automatic retry can duplicate a submission.
esp_err_t queue_job(Job job)
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_test.phase != AudioTestPhase::Idle) return ESP_ERR_NOT_FINISHED;
#endif
    if (s_worker_running) return ESP_ERR_NOT_FINISHED;
    const auto previous = s_view.phase;
    s_job = job;
    s_worker_running = true;
    s_view.error = ESP_OK;
    switch (job) {
    case Job::Intro: s_view.phase = Phase::Introducing; break;
    case Job::Preview: s_view.phase = Phase::Previewing; break;
    case Job::Live: s_view.phase = Phase::LiveConnecting; break;
    case Job::Transcribe: s_view.phase = Phase::Transcribing; break;
    case Job::ReplyAudio: case Job::ReplyText: s_view.phase = Phase::Sending; break;
    }
    if (xTaskCreate(worker, "CODY_record", job == Job::Live ? 14336 : 10240, nullptr, 3, nullptr) == pdPASS) return ESP_OK;
    s_worker_running = false;
    s_view.phase = previous;
    return s_view.error = ESP_ERR_NO_MEM;
}

// Keep UTF-8 byte-for-byte when possible. Reject malformed sequences and invisible-only edits.
bool valid_text(const char *text, size_t length)
{
    if (!text || !length || length >= kRecordedVoiceTextCapacity) return false;
    bool visible = false;
    for (size_t i = 0; i < length;) {
        const auto first = static_cast<uint8_t>(text[i++]);
        if (first < 0x80) {
            if (first != ' ' && first != '\t' && first != '\r' && first != '\n') {
                if (first < 0x20 || first == 0x7f) return false;
                visible = true;
            }
            continue;
        }
        const unsigned follows = first >= 0xc2 && first <= 0xdf ? 1 :
            first >= 0xe0 && first <= 0xef ? 2 : first >= 0xf0 && first <= 0xf4 ? 3 : 0;
        if (!follows || follows > length - i) return false;
        const auto second = static_cast<uint8_t>(text[i]);
        if ((first == 0xe0 && second < 0xa0) || (first == 0xed && second >= 0xa0) ||
            (first == 0xf0 && second < 0x90) || (first == 0xf4 && second >= 0x90)) return false;
        for (unsigned n = 0; n < follows; ++n)
            if ((static_cast<uint8_t>(text[i++]) & 0xc0) != 0x80) return false;
        visible = true;
    }
    return visible;
}
} // namespace

// view: Default-initialized or retained caller snapshot whose text matches its revision.
// Exception: None. The owning mutex covers both the state and changed text.
void read_recorded_voice(RecordedVoiceView &view)
{
    std::lock_guard<std::mutex> lock(s_lock);
    if (view.text_revision != s_view.text_revision)
        std::memcpy(view.text, s_view.text, sizeof(view.text));
    static_cast<RecordedVoiceState &>(view) = s_view;
}

static void bind_recording_source()
{
    if (s_source_bound) return;
    const LUNASHELL::recorded_voice::Source source{accept_samples, audio_unavailable};
    LUNASHELL::recorded_voice::bind_source(source);
    s_source_bound = true;
}

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
// Unused task parameter. The state lock pins the test clip until this worker exits.
// Exception: Reports mixer and policy failures through the isolated test snapshot.
static void play_audio_test(void *)
{
    Operation op{};
    op.local_test = true;
    bool chime;
    const int16_t *audio;
    size_t frames;
    {
        std::lock_guard<std::mutex> lock(s_lock);
        chime = s_test.phase == AudioTestPhase::Chime;
        audio = s_test_audio;
        frames = s_test_frames;
    }
    esp_err_t error;
    if (chime) {
        PetAudioClip clip{};
        error = pet_audio_clip(PetCue::BootDing, clip);
        if (error == ESP_OK) error = play(&op, clip.samples, clip.sample_count);
        error = retire_playback(op, error);
    } else {
        error = replay_draft(op, audio, frames);
    }
    {
        std::lock_guard<std::mutex> lock(s_lock);
        s_test.phase = AudioTestPhase::Idle;
        s_test.error = s_test_stop ? ESP_OK : op.muted ? kRecordedVoicePlaybackMuted : error;
        if (s_test_erase) erase_test_audio();
        s_test_erase = s_test_stop = false;
    }
#ifdef ESP_PLATFORM
    vTaskDelete(nullptr);
#endif
}

// No parameters. Exception: None. Stop even when the last source block never arrived.
AudioTestState read_audio_test()
{
    std::lock_guard<std::mutex> lock(s_lock);
    if (s_test.phase == AudioTestPhase::Recording && esp_timer_get_time() >= s_test_deadline)
        finish_test_capture(ESP_OK);
    return s_test;
}

// phase: Requested local audio operation.
// Exception: Reports admission errors to the view.
void start_audio_test(AudioTestPhase phase)
{
    std::lock_guard<std::mutex> lock(s_lock);
    if (s_test.phase != AudioTestPhase::Idle || phase == AudioTestPhase::Idle) return;
    if (s_worker_running || (s_view.phase != Phase::Idle && s_view.phase != Phase::Draft &&
        s_view.phase != Phase::Transcript && s_view.phase != Phase::Answer && s_view.phase != Phase::Error)) {
        s_test.error = ESP_ERR_NOT_FINISHED;
        return;
    }
    if (phase == AudioTestPhase::Recording) {
        bind_recording_source();
        if (!LUNASHELL::recorded_voice::source_available()) {
            s_test.error = ESP_ERR_NOT_SUPPORTED;
            return;
        }
        if (!s_test_audio) s_test_audio = static_cast<int16_t *>(heap_caps_malloc(
            kTestFrames * sizeof(*s_test_audio), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!s_test_audio) {
            s_test.error = ESP_ERR_NO_MEM;
            return;
        }
        mbedtls_platform_zeroize(s_test_audio, s_test_frames * sizeof(*s_test_audio));
        s_test_frames = 0;
        s_test_deadline = esp_timer_get_time() + kTestSeconds * 1000000LL;
        s_test = {};
        s_test.phase = phase;
        return;
    }
    if (phase == AudioTestPhase::Playing && !s_test.ready) return;
    s_test.phase = phase;
    s_test.error = ESP_OK;
    if (xTaskCreate(play_audio_test, "CODY_test", 6144, nullptr, 3, nullptr) != pdPASS) {
        s_test.phase = AudioTestPhase::Idle;
        s_test.error = ESP_ERR_NO_MEM;
    }
}

// erase: Clear the clip on standby once the last playback reader has stopped.
// Exception: None. The normal draft and review worker are independent.
void stop_audio_test(bool erase)
{
    std::lock_guard<std::mutex> lock(s_lock);
    if (s_test.phase == AudioTestPhase::Recording) finish_test_capture(ESP_OK);
    if (s_test.phase != AudioTestPhase::Idle) {
        s_test_stop = true;
        s_test_erase |= erase;
    } else if (erase) erase_test_audio();
    else s_test.error = ESP_OK;
}
#endif

void arm_recorded_voice_wake(bool enabled)
{
    std::lock_guard<std::mutex> lock(s_lock);
    if (enabled) bind_recording_source();
    if (s_wake_armed && !enabled) {
        s_wake_frames = s_wake_head = 0;
        mbedtls_platform_zeroize(s_wake_overlap, sizeof(s_wake_overlap));
    }
    s_wake_armed = enabled;
}

// mode: Conversation mode chosen on Home.
// after_wake_word: Include the armed overlap in the first live block.
// Exception: Reject an unknown mode or overlapping work and preserve source and allocation errors.
esp_err_t begin_recorded_voice(RecordedVoiceMode mode, bool after_wake_word)
{
    if (mode != RecordedVoiceMode::Review && mode != RecordedVoiceMode::Live) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> lock(s_lock);
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (s_test.phase != AudioTestPhase::Idle) return ESP_ERR_NOT_FINISHED;
#endif
    if (s_worker_running || (s_view.phase != Phase::Idle && s_view.phase != Phase::Answer &&
        s_view.phase != Phase::Error)) return ESP_ERR_NOT_FINISHED;
    bind_recording_source();
    clear_audio();
    clear_text();
    if (++s_generation == 0) ++s_generation;
    s_view.generation = s_generation;
    s_view.mode = mode;
    s_view.elapsed_ms = 0;
    s_view.phase = Phase::Error;
    if (!LUNASHELL::recorded_voice::source_available()) return s_view.error = ESP_ERR_NOT_SUPPORTED;
    s_audio = static_cast<int16_t *>(heap_caps_malloc(kMaxFrames * sizeof(*s_audio), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!s_audio) return s_view.error = ESP_ERR_NO_MEM;
    s_view.announcing = false;
    if (mode == RecordedVoiceMode::Live) {
        s_live_head = 0;
        s_live_input_taken = false;
        s_barge = {};
        s_live_input_error = ESP_OK;
        s_live_speech_us = esp_timer_get_time();
        if (after_wake_word && s_wake_frames) {
            const auto first = std::min(s_wake_frames, kWakeOverlap - s_wake_head);
            std::memcpy(s_audio, s_wake_overlap + s_wake_head, first * sizeof(*s_audio));
            if (s_wake_frames > first)
                std::memcpy(s_audio + first, s_wake_overlap, (s_wake_frames - first) * sizeof(*s_audio));
            s_frames = s_wake_frames;
        }
        s_wake_frames = s_wake_head = 0;
        mbedtls_platform_zeroize(s_wake_overlap, sizeof(s_wake_overlap));
        const auto error = queue_job(Job::Live);
        if (error != ESP_OK) clear_audio();
        return error;
    }
    const auto error = queue_job(Job::Intro);
    if (error != ESP_OK) clear_audio();
    return error;
}

// generation: Current recording or local preview to stop.
// Exception: Reject stale generations, incompatible phases and recordings below the minimum size.
esp_err_t stop_recorded_voice(uint32_t generation)
{
    std::unique_lock<std::mutex> lock(s_lock);
    if (!current(generation)) return ESP_ERR_INVALID_STATE;
    if (s_view.phase == Phase::Previewing) {
        s_preview_stop = true;
        lock.unlock();
        output::release();
        return ESP_OK;
    }
    if (s_view.phase == Phase::Draft) return ESP_OK; // Recording reached its cap and awaits a deliberate Send.
    if (s_view.phase != Phase::Recording) return ESP_ERR_INVALID_STATE;
    if (s_frames < kMinFrames) {
        clear_audio();
        s_view.phase = Phase::Error;
        return s_view.error = ESP_ERR_INVALID_SIZE;
    }
    s_view.phase = Phase::Draft;
    return ESP_OK;
}

esp_err_t play_recorded_voice(uint32_t generation)
{
    std::lock_guard<std::mutex> lock(s_lock);
    if (!current(generation) || !s_audio || s_frames < kMinFrames ||
        (s_view.phase != Phase::Draft && s_view.phase != Phase::Transcript)) return ESP_ERR_INVALID_STATE;
    s_preview_return = s_view.phase;
    s_preview_stop = false;
    return queue_job(Job::Preview);
}

esp_err_t transcribe_recorded_voice(uint32_t generation)
{
    std::lock_guard<std::mutex> lock(s_lock);
    if (!current(generation) || s_view.phase != Phase::Draft || !s_audio) return ESP_ERR_INVALID_STATE;
    return queue_job(Job::Transcribe);
}

esp_err_t send_recorded_voice(uint32_t generation)
{
    std::lock_guard<std::mutex> lock(s_lock);
    if (!current(generation)) return ESP_ERR_INVALID_STATE;
    if (s_view.phase == Phase::Draft && s_audio) return queue_job(Job::ReplyAudio);
    if (s_view.phase == Phase::Transcript && s_view.text[0]) return queue_job(Job::ReplyText);
    return ESP_ERR_INVALID_STATE;
}

esp_err_t edit_recorded_voice(uint32_t generation, const char *text)
{
    const size_t length = text ? strnlen(text, kRecordedVoiceTextCapacity) : 0;
    if (!valid_text(text, length)) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> lock(s_lock);
    if (!current(generation) || s_view.phase != Phase::Transcript || s_worker_running) return ESP_ERR_INVALID_STATE;
    replace_text(text, length);
    s_view.error = ESP_OK;
    return ESP_OK;
}

esp_err_t interrupt_live_reply(uint32_t generation)
{
    std::lock_guard<std::mutex> lock(s_lock);
    if (!current(generation) || s_view.phase != Phase::Live || !s_barge.request()) return ESP_ERR_INVALID_STATE;
    cut_live_reply();
    return ESP_OK;
}

void cancel_recorded_voice(uint32_t generation)
{
    {
        std::lock_guard<std::mutex> lock(s_lock);
        if (!current(generation)) return;
        clear_text();
        s_view.generation = 0;
        s_view.phase = Phase::Idle;
        s_view.error = ESP_OK;
        s_view.elapsed_ms = 0;
        s_view.announcing = false;
        s_view.resuming_live = false;
        s_barge = {};
        if (!s_worker_running) clear_audio();
        if (!s_worker_running || s_job == Job::Intro || s_job == Job::Transcribe) return;
    }
    output::release();
}
} // namespace CODY

#else
namespace CODY {
void read_recorded_voice(RecordedVoiceView &view) { view = {}; }
esp_err_t begin_recorded_voice(RecordedVoiceMode, bool) { return ESP_ERR_NOT_SUPPORTED; }
void arm_recorded_voice_wake(bool) {}
esp_err_t stop_recorded_voice(uint32_t) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t play_recorded_voice(uint32_t) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t transcribe_recorded_voice(uint32_t) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t send_recorded_voice(uint32_t) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t edit_recorded_voice(uint32_t, const char *) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t interrupt_live_reply(uint32_t) { return ESP_ERR_NOT_SUPPORTED; }
void cancel_recorded_voice(uint32_t) {}
} // namespace CODY
#endif
