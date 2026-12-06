/* Copyright (c) 2026 Umberto Giacobbi */
#include "CODY_recorded_voice.hpp"

#ifdef ESP_PLATFORM
#include "CODY_recorded_voice_client.hpp"
#include "CODY_standalone_profile.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_recorded_voice.hpp"
#include "LUNASHELL_voice_reply.hpp"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/platform_util.h"
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
#include "LUNASHELL_tts.hpp"
#endif

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace CODY {
namespace {
using Phase = RecordedVoicePhase;
namespace output = LUNASHELL::voice_reply;

constexpr auto kSampleRate = LUNASHELL::recorded_voice::kSampleRateHz;
constexpr size_t kMaxFrames = kSampleRate * kRecordedVoiceLimitMs / 1000;
constexpr size_t kMinFrames = kSampleRate * 200 / 1000;
constexpr TickType_t kPoll = pdMS_TO_TICKS(20);
enum class Job { Intro, Preview, Transcribe, ReplyAudio, ReplyText };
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

void clear_audio()
{
    if (s_audio) {
        mbedtls_platform_zeroize(s_audio, s_frames * sizeof(*s_audio));
        std::free(s_audio);
    }
    s_audio = nullptr;
    s_frames = 0;
}

void clear_text()
{
    mbedtls_platform_zeroize(s_view.text, sizeof(s_view.text));
}

bool current(uint32_t generation)
{
    return generation != 0 && s_view.generation == generation;
}

// Borrowed AFE frames are copied into a bounded volatile draft. This runs on the AFE task.
void accept_samples(const int16_t *frames, size_t count)
{
    std::lock_guard<std::mutex> lock(s_lock);
    if (s_view.phase != Phase::Recording || !s_audio || !count) return;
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
};

bool cancelled(void *context)
{
    const auto &op = *static_cast<const Operation *>(context);
    std::lock_guard<std::mutex> lock(s_lock);
    return !current(op.generation) || (op.preview && s_preview_stop);
}

void publish_playback(const Operation &op)
{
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

// Provider PCM is 16 kHz here. Preserve every accepted frame while the mixer applies backpressure.
esp_err_t play(void *context, const int16_t *frames, size_t count)
{
    auto &op = *static_cast<Operation *>(context);
    if (cancelled(&op)) return ESP_ERR_INVALID_STATE;
    if (op.muted) return ESP_OK;
    if (!op.reserved) {
        if (speaker_muted()) {
            op.muted = true;
            return ESP_OK;
        }
        const auto error = output::reset();
        if (error == ESP_ERR_INVALID_STATE) {
            op.muted = true;
            return ESP_OK;
        }
        if (error != ESP_OK) return error;
        op.reserved = true;
        if (cancelled(&op)) return ESP_ERR_INVALID_STATE;
    }
    int64_t deadline = esp_timer_get_time() + 5000000;
    while (count) {
        if (cancelled(&op)) return ESP_ERR_INVALID_STATE;
        const auto block = std::min(count, output::kBlockFrames);
        const auto error = output::enqueue(reinterpret_cast<const uint8_t *>(frames), block);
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
    if (LUNASHELL::request_speech(request, id) != ESP_OK) return ESP_OK;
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

esp_err_t replay_draft(Operation &op, const int16_t *audio, size_t frames)
{
    op.preview = true;
    const auto error = play(&op, audio, frames);
    if (op.muted) return kRecordedVoicePlaybackMuted;
    return retire_playback(op, error);
}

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
    if (job == Job::Intro) {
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
            if (job == Job::Intro) {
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
                clear_text();
                std::memcpy(s_view.text, answer, sizeof(answer));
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
    vTaskDelete(nullptr);
}

// Caller holds the state mutex. No automatic retry can duplicate a user submission.
esp_err_t queue_job(Job job)
{
    if (s_worker_running) return ESP_ERR_NOT_FINISHED;
    const auto previous = s_view.phase;
    s_job = job;
    s_worker_running = true;
    s_view.error = ESP_OK;
    switch (job) {
    case Job::Intro: s_view.phase = Phase::Introducing; break;
    case Job::Preview: s_view.phase = Phase::Previewing; break;
    case Job::Transcribe: s_view.phase = Phase::Transcribing; break;
    case Job::ReplyAudio: case Job::ReplyText: s_view.phase = Phase::Sending; break;
    }
    if (xTaskCreate(worker, "CODY_record", 10240, nullptr, 3, nullptr) == pdPASS) return ESP_OK;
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

void read_recorded_voice(RecordedVoiceView &view)
{
    std::lock_guard<std::mutex> lock(s_lock);
    view = s_view;
}

esp_err_t begin_recorded_voice(RecordedVoiceMode mode)
{
    std::lock_guard<std::mutex> lock(s_lock);
    if (s_worker_running || (s_view.phase != Phase::Idle && s_view.phase != Phase::Answer &&
        s_view.phase != Phase::Error)) return ESP_ERR_NOT_FINISHED;
    if (!s_source_bound) {
        const LUNASHELL::recorded_voice::Source source{accept_samples, audio_unavailable};
        LUNASHELL::recorded_voice::bind_source(source);
        s_source_bound = true;
    }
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
    if (mode == RecordedVoiceMode::Review) {
        const auto error = queue_job(Job::Intro);
        if (error != ESP_OK) clear_audio();
        return error;
    }
    s_view.phase = Phase::Recording;
    return s_view.error = ESP_OK;
}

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
    return s_view.mode == RecordedVoiceMode::Quick ? queue_job(Job::ReplyAudio) : ESP_OK;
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
    clear_text();
    std::memcpy(s_view.text, text, length);
    s_view.error = ESP_OK;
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
        if (!s_worker_running) clear_audio();
        if (!s_worker_running || s_job == Job::Intro || s_job == Job::Transcribe) return;
    }
    output::release();
}
} // namespace CODY

#else
namespace CODY {
void read_recorded_voice(RecordedVoiceView &view) { view = {}; }
esp_err_t begin_recorded_voice(RecordedVoiceMode) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t stop_recorded_voice(uint32_t) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t play_recorded_voice(uint32_t) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t transcribe_recorded_voice(uint32_t) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t send_recorded_voice(uint32_t) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t edit_recorded_voice(uint32_t, const char *) { return ESP_ERR_NOT_SUPPORTED; }
void cancel_recorded_voice(uint32_t) {}
} // namespace CODY
#endif
