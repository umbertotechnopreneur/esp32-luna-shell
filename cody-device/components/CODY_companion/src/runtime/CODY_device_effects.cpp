#include "CODY_device_effects.hpp"
#include "CODY_audio_mix.hpp"

#include <cstring>

#include "LUNASHELL_platform.h"
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
#include "CODY_onboarding.hpp"
#include "esp_attr.h"
#endif
#include "esp_log.h"
#include "esp_timer.h"

namespace CODY {
namespace {
constexpr char kTag[] = "CODY_effects";
constexpr uint32_t kTapCue = 0x4343FF01U; // Local feedback within the shared application cue channel.
constexpr uint32_t kKeyCue = 0x4343FF02U;
constexpr uint32_t kWakeCue = 0x4343FF03U;
constexpr uint32_t kJumpCue = 0x4343FF04U;
constexpr uint32_t kPreferenceCue = 0x4343FF05U;
constexpr uint32_t kTapRateHz = 16000;
constexpr size_t kTapSamples = 480;
constexpr int64_t kDisconnectDwellUs = 3000000;
constexpr int64_t kWifiReadyDwellUs = 500000;
constexpr int64_t kQuestionReminderUs = 60000000;
constexpr int64_t kEventSoundWaitUs = 2500000;
constexpr int64_t kVoiceCountdownCueFreshnessUs = 200000;
constexpr int64_t kVoiceCloseCueFreshnessUs = 500000;

#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
// The display owner is the only producer; the action worker copies before returning.
EXT_RAM_BSS_ATTR char s_event_speech_text[LUNASHELL::kSpeechMaximumTextBytes + 1];
EXT_RAM_BSS_ATTR LUNASHELL::SpeechObservation s_reply_speech_observation{};

// No parameters: retire the display owner's copied question or answer text.
void clear_event_speech_text()
{
    volatile char *bytes = s_event_speech_text;
    for (size_t index = 0; index < sizeof(s_event_speech_text); ++index) bytes[index] = '\0';
}

// text: Bounded output buffer retained by this display owner.
// used: Receives the number of complete bytes already appended.
// source: Null-terminated canonical source, never logged.
// capacity: Source array size, including its required terminator.
// Exception: Returns invalid data or size instead of truncating speech content.
esp_err_t append_event_speech(char *text, size_t &used, const char *source, size_t capacity)
{
    const auto *end = static_cast<const char *>(std::memchr(source, '\0', capacity));
    if (end == nullptr) return ESP_ERR_INVALID_RESPONSE;
    const size_t length = static_cast<size_t>(end - source);
    if (length > LUNASHELL::kSpeechMaximumTextBytes - used) return ESP_ERR_INVALID_SIZE;
    std::memcpy(text + used, source, length);
    used += length;
    text[used] = '\0';
    return ESP_OK;
}

// event: Fresh canonical question or delivered selection.
// length: Receives the complete rendered speech length without its terminator.
// Exception: Rejects missing/ambiguous content or text longer than the TTS limit.
esp_err_t format_event_speech(const LUNASHELL::CodexEventSnapshot &event, size_t &length)
{
    using Kind = LUNASHELL::CodexEventKind;
    using State = LUNASHELL::CodexEventState;
    length = 0;
    s_event_speech_text[0] = '\0';
    const auto add = [&](const char *text, size_t capacity) {
        return append_event_speech(s_event_speech_text, length, text, capacity);
    };
    constexpr char question[] = "Question. ";
    constexpr char answer[] = "Answer. ";
    constexpr char period[] = ". ";
    constexpr const char *option_prefixes[] = {" Option one. ", " Option two. ", " Option three. "};
    if (event.kind == Kind::Question && event.state == State::Pending) {
        if (event.choice_count == 0 || event.choice_count > 3) return ESP_ERR_INVALID_RESPONSE;
        const char *prompt = event.body[0] != '\0' ? event.body : event.title;
        const size_t prompt_capacity = event.body[0] != '\0' ? sizeof(event.body) : sizeof(event.title);
        if (prompt[0] == '\0') return ESP_ERR_INVALID_RESPONSE;
        auto error = add(question, sizeof(question));
        if (error == ESP_OK) error = add(prompt, prompt_capacity);
        for (size_t index = 0; error == ESP_OK && index < event.choice_count; ++index) {
            const auto &choice = event.choices[index];
            if (choice.label[0] == '\0') return ESP_ERR_INVALID_RESPONSE;
            error = add(option_prefixes[index], std::strlen(option_prefixes[index]) + 1U);
            if (error == ESP_OK) error = add(choice.label, sizeof(choice.label));
            if (error == ESP_OK && choice.detail[0] != '\0') error = add(period, sizeof(period));
            if (error == ESP_OK && choice.detail[0] != '\0') error = add(choice.detail, sizeof(choice.detail));
        }
        return error;
    }
    if (event.kind == Kind::Question && event.state == State::Delivered) {
        if (event.selected_id[0] == '\0' || event.choice_count > 3 ||
            std::memchr(event.selected_id, '\0', sizeof(event.selected_id)) == nullptr) return ESP_ERR_INVALID_RESPONSE;
        const LUNASHELL::CodexEventChoice *selected = nullptr;
        for (size_t index = 0; index < event.choice_count; ++index) {
            const auto &choice = event.choices[index];
            if (std::memchr(choice.id, '\0', sizeof(choice.id)) == nullptr) return ESP_ERR_INVALID_RESPONSE;
            if (std::strcmp(choice.id, event.selected_id) == 0) {
                if (selected != nullptr) return ESP_ERR_INVALID_RESPONSE;
                selected = &choice;
            }
        }
        if (selected == nullptr || selected->label[0] == '\0') return ESP_ERR_INVALID_RESPONSE;
        auto error = add(answer, sizeof(answer));
        if (error == ESP_OK) error = add(selected->label, sizeof(selected->label));
        if (error == ESP_OK && selected->detail[0] != '\0') error = add(period, sizeof(period));
        if (error == ESP_OK && selected->detail[0] != '\0') error = add(selected->detail, sizeof(selected->detail));
        return error;
    }
    if (event.kind == Kind::ReplyReady && event.state == State::Pending &&
        event.reply_segment_count > 0 && event.reply_speech[0] != '\0') {
        return add(event.reply_speech, sizeof(event.reply_speech));
    }
    return ESP_ERR_INVALID_ARG;
}
#endif

// No parameters: build a rounded-noise impulse with a short attack and quadratic decay.
constexpr std::array<int16_t, kTapSamples> make_tap_cue()
{
    std::array<int16_t, kTapSamples> samples{};
    uint32_t noise_state = 0x4c554e41U;
    int32_t rounded_noise = 0;
    int32_t slow_noise = 0;
    constexpr int32_t attack_samples = 24;
    constexpr int32_t last_sample = static_cast<int32_t>(kTapSamples - 1);
    for (int32_t index = 0; index <= last_sample; ++index) {
        noise_state ^= noise_state << 13U;
        noise_state ^= noise_state >> 17U;
        noise_state ^= noise_state << 5U;
        const auto noise = static_cast<int32_t>(noise_state & 0x7ffU) - 1024;
        rounded_noise = (2 * rounded_noise + noise) / 3;
        slow_noise = (7 * slow_noise + rounded_noise) / 8;
        const int32_t attack = index < attack_samples ? index : attack_samples;
        const int32_t remaining = last_sample - index;
        const int64_t shaped = static_cast<int64_t>(rounded_noise - slow_noise) * 10 *
            attack * remaining * remaining;
        samples[static_cast<size_t>(index)] = static_cast<int16_t>(
            shaped / (attack_samples * last_sample * last_sample));
    }
    return samples;
}

constexpr auto kTapPcm = make_tap_cue();
// No parameters: a soft two-note confirmation at the shared 16 kHz clock.
constexpr std::array<int16_t, 1920> make_preference_cue()
{
    std::array<int16_t, 1920> samples{};
    int phase = 0;
    for (int index = 0; index < 1920; ++index) {
        const int local = index < 800 ? index : index - 960;
        if (local < 0 || local >= 800) continue;
        phase += index < 800 ? 600 : 900;
        if (phase >= 16000) phase -= 16000;
        const int triangle = phase < 8000 ? phase - 4000 : 12000 - phase;
        const int attack = local < 32 ? local : 32;
        samples[index] = static_cast<int16_t>(triangle * attack * (799 - local) / (32 * 799));
    }
    return samples;
}
constexpr auto kPreferencePcm = make_preference_cue();
// No parameters: a short decaying 1 kHz triangle chime, authored at 16 kHz.
constexpr std::array<int16_t, 1920> make_wake_cue()
{
    std::array<int16_t, 1920> samples{};
    for (int index = 0; index < 1920; ++index) {
        const int phase = index % 16;
        const int triangle = phase < 8 ? phase * 2 - 8 : 24 - phase * 2;
        const int attack = index < 32 ? index : 32;
        samples[index] = static_cast<int16_t>(triangle * 80 * attack * (1919 - index) / (32 * 1919));
    }
    return samples;
}
constexpr auto kWakePcm = make_wake_cue();
// No parameters: a compact ascending arcade jump at the shared 16 kHz clock.
constexpr std::array<int16_t, 2400> make_jump_cue()
{
    std::array<int16_t, 2400> samples{};
    int phase = 0;
    for (int index = 0; index < 2400; ++index) {
        phase += 500 + index / 3;
        if (phase >= 16000) phase -= 16000;
        const int triangle = phase < 8000 ? phase - 4000 : 12000 - phase;
        const int attack = index < 32 ? index : 32;
        samples[index] = static_cast<int16_t>(triangle * attack * (2399 - index) / (32 * 2399));
    }
    return samples;
}
constexpr auto kJumpPcm = make_jump_cue();
static_assert(kTapSamples * 1000U / kTapRateHz == 30U && kTapPcm.front() == 0 && kTapPcm.back() == 0,
    "The tap is 30 ms of mono PCM16 with silent boundaries");

enum class SoundPriority : uint8_t {
    None, Connection, Wifi, Battery, Confirmation, Attention, EventNotice, VoiceWarning, CriticalBattery
};

struct SoundRequest {
    CodexAudioCue cue = CodexAudioCue::None;
    SoundPriority priority = SoundPriority::None;
    uint8_t repetitions = 1;
};

// sample: Original canonical validity and error fields, with freshness already applied.
bool current(const LUNASHELL::ComponentSnapshot &sample)
{
    return sample.data_valid && !sample.data_stale && sample.last_error == ESP_OK;
}

// request: One winning request for this tick; a current event notice can wait briefly.
// cue: Existing immutable PCM identity.
// priority: Semantic urgency independent of any rendered route.
// repetitions: Bounded repeated short notice for low battery or a blocked dictation.
void choose(SoundRequest &request, CodexAudioCue cue, SoundPriority priority, uint8_t repetitions = 1)
{
    if (priority > request.priority) {
        request = {cue, priority, repetitions};
    }
}

// model: Bounded recent identities, retained across route changes and source gaps.
// request_id: A canonical terminated request identity, never a UI caption.
DeviceEventSoundRecord &event_record(DeviceEffectsModel &model, const char *request_id)
{
    for (auto &record : model.recent_events) {
        if (std::strcmp(record.request_id, request_id) == 0) {
            return record;
        }
    }
    auto &record = model.recent_events[model.next_event_slot];
    record = {};
    std::memcpy(record.request_id, request_id, sizeof(record.request_id));
    model.next_event_slot = static_cast<uint8_t>((model.next_event_slot + 1) % model.recent_events.size());
    return record;
}

#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
// model: Owns the current canonical event and bounded per-identity speech ledger.
// now_us: Monotonic time used to reject expired events.
// voice_busy: True while recording owns audio; the current event may retry later.
// Exception: Returns the original preference, content or action-worker admission error.
esp_err_t observe_event_speech(DeviceEffectsModel &model, int64_t now_us, bool voice_busy)
{
    using Kind = LUNASHELL::CodexEventKind;
    using State = LUNASHELL::CodexEventState;
    if (model.reply_speech_request_id != 0) {
        const auto observation_error = LUNASHELL::DeviceSnapshotService::instance().readSpeechObservation(s_reply_speech_observation);
        if (observation_error != ESP_OK) return observation_error;
        const auto &speech = s_reply_speech_observation.speech;
        if (speech.request_id == model.reply_speech_request_id) {
            if (speech.state == LUNASHELL::SpeechState::Completed) {
                const auto ack_error = LUNASHELL_codex_reply_speech_completed(model.reply_speech_event_id,
                    model.reply_speech_segment);
                if (ack_error != ESP_OK && ack_error != ESP_ERR_INVALID_STATE) return ack_error;
                model.reply_speech_request_id = 0;
            } else if (speech.state == LUNASHELL::SpeechState::Failed ||
                       speech.state == LUNASHELL::SpeechState::Cancelled ||
                       speech.state == LUNASHELL::SpeechState::Suppressed ||
                       speech.state == LUNASHELL::SpeechState::Unavailable) {
                model.reply_speech_request_id = 0; // No acknowledgement for a partial or failed utterance.
            } else return ESP_OK;
        } else if (speech.request_id > model.reply_speech_request_id) {
            model.reply_speech_request_id = 0; // The precise completion was not observed.
        } else return ESP_OK;
    }
    if (model.event_speech_pending) {
        EventSpeechResult result{};
        if (!take_event_speech_result(result)) return ESP_OK;
        model.event_speech_pending = false;
        if (result.error == ESP_OK && result.speech_request_id == 0) result.error = ESP_ERR_INVALID_RESPONSE;
        const uint8_t completed_bit = result.kind == Kind::Question && result.state == State::Pending ? 1U :
            result.kind == Kind::Question && result.state == State::Delivered ? 2U : 0U;
        if (result.error == ESP_OK && result.kind == Kind::ReplyReady && result.state == State::Pending &&
            model.event.kind == Kind::ReplyReady && model.event.revision == result.revision &&
            std::strcmp(model.event.request_id, result.event_id) == 0) {
            model.reply_speech_request_id = result.speech_request_id;
            model.reply_speech_segment = model.event.reply_segment_index;
            std::memcpy(model.reply_speech_event_id, result.event_id, sizeof(model.reply_speech_event_id));
            auto &record = event_record(model, result.event_id);
            record.reply_segment_valid = true;
            record.reply_segment_announced = model.reply_speech_segment;
        }
        if (result.error != ESP_ERR_NOT_FINISHED) {
            for (auto &record : model.recent_events) {
                if (std::strcmp(record.request_id, result.event_id) == 0) {
                    record.speech_announced |= completed_bit;
                    break;
                }
            }
            if (result.error != ESP_OK) return result.error;
        }
        model.next_event_speech_attempt_us = now_us + 250000;
    }
    const auto &event = model.event;
    if (!model.event_online || event.request_id[0] == '\0' ||
        std::memchr(event.request_id, '\0', sizeof(event.request_id)) == nullptr ||
        (event.expires_at_us > 0 && now_us >= event.expires_at_us)) return ESP_OK;
    const uint8_t bit = event.kind == Kind::Question && event.state == State::Pending ? 1U :
        event.kind == Kind::Question && event.state == State::Delivered ? 2U :
        event.kind == Kind::ReplyReady && event.state == State::Pending ? 4U : 0U;
    if (bit == 0) return ESP_OK;
    auto &record = event_record(model, event.request_id);
    if ((record.speech_announced & bit) != 0) return ESP_OK;
    if (bit == 4U && record.reply_segment_valid && record.reply_segment_announced == event.reply_segment_index)
        return ESP_OK;
    LUNASHELL::CodyOptionsObservation options{};
    auto error = LUNASHELL::DeviceSnapshotService::instance().readCodyOptionsObservation(options);
    if (error != ESP_OK) return error;
    if (!options.preferences.synth_voice_valid) {
        return options.preferences.synth_voice_error != ESP_OK
            ? options.preferences.synth_voice_error : ESP_ERR_INVALID_STATE;
    }
    if (options.preferences.synth_voice_error != ESP_OK) return options.preferences.synth_voice_error;
    if (!options.preferences.synth_voice_enabled || !LUNASHELL_audio_user_sounds_enabled()) {
        // Enabling later must not replay an occurrence observed while disabled.
        record.speech_announced |= bit;
        return ESP_OK;
    }
    if (bit == 4U && event.reply_speech[0] == '\0') return ESP_OK;
    if (voice_busy || now_us < model.next_event_speech_attempt_us) return ESP_OK;
    size_t length = 0;
    error = format_event_speech(event, length);
    if (error == ESP_OK) error = request_event_speech(s_event_speech_text, length, event.request_id,
        event.revision, event.kind, event.state, event.selected_id);
    clear_event_speech_text();
    if (error == ESP_OK) {
        model.event_speech_pending = true;
    } else if (error == ESP_ERR_NOT_FINISHED) {
        model.next_event_speech_attempt_us = now_us + 250000;
        return ESP_OK;
    } else {
        record.speech_announced |= bit;
        ESP_LOGW(kTag, "Event speech rejected: kind=%u state=%u error=%s",
            static_cast<unsigned>(event.kind), static_cast<unsigned>(event.state), esp_err_to_name(error));
    }
    return error;
}
#endif

// model: Holds the canonical event and the only pending semantic sound.
// cue: Distinct immutable PCM identity for the observed transition.
// now_us: First observation time; subsequent attempts preserve the original deadline.
void schedule_event_sound(DeviceEffectsModel &model, CodexAudioCue cue, int64_t now_us)
{
    auto &sound = model.event_sound;
    sound = {};
    std::memcpy(sound.request_id, model.event.request_id, sizeof(sound.request_id));
    sound.state = model.event.state;
    sound.cue = cue;
    sound.deadline_us = now_us + kEventSoundWaitUs;
}

// cue: Exact immutable PCM identity used for the previous admission.
// sequence: Worker sequence, cleared only when the same request reports a busy drop.
// finished: True for a terminal result, a failed read or a superseding request.
// Exception: Returns the original asynchronous owner error if a status read fails.
esp_err_t observe_sound_attempt(CodexAudioCue cue, uint32_t &sequence, bool &finished)
{
    finished = false;
    if (sequence == 0) return ESP_OK;
    CodexAudioStatus status{};
    const auto error = get_codex_audio_status(sequence, cue, status);
    if (error != ESP_OK || status.request_sequence != sequence || status.cue != cue) {
        finished = true;
    } else if (status.state == CodexAudioState::DroppedBusy) {
        sequence = 0;
    } else {
        finished = status.state != CodexAudioState::Dispatched && status.state != CodexAudioState::Playing;
    }
    return error;
}

// model: Owns the single current event sound and its correlated shared-worker admission.
// request: Receives the sound if still eligible and ready to attempt.
// Exception: Returns the original asynchronous owner error if a status read fails.
esp_err_t select_event_sound(DeviceEffectsModel &model, SoundRequest &request)
{
    auto &sound = model.event_sound;
    if (sound.cue == CodexAudioCue::None) return ESP_OK;
    bool finished = false;
    const auto error = observe_sound_attempt(sound.cue, sound.request_sequence, finished);
    if (finished) {
        sound = {};
    } else if (sound.request_sequence == 0) {
        choose(request, sound.cue, SoundPriority::EventNotice);
    }
    return error;
}

// model: Request ledger and successfully read canonical event.
// now_us: Monotonic time for event expiry and the quiet reminder cadence.
// request: Receives immediate effects for notices that do not wait for the speaker.
void observe_event(DeviceEffectsModel &model, int64_t now_us, SoundRequest &request)
{
    using Kind = LUNASHELL::CodexEventKind;
    using State = LUNASHELL::CodexEventState;
    const auto &event = model.event;
    if (!model.event_online || event.kind == Kind::None || event.request_id[0] == '\0' ||
        std::memchr(event.request_id, '\0', sizeof(event.request_id)) == nullptr) {
        model.event_sound = {};
        return;
    }
    const bool expired = event.expires_at_us > 0 && now_us >= event.expires_at_us;
    auto &sound = model.event_sound;
    if (sound.cue != CodexAudioCue::None &&
        (now_us >= sound.deadline_us || sound.state != event.state ||
         std::strcmp(sound.request_id, event.request_id) != 0 || (expired && sound.state == State::Pending))) {
        sound = {};
    }
    auto &record = event_record(model, event.request_id);
    if (event.kind == Kind::Question && event.state == State::Delivered &&
        event.selected_id[0] != '\0' && !record.delivery_announced) {
        record.delivery_announced = true;
        schedule_event_sound(model, CodexAudioCue::AnswerReceived, now_us);
    }
    if (event.state != State::Pending || expired) {
        record.reminder_at_us = 0;
        return;
    }
    const auto kind_value = static_cast<unsigned>(event.kind);
    if (kind_value >= 16) {
        return;
    }
    const auto kind_bit = static_cast<uint16_t>(1U << kind_value);
    const bool first = (record.announced_kinds & kind_bit) == 0;
    record.announced_kinds |= kind_bit;
    if (event.kind == Kind::Question) {
        if (first) {
            record.reminder_at_us = now_us;
            schedule_event_sound(model, CodexAudioCue::Question, now_us);
        } else if (record.reminder_at_us <= 0 || now_us < record.reminder_at_us) {
            record.reminder_at_us = now_us;
        } else if (now_us - record.reminder_at_us >= kQuestionReminderUs) {
            record.reminder_at_us = now_us;
            choose(request, CodexAudioCue::QuestionReminder, SoundPriority::Attention);
        }
        return;
    }
    if (!first) {
        return;
    }
    if ((event.kind == Kind::ChecksFailed || event.kind == Kind::ChecksPassed ||
         event.kind == Kind::ReplyReady || event.kind == Kind::Notice || event.kind == Kind::PrPending) &&
        model.event_visual_sequence != UINT32_MAX) {
        ++model.event_visual_sequence;
        model.event_visual_at_us = now_us;
        model.event_visual_kind = event.kind;
        std::memcpy(model.event_visual_request, event.request_id, sizeof(model.event_visual_request));
    }
    switch (event.kind) {
    case Kind::ReplyReady:
        schedule_event_sound(model, CodexAudioCue::ResponseReady, now_us);
        break;
    case Kind::ApprovalOnPc:
        schedule_event_sound(model, CodexAudioCue::ApprovalRequired, now_us);
        break;
    case Kind::ChecksFailed:
        schedule_event_sound(model, CodexAudioCue::ChecksFailed, now_us);
        break;
    case Kind::ChecksPassed:
        schedule_event_sound(model, CodexAudioCue::ChecksPassed, now_us);
        break;
    case Kind::Notice:
    case Kind::PrPending: {
        LUNASHELL::CodyEventVisualObservation preference{};
        const auto error = LUNASHELL::DeviceSnapshotService::instance().readCodyEventVisualObservation(preference);
        if (error == ESP_OK && preference.valid && preference.last_error == ESP_OK && preference.enabled) {
            // Reuse distinct neutral clips through this owner's single correlated sound queue.
            schedule_event_sound(model, event.kind == Kind::Notice ? CodexAudioCue::ActivityOpen :
                CodexAudioCue::BookmarkSaved, now_us);
        }
        break;
    }
    default:
        // Work transitions are not completed responses.
        break;
    }
}

// model: Retained connection edge and disconnect confirmation time.
// status: Already-aged link and app presence, independent of the selected dashboard.
// status_valid: A failed snapshot copy is not evidence that a peer disconnected.
// lan_ready: A current local IP permits a peer-specific connection indication.
// now_us: Monotonic time; transient lease gaps do not repeatedly ring.
// request: Receives one connection edge after the observed transition.
// Exception: None.
void observe_connection(DeviceEffectsModel &model, const LUNASHELL::CodexPresenceStatus &status,
    bool status_valid, bool lan_ready, int64_t now_us, SoundRequest &request)
{
    if (!lan_ready) {
        // An established peer returns silently after a local outage. Old app presence can outlive the IP.
        if (model.connected || model.peer_recovery_after_us > 0) model.peer_recovery_after_us = now_us;
        model.connection_known = false;
        model.connection_lost_at_us = 0;
        return;
    }
    if (!status_valid || !model.wifi_ready) {
        model.connection_lost_at_us = 0;
        return;
    }
    const bool connected = current(status.codex_link) && status.codex_app_open &&
        status.codex_link_state == LUNASHELL::CodexLinkState::Connected;
    if (model.peer_recovery_after_us > 0) {
        if (!connected || status.codex_link.last_success_at_us <= model.peer_recovery_after_us) return;
        model.peer_recovery_after_us = 0;
        model.connected = true;
        model.connection_known = true;
        return;
    }
    if (!model.connection_known) {
        model.connection_known = true;
        model.connected = connected;
        return;
    }
    if (connected) {
        model.connection_lost_at_us = 0;
        if (!model.connected) {
            model.connected = true;
            choose(request, CodexAudioCue::PcConnected, SoundPriority::Connection);
        }
    } else if (model.connected) {
        if (model.connection_lost_at_us <= 0 || now_us < model.connection_lost_at_us) {
            model.connection_lost_at_us = now_us;
        } else if (now_us - model.connection_lost_at_us >= kDisconnectDwellUs) {
            model.connected = false;
            model.connection_lost_at_us = 0;
            choose(request, CodexAudioCue::PcLost, SoundPriority::Connection);
        }
    }
}

// model: Retains the last announced LAN state and debounces its next genuine edge.
// wifi: Canonical Wi-Fi association and IP facts, separate from Codex and Internet reachability.
// status_valid: False when reading the enclosing snapshot failed.
// now_us: Monotonic time used only for the continuous observation dwell.
// startup_wifi_offline: The startup owner has finished its passive saved-network grace.
// provisioning: An observed provisioning session owns its terminal success or failure cue.
// request: Receives a local Wi-Fi edge, ahead of a coincident Codex connection cue.
// Exception: None.
void observe_wifi(DeviceEffectsModel &model, const LUNASHELL::WifiSnapshot &wifi,
    bool status_valid, int64_t now_us, bool startup_wifi_offline, bool provisioning, SoundRequest &request)
{
    if (!status_valid || !wifi.connection_state_valid || wifi.data_stale) {
        model.wifi_edge_since_us = 0;
        return;
    }
    if (!wifi.started) {
        // Deliberate radio teardown, including standby, is a silent baseline reset.
        model.wifi_ready = false;
        model.wifi_edge_since_us = 0;
        return;
    }
    const bool ready = wifi.connected && wifi.ip_acquired && wifi.ip_address[0] != '\0';
    if (!model.wifi_result_known && startup_wifi_offline && wifi.credentials_configured &&
        !wifi.connected && wifi.last_error != ESP_OK) {
        // The startup grace already elapsed. A known failed saved connection is
        // a real first result, unlike missing credentials or an in-progress lease.
        model.wifi_result_known = true;
        model.wifi_edge_since_us = 0;
        if (!provisioning) choose(request, CodexAudioCue::WifiLost, SoundPriority::Wifi);
        return;
    }
    if (ready == model.wifi_ready || (wifi.connected && !ready)) {
        // Association while DHCP is pending is neither a successful connection nor a loss.
        model.wifi_edge_since_us = 0;
        return;
    }
    if (model.wifi_edge_since_us <= 0 || now_us < model.wifi_edge_since_us) {
        model.wifi_edge_since_us = now_us;
        return;
    }
    const int64_t dwell_us = ready ? kWifiReadyDwellUs : kDisconnectDwellUs;
    if (now_us - model.wifi_edge_since_us < dwell_us) return;

    model.wifi_ready = ready;
    model.wifi_result_known = true;
    model.wifi_edge_since_us = 0;
    if (!provisioning) choose(request, ready ? CodexAudioCue::WifiConnected : CodexAudioCue::WifiLost, SoundPriority::Wifi);
}

// model: Successfully read provisioning lifecycle and previously observed live session.
// lan_down: The current Wi-Fi owner confirms the local link is down.
// request: Receives success only for a verified online session, or its real failure.
// Returns true while provisioning owns the local Wi-Fi transition.
// Exception: None.
bool observe_pairing(DeviceEffectsModel &model, bool lan_down, SoundRequest &request)
{
    using State = LUNASHELL::ProvisioningState;
    const auto &pairing = model.pairing.provisioning;
    if (!pairing.data_valid || pairing.data_stale || pairing.session_id == 0) {
        return false;
    }
    switch (pairing.state) {
    case State::Starting:
    case State::WaitingForApp:
    case State::CredentialsReceived:
    case State::Connecting:
        if (pairing.session_id != model.pairing_session) {
            model.pairing_session = pairing.session_id;
            model.pairing_terminal_announced = false;
        }
        return true;
    default: break;
    }
    if (model.pairing_session != pairing.session_id || model.pairing_terminal_announced) {
        return false;
    }
    if (pairing.state == State::Success) {
        if (pairing.last_error == ESP_OK && model.pairing.wifi_online) {
            model.pairing_terminal_announced = true;
            // readPairingObservation confirms a real local IP. Consume the same DHCP edge here.
            model.wifi_ready = true;
            model.wifi_result_known = true;
            model.wifi_edge_since_us = 0;
            choose(request, CodexAudioCue::WifiConnected, SoundPriority::Confirmation);
        }
        return true;
    }
    if (pairing.state == State::Failed || pairing.state == State::Poisoned) {
        model.pairing_terminal_announced = true;
        if (lan_down) {
            model.wifi_ready = false;
            model.wifi_result_known = true;
            model.wifi_edge_since_us = 0;
        }
        choose(request, CodexAudioCue::ProvisioningFailed, SoundPriority::Attention);
        return true;
    }
    return false;
}

// model: Power-state baseline retained across current PMU samples only.
// battery: Read-only PMU projection from the same acquisition used for the battery UI.
// valid: True when the complete hardware observation was read successfully.
// now_us: Current monotonic time used to reject future sample timestamps.
// request: Receives the rising edge into measured charging.
// Exception: None.
void observe_charging(DeviceEffectsModel &model, const LUNASHELL::BatterySnapshot &battery,
    bool valid, int64_t now_us, SoundRequest &request)
{
    if (!valid || !current(battery) || battery.health != LUNASHELL::DeviceHealth::Ready ||
        !battery.battery_present || battery.last_success_at_us <= 0 || battery.last_success_at_us > now_us) {
        model.charging_known = false;
        model.charging_started_us = 0;
        return;
    }
    const bool charging = std::strcmp(battery.power_state, "charging") == 0;
    if ((charging && !battery.usb_present && !battery.vbus_good) ||
        (!charging && std::strcmp(battery.power_state, "standby") != 0 &&
         std::strcmp(battery.power_state, "discharging") != 0)) {
        model.charging_known = false;
        model.charging_started_us = 0;
        return;
    }
    if (model.charging_known && !model.charging && charging) {
        model.charging_started_us = now_us;
        choose(request, CodexAudioCue::Charging, SoundPriority::Battery);
    }
    if (!charging) model.charging_started_us = 0;
    model.charging_known = true;
    model.charging = charging;
}

// model: Sequence already attempted; audio never acknowledges the visual battery banner.
// battery: Canonical threshold notice maintained by the device's battery model.
// request: Receives a dedicated battery cue, with a critical cadence at or below 5 percent.
// Exception: None.
void observe_battery(DeviceEffectsModel &model, const BatteryAlertNotice &battery, SoundRequest &request)
{
    if (battery.sequence == 0 || battery.sequence == model.battery_sequence || battery.kind == BatteryAlertKind::None) {
        return;
    }
    // A protected microphone can defer a critical alert only while this exact banner is still current.
    if (battery.kind != BatteryAlertKind::Level5 && battery.kind != BatteryAlertKind::Empty) {
        model.battery_sequence = battery.sequence;
    }
    switch (battery.kind) {
    case BatteryAlertKind::Level50:
        choose(request, CodexAudioCue::BatteryHalf, SoundPriority::Battery);
        break;
    case BatteryAlertKind::Level20:
        choose(request, CodexAudioCue::BatteryLow, SoundPriority::Battery);
        break;
    case BatteryAlertKind::Level10:
        choose(request, CodexAudioCue::BatteryCritical, SoundPriority::Battery);
        break;
    case BatteryAlertKind::Level5:
        choose(request, CodexAudioCue::BatteryCritical, SoundPriority::CriticalBattery, 2);
        break;
    case BatteryAlertKind::Empty:
        choose(request, CodexAudioCue::BatteryCritical, SoundPriority::CriticalBattery, 3);
        break;
    case BatteryAlertKind::None: break;
    }
}

// phase: Canonical input lifecycle phase, independent of AFE heartbeat freshness.
bool voice_input_stopped(LUNASHELL::VoiceInputPhase phase)
{
    using Phase = LUNASHELL::VoiceInputPhase;
    return phase == Phase::Idle || phase == Phase::Failed || phase == Phase::Cancelled ||
        phase == Phase::Unconfirmed || phase == Phase::Delivered;
}

// voice: Canonical input lifecycle and its independently sampled AFE heartbeat.
// now_us: Monotonic observation time used to reject future input timestamps.
bool voice_sound_state_known(const LUNASHELL::VoiceSnapshot &voice, int64_t now_us)
{
    if (current(voice)) return true;
    // A published idle/terminal input remains stopped when the AFE heartbeat ages.
    const bool stopped = voice.state == LUNASHELL::VoiceState::Disabled ||
        voice.state == LUNASHELL::VoiceState::Failed;
    const bool published_input = voice.input.changed_at_us > 0 && voice.input.changed_at_us <= now_us;
    return voice_input_stopped(voice.input.phase) &&
        (published_input || (stopped && voice.last_attempt_at_us > 0));
}

// model: Voice session identity and one-shot start, send and close flags.
// voice: Optional original canonical voice snapshot; absent means no voice feature.
// now_us: Monotonic time used to admit sounds only near their actual transitions.
// request: Replaces other sounds on the voice route and suppresses them during capture.
// Returns whether the shared Codex sound channel must remain suspended this tick.
// Exception: None.
bool observe_voice(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice,
    int64_t now_us, SoundRequest &request)
{
    using Phase = LUNASHELL::VoiceInputPhase;
    if (voice == nullptr) {
        return false;
    }
    if (!voice_sound_state_known(*voice, now_us)) {
        request = {};
        return true;
    }
    const auto &input = voice->input;
    if (input.started_at_us > 0 && input.started_at_us != model.voice_session_us) {
        model.voice_session_us = input.started_at_us;
        model.voice_warning_sequence = 0;
        model.voice_start_announced = false;
        model.voice_send_announced = false;
        model.voice_close_announced = false;
    }
    if (input.phase == Phase::StartCountdown) {
        request = {};
        // The start chime ends well before PCM can enter the recording.
        if (!model.voice_start_announced && input.countdown_seconds == 3 && input.changed_at_us > 0 &&
            now_us >= input.changed_at_us && now_us - input.changed_at_us <= kVoiceCountdownCueFreshnessUs) {
            model.voice_start_announced = true;
            choose(request, CodexAudioCue::VoiceStart, SoundPriority::Confirmation);
        }
        return input.countdown_seconds < 2;
    }
    const bool destination_blocked = input.phase == Phase::Failed && !input.end_sent &&
        input.failure == LUNASHELL::VoiceInputFailure::Destination;
    if ((destination_blocked || input.phase == Phase::Unconfirmed) &&
        input.started_at_us > 0 && input.changed_at_us > 0 && now_us >= input.changed_at_us) {
        // The visible terminal result owns this notice. Do not play a late Send or generic Close cue.
        if (input.end_sent) model.voice_send_announced = true;
        if (now_us - input.changed_at_us < kVoiceResultDwellUs) {
            request = {};
            if (!model.voice_close_announced) {
                const auto cue = destination_blocked ? CodexAudioCue::VoiceFailure : CodexAudioCue::VoiceUnconfirmed;
                choose(request, cue, SoundPriority::VoiceWarning, destination_blocked ? 2 : 1);
            }
        } else {
            model.voice_warning_sequence = 0;
            model.voice_close_announced = true;
        }
        return false;
    }
    if (input.end_sent && !model.voice_send_announced && input.changed_at_us > 0 && now_us >= input.changed_at_us) {
        model.voice_send_announced = true;
        // END publishes Sending again. A later PC receipt or terminal phase must never replay Send.
        if (input.phase == Phase::Sending && now_us - input.changed_at_us <= kVoiceCloseCueFreshnessUs) {
            request = {};
            choose(request, CodexAudioCue::VoiceSend, SoundPriority::Confirmation);
            return false;
        }
    }
    if (!voice_input_stopped(input.phase)) {
        request = {};
        // After END, keep the admitted send cue playing while waiting for Codex.
        return !input.end_sent;
    }
    if (input.phase != Phase::Idle && input.started_at_us > 0 && input.changed_at_us > 0 &&
        now_us >= input.changed_at_us && !model.voice_close_announced) {
        const auto age_us = now_us - input.changed_at_us;
        if (age_us < kVoiceResultDwellUs) {
            request = {};
        } else {
            model.voice_close_announced = true;
            if (age_us - kVoiceResultDwellUs <= kVoiceCloseCueFreshnessUs) {
                request = {};
                // Received only acknowledges bytes on the PC. Delivered follows successful native queue admission.
                const bool queued = input.phase == Phase::Delivered && input.end_sent && input.error == ESP_OK;
                const auto cue = queued ? CodexAudioCue::VoiceQueued :
                    input.phase == Phase::Cancelled ? CodexAudioCue::VoiceCancelled : CodexAudioCue::VoiceFailure;
                choose(request, cue, SoundPriority::Confirmation);
            }
        }
    }
    return false;
}

// request: One selected cue and its bounded repeat count.
// playback: Receives the actual owner admission result.
// Exception: Returns the original shared audio-owner error.
esp_err_t dispatch_sound(const SoundRequest &request, CodexAudioStatus &playback)
{
    return request.repetitions == 1
        ? notify_codex_audio(request.cue, playback, LUNASHELL_AUDIO_MIX_NOTICE)
        : notify_codex_audio_sequence(request.cue, request.repetitions, 150, playback);
}

// model: Retains admission and retry state for the current terminal voice result.
// request: Warning selected only within the result's visible lifetime.
// Exception: Returns the original shared-worker status or admission failure.
esp_err_t dispatch_voice_warning(DeviceEffectsModel &model, const SoundRequest &request)
{
    auto &sequence = model.voice_warning_sequence;
    auto error = observe_sound_attempt(request.cue, sequence, model.voice_close_announced);
    if (model.voice_close_announced || sequence != 0) return error;

    error = dispatch_sound(request, model.playback);
    if (error == ESP_OK && model.playback.state == CodexAudioState::Dispatched) {
        sequence = model.playback.request_sequence;
    } else if (error != ESP_OK || model.playback.state != CodexAudioState::DroppedBusy) {
        model.voice_close_announced = true;
    }
    return error;
}
} // namespace

// model: Bounded existing feedback ledger; no transport or playback owner is changed.
// request_id: Exact printable request ID whose explicit selection succeeded.
void note_device_notification_opened(DeviceEffectsModel &model, const char *request_id)
{
    if (request_id == nullptr || strnlen(request_id, 33) != 32) return;
    auto &record = event_record(model, request_id);
    record.announced_kinds |= 0x01feU; // Existing event kinds 1 through 8.
    record.speech_announced |= 1U | 4U; // Pending question and ready reply only.
    record.reminder_at_us = model.last_tick_us;
    if (model.event_sound.state == LUNASHELL::CodexEventState::Pending &&
        std::strcmp(model.event_sound.request_id, request_id) == 0) model.event_sound = {};
    if (std::strcmp(model.event_visual_request, request_id) == 0) model.event_visual_at_us = 0;
}

// model: Persistent controller initialized once after the actual codec and saved sound policy.
// Exception: Returns and retains the existing worker's original preparation error.
esp_err_t prepare_device_effects(DeviceEffectsModel &model)
{
    if (model.prepared) {
        return model.preparation_error;
    }
    constexpr lunashell_personality_audio_policy_t policy{true, 0, 200000};
    model.preparation_error = LUNASHELL_audio_prepare_personality(&policy);
    model.prepared = true;
    model.last_error = model.preparation_error;
    if (model.preparation_error != ESP_OK) {
        ESP_LOGE(kTag, "Notification audio preparation failed (%s)", esp_err_to_name(model.preparation_error));
    }
    return model.preparation_error;
}

// model: Receives the actual admission disposition and original optional failure.
// cue: Explicit pet event selected by the retired animation or boot owner.
// voice: Canonical voice observation, or null when voice is unavailable at startup.
// Exception: Returns original owner errors or NOT_FINISHED while first-boot voice state is unknown.
esp_err_t play_pet_cue(DeviceEffectsModel &model, PetCue cue, const LUNASHELL::VoiceSnapshot *voice)
{
    model.pet_audio_status = {LUNASHELL_CUE_UNAVAILABLE, ESP_OK, 0, static_cast<uint32_t>(cue)};
    if (!model.prepared || model.preparation_error != ESP_OK) {
        model.pet_audio_error = model.prepared ? model.preparation_error : ESP_ERR_INVALID_STATE;
        model.pet_audio_status.last_error = model.pet_audio_error;
        return model.pet_audio_error;
    }
    if (voice != nullptr && !voice_input_stopped(voice->input.phase)) {
        model.pet_audio_status.state = LUNASHELL_CUE_SUPPRESSED;
        return ESP_OK;
    }
    if (voice != nullptr && !voice_sound_state_known(*voice, esp_timer_get_time())) {
        // Startup may precede the first voice observation; retry the first-boot
        // melody within the display owner's existing bounded admission window.
        if (cue == PetCue::FirstBootMelody) return ESP_ERR_NOT_FINISHED;
        model.pet_audio_status.state = LUNASHELL_CUE_SUPPRESSED;
        return ESP_OK;
    }
    PetAudioClip clip{};
    auto error = pet_audio_clip(cue, clip);
    if (error == ESP_OK) {
        const auto channel = cue == PetCue::FirstBootMelody ? LUNASHELL_AUDIO_BOOT : LUNASHELL_AUDIO_PET;
        const lunashell_audio_request_t request{clip.samples, clip.sample_count, 16000,
            static_cast<uint32_t>(cue), channel, LUNASHELL_CODEX_CUE_NOTICE,
            1, 0, LUNASHELL_AUDIO_WAVE_PCM, 0, 1000, 0, 0, 0, 0, false, 0, 0};
        error = submit_audio_cue(request, model.pet_audio_status, PreferenceId::MuseLevel);
    } else {
        model.pet_audio_status.state = LUNASHELL_CUE_FAILED;
        model.pet_audio_status.last_error = error;
    }
    if (error != ESP_OK && error != model.pet_audio_error) {
        ESP_LOGW(kTag, "Pet cue %lu admission failed (%s)",
            static_cast<unsigned long>(cue), esp_err_to_name(error));
    }
    model.pet_audio_error = error;
    return error;
}

// model: Retains the optional tap result without delaying touch handling.
// voice: Latest canonical input observation, or null for builds without voice.
// Exception: None. The optional admission error stays in the effects model.
void play_device_tap_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice)
{
    if (!model.prepared || model.preparation_error != ESP_OK) return;
    if (voice != nullptr && (!voice_input_stopped(voice->input.phase) ||
            !voice_sound_state_known(*voice, esp_timer_get_time()))) return;

    // The shared audio owner applies volume, Sounds and quiet-hours policy
    // without waiting for playback on this touch path.
    lunashell_audio_cue_status_t status{};
    const lunashell_audio_request_t request{kTapPcm.data(), kTapPcm.size(), kTapRateHz,
        kTapCue, LUNASHELL_AUDIO_CODEX, LUNASHELL_CODEX_CUE_NOTICE, 1, 0,
        LUNASHELL_AUDIO_WAVE_PCM, 0, 1000, 0, 0, 0, 0, false, 0, 0, LUNASHELL_AUDIO_MIX_EFFECT};
    const auto error = submit_audio_cue(request, status, PreferenceId::TouchLevel);
    if (error != ESP_OK && error != model.tap_audio_error) {
        ESP_LOGW(kTag, "Tap cue admission failed (%s)", esp_err_to_name(error));
    }
    model.tap_audio_error = error;
}

// model: Retains the optional confirmation's actual admission result.
// voice: Current voice observation, or null when voice is excluded.
// Exception: None. The optional admission error stays in the effects model.
void play_device_preference_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice)
{
    if (!model.prepared || model.preparation_error != ESP_OK) return;
    if (voice != nullptr && (!voice_input_stopped(voice->input.phase) ||
            !voice_sound_state_known(*voice, esp_timer_get_time()))) return;
    lunashell_audio_cue_status_t status{};
    const lunashell_audio_request_t request{kPreferencePcm.data(), kPreferencePcm.size(), kTapRateHz,
        kPreferenceCue, LUNASHELL_AUDIO_CODEX, LUNASHELL_CODEX_CUE_NOTICE, 1, 0,
        LUNASHELL_AUDIO_WAVE_PCM, 0, 1000, 0, 0, 0, 0, false, 0, 0, LUNASHELL_AUDIO_MIX_EFFECT};
    const auto error = submit_audio_cue(request, status, PreferenceId::TouchLevel);
    if (error != ESP_OK && error != model.preference_audio_error) {
        ESP_LOGW(kTag, "Preference cue admission failed (%s)", esp_err_to_name(error));
    }
    model.preference_audio_error = error;
}

// model: Retains the optional confirmed-bookmark admission result.
// voice: Current voice observation, or null when voice is excluded.
// Exception: None. The optional admission error stays in the effects model.
void play_device_bookmark_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice)
{
    if (!model.prepared || model.preparation_error != ESP_OK) return;
    if (voice != nullptr && (!voice_input_stopped(voice->input.phase) ||
            !voice_sound_state_known(*voice, esp_timer_get_time()))) return;
    CodexAudioStatus status{};
    const auto error = notify_codex_audio(CodexAudioCue::BookmarkSaved, status, LUNASHELL_AUDIO_MIX_EFFECT);
    if (error != ESP_OK && error != model.bookmark_audio_error) {
        ESP_LOGW(kTag, "Bookmark cue admission failed (%s)", esp_err_to_name(error));
    }
    model.bookmark_audio_error = error;
}

// model: Retains the optional Events navigation cue's actual admission result.
// voice: Current voice observation, or null when voice is excluded.
// Exception: None. The optional admission error stays in the effects model.
void play_device_questions_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice)
{
    if (!model.prepared || model.preparation_error != ESP_OK) return;
    if (voice != nullptr && (!voice_input_stopped(voice->input.phase) ||
            !voice_sound_state_known(*voice, esp_timer_get_time()))) return;
    CodexAudioStatus status{};
    const auto error = notify_codex_audio(CodexAudioCue::QuestionsOpen, status, LUNASHELL_AUDIO_MIX_EFFECT);
    if (error != ESP_OK && error != model.questions_audio_error) {
        ESP_LOGW(kTag, "Questions navigation cue admission failed (%s)", esp_err_to_name(error));
    }
    model.questions_audio_error = error;
}

// model: Retains the optional current-activity navigation cue's actual result.
// voice: Current voice observation, or null when voice is excluded.
// Exception: None. The optional admission error stays in the effects model.
void play_device_activity_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice)
{
    if (!model.prepared || model.preparation_error != ESP_OK) return;
    if (voice != nullptr && (!voice_input_stopped(voice->input.phase) ||
            !voice_sound_state_known(*voice, esp_timer_get_time()))) return;
    CodexAudioStatus status{};
    const auto error = notify_codex_audio(CodexAudioCue::ActivityOpen, status, LUNASHELL_AUDIO_MIX_EFFECT);
    if (error != ESP_OK && error != model.activity_audio_error) {
        ESP_LOGW(kTag, "Activity navigation cue admission failed (%s)", esp_err_to_name(error));
    }
    model.activity_audio_error = error;
}

// model: Retains optional admission failures without waiting for the speaker.
// voice: Current canonical voice observation, or null when voice is excluded.
// Exception: None. The optional admission error stays in the effects model.
void play_device_key_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice)
{
    if (!model.prepared || model.preparation_error != ESP_OK) return;
    if (voice != nullptr && (!voice_input_stopped(voice->input.phase) ||
            !voice_sound_state_known(*voice, esp_timer_get_time()))) return;
    lunashell_audio_cue_status_t status{};
    const lunashell_audio_request_t request{kTapPcm.data(), 320, kTapRateHz,
        kKeyCue, LUNASHELL_AUDIO_CODEX, LUNASHELL_CODEX_CUE_NOTICE, 1, 0,
        LUNASHELL_AUDIO_WAVE_PCM, 0, 1000, 0, 0, 0, 0, false, 0, 0, LUNASHELL_AUDIO_MIX_EFFECT};
    const auto error = submit_audio_cue(request, status, PreferenceId::KeyLevel);
    if (error != ESP_OK && error != model.tap_audio_error) {
        ESP_LOGW(kTag, "Keyboard cue admission failed (%s)", esp_err_to_name(error));
    }
    model.tap_audio_error = error;
}

// model: Retains the optional wake chime's admission result.
// voice: Current voice observation, or null where voice is excluded.
// Exception: None. The optional admission error stays in the effects model.
void play_device_wake_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice)
{
    if (!model.prepared || model.preparation_error != ESP_OK) return;
    if (voice != nullptr && (!voice_input_stopped(voice->input.phase) ||
            !voice_sound_state_known(*voice, esp_timer_get_time()))) return;
    lunashell_audio_cue_status_t status{};
    const lunashell_audio_request_t request{kWakePcm.data(), kWakePcm.size(), kTapRateHz,
        kWakeCue, LUNASHELL_AUDIO_CODEX, LUNASHELL_CODEX_CUE_NOTICE, 1, 0,
        LUNASHELL_AUDIO_WAVE_PCM, 0, 1000, 0, 0, 0, 0, false, 0, 0, LUNASHELL_AUDIO_MIX_EFFECT};
    const auto error = submit_audio_cue(request, status, PreferenceId::TouchLevel);
    if (error != ESP_OK && error != model.wake_audio_error) {
        ESP_LOGW(kTag, "Wake cue admission failed (%s)", esp_err_to_name(error));
    }
    model.wake_audio_error = error;
}

// model: Retains the jump cue's admission result without changing the pet state.
// voice: Current voice observation, or null when voice is excluded.
// Exception: None. The optional admission error stays in the effects model.
void play_device_jump_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice)
{
    if (!model.prepared || model.preparation_error != ESP_OK) return;
    if (voice != nullptr && (!voice_input_stopped(voice->input.phase) ||
            !voice_sound_state_known(*voice, esp_timer_get_time()))) return;
    lunashell_audio_cue_status_t status{};
    const lunashell_audio_request_t request{kJumpPcm.data(), kJumpPcm.size(), kTapRateHz,
        kJumpCue, LUNASHELL_AUDIO_CODEX, LUNASHELL_CODEX_CUE_NOTICE, 1, 0,
        LUNASHELL_AUDIO_WAVE_PCM, 0, 1000, 0, 0, 0, 0, false, 0, 0, LUNASHELL_AUDIO_MIX_EFFECT};
    const auto error = submit_audio_cue(request, status, PreferenceId::MuseLevel);
    if (error != ESP_OK && error != model.jump_audio_error) {
        ESP_LOGW(kTag, "Jump cue admission failed (%s)", esp_err_to_name(error));
    }
    model.jump_audio_error = error;
}

// cue: Existing immutable authored clip selected for a visible pet expression.
// status: Receives the independent pet-channel admission result.
// Exception: Returns an unknown asset or the original shared-owner failure.
static esp_err_t notify_pet_expression(CodexAudioCue cue, lunashell_audio_cue_status_t &status)
{
    for (const auto &clip : CodexAudioAssets::clips) {
        if (clip.cue != cue) continue;
        if (clip.sample_rate_hz != 16000) return ESP_ERR_INVALID_SIZE;
        const lunashell_audio_request_t request{clip.samples, clip.sample_count, clip.sample_rate_hz,
            static_cast<uint32_t>(cue), LUNASHELL_AUDIO_PET, LUNASHELL_CODEX_CUE_NOTICE,
            1, 0, LUNASHELL_AUDIO_WAVE_PCM, 0, 1000, 0, 0, 0, 0, false, 0, 0, LUNASHELL_AUDIO_MIX_EFFECT};
        return submit_audio_cue(request, status, PreferenceId::MuseLevel);
    }
    return ESP_ERR_NOT_FOUND;
}

// symbol: Visual manga overlay identity.
// Exception: None. An absent or unsupported symbol has no variants.
static std::array<CodexAudioCue, 3> muse_variants(MuseSymbol symbol)
{
    using Cue = CodexAudioCue;
    switch (symbol) {
    case MuseSymbol::Question: return {Cue::MuseQuestionA, Cue::MuseQuestionB, Cue::MuseQuestionC};
    case MuseSymbol::Exclamation: return {Cue::MuseExclamationA, Cue::MuseExclamationB, Cue::MuseExclamationC};
    case MuseSymbol::Idea: return {Cue::MuseIdeaA, Cue::MuseIdeaB, Cue::MuseIdeaC};
    case MuseSymbol::Thinking: return {Cue::MuseThinkingA, Cue::MuseThinkingB, Cue::MuseThinkingC};
    case MuseSymbol::Heart: return {Cue::MuseHeartA, Cue::MuseHeartB, Cue::MuseHeartC};
    case MuseSymbol::Sweat: return {Cue::MuseSweatA, Cue::MuseSweatB, Cue::MuseSweatC};
    case MuseSymbol::Tension: return {Cue::MuseTensionA, Cue::MuseTensionB, Cue::MuseTensionC};
    case MuseSymbol::Sleep: return {Cue::MuseSleepA, Cue::MuseSleepB, Cue::MuseSleepC};
    case MuseSymbol::None:
    case MuseSymbol::Count: break;
    }
    return {};
}

// emotion: Visible expression identity.
// Exception: None. A third entry of None marks a two-variant family.
static std::array<CodexAudioCue, 3> muse_variants(MuseEmotion emotion)
{
    using Cue = CodexAudioCue;
    switch (emotion) {
    case MuseEmotion::Joy: return {Cue::MuseJoyA, Cue::MuseJoyB, Cue::None};
    case MuseEmotion::Fear: return {Cue::MuseFearA, Cue::MuseFearB, Cue::None};
    case MuseEmotion::Sadness: return {Cue::MuseSadnessA, Cue::MuseSadnessB, Cue::None};
    case MuseEmotion::Crying: return {Cue::MuseCryingA, Cue::MuseCryingB, Cue::None};
    case MuseEmotion::None:
    case MuseEmotion::Count: break;
    }
    return {};
}

// model: Retains per-family rotation and the optional cue's original admission error.
// symbol: One newly presented manga overlay, or None.
// emotion: One newly presented expression. When both describe one reaction, its expression selects the sound.
// voice: Current voice observation used to avoid interrupting capture.
// Exception: Returns invalid arguments or the original audio worker error. Busy and suppressed attempts keep their variant.
lunashell_audio_cue_status_t play_device_muse_cue(DeviceEffectsModel &model, MuseSymbol symbol, MuseEmotion emotion,
    const LUNASHELL::VoiceSnapshot *voice)
{
    lunashell_audio_cue_status_t status{LUNASHELL_CUE_UNAVAILABLE, ESP_OK, 0, 0};
    if (!model.prepared || model.preparation_error != ESP_OK) {
        status.last_error = model.prepared ? model.preparation_error : ESP_ERR_INVALID_STATE;
        return status;
    }
    const auto symbol_index = static_cast<std::size_t>(symbol);
    const auto emotion_index = static_cast<std::size_t>(emotion);
    if (symbol_index >= model.muse_symbol_next.size() || emotion_index >= model.muse_emotion_next.size()) {
        ESP_LOGW(kTag, "Muse cue rejected: symbol=%u emotion=%u", static_cast<unsigned>(symbol),
            static_cast<unsigned>(emotion));
        return {LUNASHELL_CUE_FAILED, ESP_ERR_INVALID_ARG, 0, 0};
    }
    const bool expressive = emotion != MuseEmotion::None;
    const auto variants = expressive ? muse_variants(emotion) : muse_variants(symbol);
    if (variants.front() == CodexAudioCue::None) {
        status.state = LUNASHELL_CUE_SUPPRESSED;
        return status;
    }
    if (voice != nullptr && (!voice_input_stopped(voice->input.phase) ||
            !voice_sound_state_known(*voice, esp_timer_get_time()))) {
        status.state = LUNASHELL_CUE_SUPPRESSED;
        return status;
    }
    auto &next_variant = expressive ? model.muse_emotion_next[emotion_index] : model.muse_symbol_next[symbol_index];
    const auto cue = variants[next_variant];
    const auto error = notify_pet_expression(cue, status);
    if (error != ESP_OK && error != model.muse_audio_error) {
        ESP_LOGW(kTag, "Muse cue 0x%x failed (%s)", static_cast<unsigned>(cue), esp_err_to_name(error));
    }
    model.muse_audio_error = error;
    if (error != ESP_OK) {
        status.state = LUNASHELL_CUE_FAILED;
        status.last_error = error;
    } else if (status.state == LUNASHELL_CUE_DISPATCHED) {
        const uint8_t variant_count = variants.back() == CodexAudioCue::None ? 2U : 3U;
        next_variant = static_cast<uint8_t>((next_variant + 1U) % variant_count);
    }
    return status;
}

// model: Retains the observed working-animation cue's admission result.
// voice: Current canonical voice observation, or null when voice is excluded.
lunashell_audio_cue_status_t play_device_working_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice)
{
    lunashell_audio_cue_status_t status{LUNASHELL_CUE_UNAVAILABLE, ESP_OK, 0, 0};
    if (!model.prepared || model.preparation_error != ESP_OK) {
        status.last_error = model.prepared ? model.preparation_error : ESP_ERR_INVALID_STATE;
        return status;
    }
    if (voice != nullptr && (!voice_input_stopped(voice->input.phase) ||
            !voice_sound_state_known(*voice, esp_timer_get_time()))) {
        status.state = LUNASHELL_CUE_SUPPRESSED;
        return status;
    }
    const auto error = notify_pet_expression(CodexAudioCue::Working, status);
    if (error != ESP_OK && error != model.muse_audio_error) {
        ESP_LOGW(kTag, "Muse working cue failed (%s)", esp_err_to_name(error));
    }
    model.muse_audio_error = error;
    if (error != ESP_OK) {
        status.state = LUNASHELL_CUE_FAILED;
        status.last_error = error;
    }
    return status;
}

// text: Bounded, null-terminated label or opaque identity from the snapshot.
// seed: Hash state when combining the two parts of a followed turn.
// Exception: None.
static uint64_t hash_sound_identity(const char *text, uint64_t seed = 14695981039346656037ULL)
{
    while (*text) seed = (seed ^ static_cast<uint8_t>(*text++)) * 1099511628211ULL;
    return seed == 0 ? 1U : seed;
}

// technical: Correlated observation with its receiver timestamp.
// age_at_receive_us: Source age sent by the host. The receiver can only make it older.
// now_us: Receiver monotonic time.
// Exception: None. Returns zero when the admission window is no longer open.
static int64_t cody_now_sound_deadline(const LUNASHELL::CodexTechnicalSnapshot &technical,
    uint64_t age_at_receive_us, int64_t now_us)
{
    constexpr uint64_t kFreshSoundUs = 4000000;
    if (age_at_receive_us >= kFreshSoundUs || technical.received_at_us <= 0 || now_us < technical.received_at_us) {
        return 0;
    }
    const auto remaining_at_receive_us = static_cast<int64_t>(kFreshSoundUs - age_at_receive_us);
    return now_us - technical.received_at_us < remaining_at_receive_us
        ? technical.received_at_us + remaining_at_receive_us : 0;
}

// model: Retains the audible edge and the optional shared speaker error.
// observation: Live and visible projection, null if the page or source is unavailable.
// phase: Visible pose eligible for a cue, or Quiet.
// voice: Current voice observation or null when disabled in the build.
// now_us: Receiver monotonic time.
// Exception: None. Suppressed sounds are consumed so resuming sound cannot replay them.
void update_cody_now_sound(DeviceEffectsModel &model, const LUNASHELL::CodexTechnicalObservation *observation,
    CodyNowSoundPhase phase, const LUNASHELL::VoiceSnapshot *voice, int64_t now_us)
{
    auto &sound = model.cody_now_sound;
    if (observation == nullptr || !model.prepared || model.preparation_error != ESP_OK) {
        sound = {};
        return;
    }
    const auto &activity = observation->link.activity;
    const auto &technical = observation->technical;
    if (!technical.data_valid || technical.data_stale || technical.last_error != ESP_OK ||
        technical.revision != activity.revision || std::strcmp(technical.chat_id, activity.chat_id) != 0 ||
        activity.chat_id[0] == '\0' || technical.turn_id[0] == '\0' ||
        std::strspn(technical.turn_id, "0") == sizeof(technical.turn_id) - 1) {
        sound = {};
        return;
    }
    const auto turn = hash_sound_identity(technical.turn_id, hash_sound_identity(activity.chat_id));
    const auto command = activity.state == LUNASHELL::CodexActivityState::Running
        ? hash_sound_identity(activity.description) : 0;
    const bool compacting = phase == CodyNowSoundPhase::Compacting;
    const auto compaction = compacting && technical.compaction_valid &&
        technical.compaction == LUNASHELL::CodexCompactionState::Active ? technical.compaction_sequence : 0;
    if (sound.turn != turn) {
        // Opening the page, reconnecting or changing chats establishes a baseline. A retained pose stays quiet.
        sound = {turn, command, compaction, 0, CodexAudioCue::None, compacting};
        return;
    }
    if (compacting) {
        if (!sound.compacting || compaction == 0) sound.pending = CodexAudioCue::None;
        if (compaction != 0 && compaction != sound.compaction_sequence) {
            sound.compaction_sequence = compaction;
            sound.deadline_us = technical.compaction_age_valid
                ? cody_now_sound_deadline(technical, technical.compaction_age_at_receive_us, now_us) : 0;
            sound.pending = CodexAudioCue::MuseTensionA;
        }
    } else if (sound.compacting || command != sound.command_label) {
        sound.pending = CodexAudioCue::None;
        if (!sound.compacting && phase == CodyNowSoundPhase::Typing && command != 0 && technical.activity_age_valid) {
            sound.deadline_us = cody_now_sound_deadline(technical, technical.activity_age_at_receive_us, now_us);
            sound.pending = CodexAudioCue::Editing;
        }
    }
    sound.compacting = compacting;
    sound.command_label = command;
    if (phase == CodyNowSoundPhase::Quiet) sound.pending = CodexAudioCue::None;
    if (sound.pending == CodexAudioCue::None) return;
    if (now_us >= sound.deadline_us || (voice != nullptr &&
        (!voice_input_stopped(voice->input.phase) || !voice_sound_state_known(*voice, now_us)))) {
        sound.pending = CodexAudioCue::None;
        return;
    }
    lunashell_audio_cue_status_t status{};
    const auto error = notify_pet_expression(sound.pending, status);
    if (error != ESP_OK && error != model.muse_audio_error) {
        ESP_LOGW(kTag, "Cody Now cue 0x%x failed (%s)", static_cast<unsigned>(sound.pending), esp_err_to_name(error));
    }
    model.muse_audio_error = error;
    if (error != ESP_OK || status.state != LUNASHELL_CUE_DROPPED_BUSY) sound.pending = CodexAudioCue::None;
}

// model: Retained effect identities and canonical projection scratch, never a scene-owned cache.
// status: Existing canonical status used for source admission and connection edges.
// status_valid: Read success for status; false never manufactures a disconnection event.
// hardware: Canonical local Wi-Fi and PMU observations already acquired by the dashboard.
// hardware_valid: Read success of the hardware projection, independent of app presence.
// battery: Existing warning identity without altering its independent visual acknowledgment.
// voice: Optional already-read canonical recording observation.
// now_us: Monotonic time for expiry, debouncing and reminder policy.
// startup_wifi_offline: The startup owner's saved-network wait has settled offline.
// Exception: Preserves the first original read or playback error, logging only cause changes.
esp_err_t update_device_effects(DeviceEffectsModel &model,
    const LUNASHELL::CodexPresenceStatus &status, bool status_valid,
    const LUNASHELL::HardwareStatus &hardware, bool hardware_valid,
    const BatteryAlertNotice &battery, const LUNASHELL::VoiceSnapshot *voice, int64_t now_us,
    bool startup_wifi_offline)
{
    SoundRequest request{};
    auto &snapshots = LUNASHELL::DeviceSnapshotService::instance();
    model.event_error = snapshots.readCodexEventObservation(model.event);
    model.pairing_error = snapshots.readPairingObservation(model.pairing);
    const bool source_current = status_valid && current(status.codex_link) && status.codex_app_open &&
        status.codex_link_state == LUNASHELL::CodexLinkState::Connected;
    const bool previously_online = model.event_online;
    const bool cadence_gap = model.last_tick_us > 0 &&
        (now_us < model.last_tick_us || now_us - model.last_tick_us > 5000000);
    model.last_tick_us = now_us;
    model.event_online = model.event_error == ESP_OK && source_current && current(model.event);
    if (cadence_gap || !previously_online || !model.event_online) {
        // Standby/source gaps cannot accumulate overdue reminders. New request IDs
        // still get their initial notice; previously consumed IDs stay consumed.
        for (auto &record : model.recent_events) {
            if (record.reminder_at_us > 0) {
                record.reminder_at_us = now_us;
            }
        }
    }
    if (cadence_gap) {
        model.event_sound = {};
        model.connection_known = false;
        model.charging_known = false;
        model.charging_started_us = 0;
        model.connection_lost_at_us = 0;
        model.wifi_edge_since_us = 0;
    }
    observe_event(model, now_us, request);
    const auto event_sound_error = select_event_sound(model, request);
    const auto &wifi = hardware.wifi;
    const bool wifi_known = hardware_valid && wifi.connection_state_valid && !wifi.data_stale;
    const bool lan_ready = wifi_known && wifi.started && wifi.connected && wifi.ip_acquired && wifi.ip_address[0] != '\0';
    const bool lan_down = wifi_known && (!wifi.started || !wifi.connected);
    const bool provisioning = model.pairing_error == ESP_OK && observe_pairing(model, lan_down, request);
    observe_wifi(model, wifi, hardware_valid, now_us, startup_wifi_offline, provisioning, request);
    // Unknown hardware cannot start a recovery ledger or charge a disconnection dwell.
    if (wifi_known) observe_connection(model, status, status_valid, lan_ready, now_us, request);
    else model.connection_lost_at_us = 0;
    if (hardware_valid && current(hardware.battery)) observe_battery(model, battery, request);
    observe_charging(model, hardware.battery, hardware_valid, now_us, request);
    const SoundRequest critical = request.priority == SoundPriority::CriticalBattery ? request : SoundRequest{};
    const bool suspended = observe_voice(model, voice, now_us, request);
    if (!suspended && critical.priority == SoundPriority::CriticalBattery &&
        (voice == nullptr || voice_input_stopped(voice->input.phase) || voice->input.end_sent)) {
        request = critical;
        model.battery_sequence = battery.sequence;
    }
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
    const auto speech_error = observe_event_speech(model, now_us, suspended);
    if (speech_error != ESP_OK && speech_error != model.event_speech_error) {
        ESP_LOGW(kTag, "Optional event speech unavailable (%s)", esp_err_to_name(speech_error));
    }
    model.event_speech_error = speech_error;
#endif
    // Optional audio failure must not suppress the independent attention model.
    const auto suspend_error = model.prepared && model.preparation_error == ESP_OK
        ? set_codex_audio_suspended(suspended) : model.preparation_error;
    esp_err_t error = model.event_error != ESP_OK ? model.event_error : model.pairing_error;
    if (error == ESP_OK) {
        error = event_sound_error != ESP_OK ? event_sound_error : suspend_error;
    }
    if (!suspended && suspend_error == ESP_OK && request.cue != CodexAudioCue::None) {
        const auto sound_error = request.priority == SoundPriority::VoiceWarning
            ? dispatch_voice_warning(model, request) : dispatch_sound(request, model.playback);
        if (request.priority == SoundPriority::EventNotice) {
            if (sound_error == ESP_OK && model.playback.state == CodexAudioState::Dispatched) {
                model.event_sound.request_sequence = model.playback.request_sequence;
            } else if (sound_error != ESP_OK || model.playback.state != CodexAudioState::DroppedBusy) {
                model.event_sound = {};
            }
        }
        if (error == ESP_OK) {
            error = sound_error;
        }
    }
    if (error != ESP_OK && error != model.last_error) {
        ESP_LOGW(kTag, "Optional notification effect failed (%s)", esp_err_to_name(error));
    }
    model.last_error = error;
    return error;
}

// model: Latest canonical event with real source health, independent of its UI route.
bool device_effects_require_attention(const DeviceEffectsModel &model)
{
    using Kind = LUNASHELL::CodexEventKind;
    return model.event_online && model.event.state == LUNASHELL::CodexEventState::Pending &&
        (model.event.expires_at_us <= 0 || model.last_tick_us < model.event.expires_at_us) &&
        (model.event.kind == Kind::Question || model.event.kind == Kind::ApprovalOnPc ||
         model.event.kind == Kind::ReplyReady);
}

} // namespace CODY
