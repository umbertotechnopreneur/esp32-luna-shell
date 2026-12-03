#include "sdkconfig.h"

#if CONFIG_LUNASHELL_CODY_AUDIO_AUDITION && CONFIG_LUNASHELL_BUILD_MODE_DEBUG && \
    CONFIG_LUNASHELL_BUILD_ENABLE_TTS && !defined(CODY_HOST_SIMULATOR)

#include "CODY_codex_audio.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_tts.hpp"

#include <atomic>
#include <cinttypes>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace CODY {
namespace {

constexpr char kTag[] = "CODY_audition";
constexpr int64_t kSpeechTimeoutUs = 9000000;
constexpr int64_t kCueTimeoutUs = 3000000;
constexpr uint32_t kPollMs = 10;
constexpr uint32_t kCueGapMs = 650;
constexpr uint32_t kGroupGapMs = 1300;
constexpr char kSpeech[] = "Hello from Cody. Listen to my voice. Each word should stay clear while the bell rings.";

// This task holds only small requests and receipts. Synthesis and PCM stay with
// their existing owners, and the compound observation uses task-owned static storage.
constexpr uint32_t kStackBytes = 5120;
LUNASHELL::SpeechObservation s_speech{};
std::atomic_bool s_running{false};

struct AuditionCue {
    CodexAudioCue cue;
    const char *label;
};

constexpr AuditionCue kBattery[] = {
    {CodexAudioCue::BatteryHalf, "battery/50-percent"},
    {CodexAudioCue::BatteryLow, "battery/20-percent"},
    {CodexAudioCue::BatteryCritical, "battery/10-percent"},
    {CodexAudioCue::Charging, "battery/charging"},
};
constexpr AuditionCue kNetwork[] = {
    {CodexAudioCue::WifiConnected, "network/wifi-connected"},
    {CodexAudioCue::WifiLost, "network/wifi-lost"},
    {CodexAudioCue::PcConnected, "network/pc-connected"},
    {CodexAudioCue::PcLost, "network/pc-lost"},
    {CodexAudioCue::ProvisioningFailed, "network/setup-failed"},
};
constexpr AuditionCue kRecording[] = {
    {CodexAudioCue::VoiceStart, "recording/countdown"},
    {CodexAudioCue::VoiceSend, "recording/sending"},
    {CodexAudioCue::VoiceQueued, "recording/queued"},
    {CodexAudioCue::VoiceUnconfirmed, "recording/unconfirmed"},
    {CodexAudioCue::VoiceFailure, "recording/failed"},
    {CodexAudioCue::VoiceCancelled, "recording/cancelled"},
};
constexpr AuditionCue kOverlapNotice{CodexAudioCue::Question, "speech/question-bell"};

// request_id: The exact TTS request admitted for this pass.
// Exception: Returns the owner read or request's retained failure.
esp_err_t read_speech(uint32_t request_id)
{
    const auto error = LUNASHELL::DeviceSnapshotService::instance().readSpeechObservation(s_speech);
    if (error != ESP_OK) return error;
    if (s_speech.speech.request_id != request_id) return ESP_ERR_NOT_FOUND;
    return s_speech.speech.last_error;
}

// cue: Existing authored notification recorded in the firmware sound bank.
// speech_id: Exact speech request to verify at audible notice onset, or zero for an isolated cue.
// Exception: Returns owner errors, rejected admission, missing overlap or timeout.
esp_err_t play_cue(const AuditionCue &cue, uint32_t speech_id = 0)
{
    CodexAudioStatus status{};
    auto error = notify_codex_audio(cue.cue, status, LUNASHELL_AUDIO_MIX_NOTICE);
    const uint32_t sequence = status.request_sequence;
    bool saw_playing = false;
    if (error == ESP_OK && (sequence == 0 || status.state != CodexAudioState::Dispatched)) {
        error = ESP_ERR_INVALID_STATE;
    }
    ESP_LOGI(kTag, "%s request sequence=%" PRIu32 " state=%u at_us=%" PRId64,
        cue.label, sequence, static_cast<unsigned>(status.state), esp_timer_get_time());
    const int64_t deadline = esp_timer_get_time() + kCueTimeoutUs;
    while (error == ESP_OK) {
        error = get_codex_audio_status(sequence, cue.cue, status);
        if (error != ESP_OK) break;
        if (status.state == CodexAudioState::Completed) {
            if (speech_id != 0 && !saw_playing) error = ESP_ERR_INVALID_RESPONSE;
            break;
        }
        if (status.state != CodexAudioState::Dispatched && status.state != CodexAudioState::Playing) {
            error = ESP_ERR_INVALID_STATE;
            break;
        }
        if (status.state == CodexAudioState::Playing && !saw_playing) {
            saw_playing = true;
            if (speech_id != 0) {
                error = read_speech(speech_id);
                if (error == ESP_OK && s_speech.speech.state != LUNASHELL::SpeechState::Playing) {
                    error = ESP_ERR_INVALID_RESPONSE;
                }
                if (error != ESP_OK) break;
            }
            ESP_LOGI(kTag, "%s playing sequence=%" PRIu32 " speech=%" PRIu32 " at_us=%" PRId64,
                cue.label, sequence, speech_id, esp_timer_get_time());
        }
        if (esp_timer_get_time() >= deadline) {
            error = ESP_ERR_TIMEOUT;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(kPollMs) + 1);
    }
    if (error != ESP_OK) {
        if (sequence != 0 && (status.state == CodexAudioState::Dispatched || status.state == CodexAudioState::Playing)) {
            const auto cancel_error = LUNASHELL_audio_cancel_cue(sequence, static_cast<uint32_t>(cue.cue));
            if (cancel_error != ESP_OK) ESP_LOGW(kTag, "%s cancellation: %s", cue.label, esp_err_to_name(cancel_error));
        }
        ESP_LOGE(kTag, "%s stopped sequence=%" PRIu32 " state=%u error=%s",
            cue.label, sequence, static_cast<unsigned>(status.state), esp_err_to_name(error));
        return error;
    }
    ESP_LOGI(kTag, "%s completed sequence=%" PRIu32 " at_us=%" PRId64, cue.label, sequence, esp_timer_get_time());
    return ESP_OK;
}

// label: Stage name used to distinguish identical speech stimuli in the USB log.
// overlap: Adds a notice after the exact TTS request has started.
// Exception: Returns the original speech or notice error, verified terminal failure or timeout.
esp_err_t play_speech(const char *label, bool overlap)
{
    LUNASHELL::SpeechRequest request{};
    request.language = LUNASHELL::SpeechLanguage::English;
    request.text = kSpeech;
    request.text_bytes = sizeof(kSpeech) - 1U;
    uint32_t request_id = 0;
    auto error = LUNASHELL::request_speech(request, request_id);
    if (error != ESP_OK) return error;
    bool notice_completed = false;
    const int64_t deadline = esp_timer_get_time() + kSpeechTimeoutUs;
    ESP_LOGI(kTag, "%s admitted speech=%" PRIu32 " at_us=%" PRId64, label, request_id, esp_timer_get_time());
    while (true) {
        error = read_speech(request_id);
        if (error != ESP_OK) break;
        using LUNASHELL::SpeechState;
        const auto state = s_speech.speech.state;
        if (state == SpeechState::Completed && (!overlap || notice_completed)) {
            ESP_LOGI(kTag, "%s completed speech=%" PRIu32 " at_us=%" PRId64,
                label, request_id, esp_timer_get_time());
            return ESP_OK;
        }
        if (state == SpeechState::Completed || state == SpeechState::Cancelled || state == SpeechState::Suppressed ||
            state == SpeechState::Failed || state == SpeechState::Unavailable) {
            error = ESP_ERR_INVALID_STATE;
            break;
        }
        if (esp_timer_get_time() >= deadline) {
            error = ESP_ERR_TIMEOUT;
            break;
        }
        if (overlap && !notice_completed && state == SpeechState::Playing) {
            vTaskDelay(pdMS_TO_TICKS(350));
            error = play_cue(kOverlapNotice, request_id);
            if (error != ESP_OK) break;
            notice_completed = true;
        }
        vTaskDelay(pdMS_TO_TICKS(kPollMs) + 1);
    }
    const auto cancel_error = LUNASHELL::cancel_speech(request_id);
    if (cancel_error != ESP_OK && cancel_error != ESP_ERR_NOT_FOUND && cancel_error != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(kTag, "%s cancellation: %s", label, esp_err_to_name(cancel_error));
    }
    ESP_LOGE(kTag, "%s stopped speech=%" PRIu32 " state=%u error=%s",
        label, request_id, static_cast<unsigned>(s_speech.speech.state), esp_err_to_name(error));
    return error;
}

// label: Sound family announced on the USB log.
// cues: Fixed authored notification descriptors in listening order.
// Exception: Returns the first cue failure and stops the audition.
template <size_t Count>
esp_err_t play_group(const char *label, const AuditionCue (&cues)[Count])
{
    vTaskDelay(pdMS_TO_TICKS(kGroupGapMs));
    ESP_LOGI(kTag, "%s begin at_us=%" PRId64, label, esp_timer_get_time());
    for (const auto &cue : cues) {
        const auto error = play_cue(cue);
        if (error != ESP_OK) return error;
        vTaskDelay(pdMS_TO_TICKS(kCueGapMs));
    }
    return ESP_OK;
}

// Unused argument. Owns this audition until the first failure or the final completed cue.
// Exception: Logs the asynchronous playback result before retiring the task.
void audition_worker(void *)
{
    ESP_LOGI(kTag, "Speaker audition begin at_us=%" PRId64, esp_timer_get_time());
    auto error = play_speech("speech/solo", false);
    if (error == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(kGroupGapMs));
        error = play_speech("speech/overlap", true);
    }
    if (error == ESP_OK) error = play_group("battery", kBattery);
    if (error == ESP_OK) error = play_group("network", kNetwork);
    if (error == ESP_OK) error = play_group("recording", kRecording);
    if (error == ESP_OK) {
        ESP_LOGI(kTag, "Speaker audition completed at_us=%" PRId64, esp_timer_get_time());
    } else {
        ESP_LOGE(kTag, "Speaker audition stopped: %s", esp_err_to_name(error));
    }
    // No further access to the task-owned observation after releasing admission.
    s_running.store(false);
    vTaskDelete(nullptr);
}

} // namespace

// No parameters. Admits explicit diagnostic playback while Sounds is enabled.
// Exception: Returns policy or task-creation errors before any audio starts.
esp_err_t start_audio_audition()
{
    if (s_running.load()) return ESP_OK;
    if (!LUNASHELL_audio_user_sounds_enabled()) return ESP_ERR_INVALID_STATE;
    if (s_running.exchange(true)) return ESP_OK;
    if (xTaskCreate(audition_worker, "CODY_audition", kStackBytes, nullptr, tskIDLE_PRIORITY + 2, nullptr) != pdPASS) {
        s_running.store(false);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

} // namespace CODY

#endif
