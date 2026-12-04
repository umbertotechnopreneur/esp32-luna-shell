#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "CODY_battery_alerts.hpp"
#include "CODY_codex_audio.hpp"
#include "CODY_muse_style.hpp"
#include "CODY_pet_audio.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_platform.h"

namespace CODY {

inline constexpr int64_t kVoiceResultDwellUs = 3000000;

// Recent request identities prevent navigation, refresh and reconnect from replaying notices.
struct DeviceEventSoundRecord {
    char request_id[33]{};
    int64_t reminder_at_us = 0;
    uint16_t announced_kinds = 0;
    uint8_t speech_announced = 0;
    uint16_t reply_segment_announced = 0;
    bool reply_segment_valid = false;
    bool delivery_announced = false;
};

// One current event may wait briefly for the shared speaker.
struct DeviceEventSound {
    char request_id[33]{};
    LUNASHELL::CodexEventState state = LUNASHELL::CodexEventState::None;
    CodexAudioCue cue = CodexAudioCue::None;
    int64_t deadline_us = 0;
    uint32_t request_sequence = 0;
};

enum class CodyNowSoundPhase : uint8_t { Quiet, Typing, Compacting };

struct CodyNowSound {
    uint64_t turn = 0;
    uint64_t command_label = 0;
    uint64_t compaction_sequence = 0;
    int64_t deadline_us = 0;
    CodexAudioCue pending = CodexAudioCue::None;
    bool compacting = false;
};

// Retained by CharacterModel, never by a scene or a second polling task.
// The large event observation stays off the display worker's nested call stack.
struct DeviceEffectsModel {
    LUNASHELL::CodexEventSnapshot event{};
    LUNASHELL::PairingObservation pairing{};
    std::array<DeviceEventSoundRecord, 16> recent_events{};
    DeviceEventSound event_sound{};
    CodyNowSound cody_now_sound{};
    CodexAudioStatus playback{};
    esp_err_t boot_audio_error = ESP_ERR_INVALID_STATE;
    esp_err_t tap_audio_error = ESP_OK;
    esp_err_t preference_audio_error = ESP_OK;
    esp_err_t bookmark_audio_error = ESP_OK;
    esp_err_t questions_audio_error = ESP_OK;
    esp_err_t activity_audio_error = ESP_OK;
    esp_err_t muse_audio_error = ESP_OK;
    esp_err_t wake_audio_error = ESP_OK;
    esp_err_t jump_audio_error = ESP_OK;
    esp_err_t pet_audio_error = ESP_OK;
    esp_err_t event_speech_error = ESP_OK;
    uint32_t reply_speech_request_id = 0;
    uint16_t reply_speech_segment = 0;
    char reply_speech_event_id[33]{};
    int64_t next_event_speech_attempt_us = 0;
    lunashell_audio_cue_status_t pet_audio_status{};
    esp_err_t preparation_error = ESP_ERR_INVALID_STATE;
    esp_err_t event_error = ESP_ERR_INVALID_STATE;
    esp_err_t pairing_error = ESP_ERR_INVALID_STATE;
    esp_err_t last_error = ESP_OK;
    int64_t last_tick_us = 0;
    int64_t event_visual_at_us = 0;
    uint32_t event_visual_sequence = 0;
    char event_visual_request[33]{};
    LUNASHELL::CodexEventKind event_visual_kind = LUNASHELL::CodexEventKind::None;
    int64_t connection_lost_at_us = 0;
    int64_t peer_recovery_after_us = 0;
    int64_t wifi_edge_since_us = 0;
    int64_t charging_started_us = 0;
    int64_t voice_session_us = 0;
    uint32_t battery_sequence = 0;
    uint32_t pairing_session = 0;
    uint32_t voice_warning_sequence = 0;
    std::array<uint8_t, static_cast<std::size_t>(MuseSymbol::Count)> muse_symbol_next{};
    std::array<uint8_t, static_cast<std::size_t>(MuseEmotion::Count)> muse_emotion_next{};
    uint8_t next_event_slot = 0;
    bool prepared = false;
    bool boot_cue_requested = false;
    bool connection_known = false;
    bool connected = false;
    bool charging_known = false;
    bool charging = false;
    bool wifi_ready = false;
    bool wifi_result_known = false;
    bool event_online = false;
    bool event_speech_pending = false;
    bool pairing_terminal_announced = false;
    bool voice_start_announced = false;
    bool voice_send_announced = false;
    bool voice_close_announced = false;
};
static_assert(sizeof(DeviceEffectsModel) <= 4608,
    "Device effects retain bounded observations and identities in the character owner");

// model: Persistent effects state, initialized after the audio driver and sound preference.
// Exception: Returns the original shared audio-worker preparation error; no silent fallback.
esp_err_t prepare_device_effects(DeviceEffectsModel &model);

// model: Existing feedback ledger owned by the character runtime.
// request_id: Exact remote notification whose explicit open was admitted.
// Navigation consumes initial cues only; recipient-confirmed delivery cues remain independent.
void note_device_notification_opened(DeviceEffectsModel &model, const char *request_id);

// model: Retains the pet cue's actual shared-worker admission outcome.
// cue: Explicit visual or boot event, never an inferred Codex action.
// voice: Current voice observation, or null when voice input is excluded.
// Exception: Returns original owner errors or NOT_FINISHED while first-boot voice state is unknown.
esp_err_t play_pet_cue(DeviceEffectsModel &model, PetCue cue, const LUNASHELL::VoiceSnapshot *voice);

// model: Retains optional admission errors from the shared audio owner.
// voice: Latest canonical voice observation, or null when voice is excluded.
// No replay is queued when the contact occurs during capture or playback.
void play_device_tap_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice);

// model: Retains the completed preference cue's real admission error.
// voice: Latest canonical voice observation, or null when voice is excluded.
// No replay is queued when capture or playback already owns audio.
void play_device_preference_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice);

// model: Retains the confirmed bookmark cue's actual admission error.
// voice: Current voice observation, or null when voice is excluded.
void play_device_bookmark_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice);

// model: Retains the optional question-navigation cue's admission error.
// voice: Current voice observation, or null when voice is excluded.
void play_device_questions_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice);

// model: Retains the optional current-activity navigation cue's admission error.
// voice: Current voice observation, or null when voice is excluded.
void play_device_activity_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice);

// model: Retains the optional keyboard cue's admission error.
// voice: Current voice observation, or null when voice is excluded.
void play_device_key_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice);

// model: Retains the optional wake chime's original admission error.
// voice: Current voice observation, or null when voice is excluded.
void play_device_wake_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice);

// model: Retains the jump cue's original admission error.
// voice: Current voice observation, or null when voice is excluded.
// Call exactly once for a real pet jump animation, never for an unrelated pose.
void play_device_jump_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice);

// model: Owns the next variant per visual family and retains the admission error.
// symbol: Manga overlay confirmed by the display, or None.
// emotion: Visible expression, or None. If both values describe one reaction, the expression supplies its sound.
// voice: Canonical voice observation, or null when the feature is excluded.
// Exception: Returns invalid arguments or the shared worker's actual admission result. Busy retries keep their variant.
lunashell_audio_cue_status_t play_device_muse_cue(DeviceEffectsModel &model, MuseSymbol symbol, MuseEmotion emotion,
    const LUNASHELL::VoiceSnapshot *voice);

// model: Retains the cue's original admission result.
// voice: Current voice observation, or null when voice input is excluded.
// Returns the actual shared-worker disposition; a busy caller may retry while visible.
lunashell_audio_cue_status_t play_device_working_cue(DeviceEffectsModel &model, const LUNASHELL::VoiceSnapshot *voice);

// model: Owns the last visible Codex turn and any pending optional sound.
// observation: The live observation of the retired Cody Now frame, or null if the page or source is unavailable.
// phase: The frame's visible sound-eligible pose, or Quiet.
// voice: Current canonical voice observation, or null when voice input is excluded.
// now_us: Current monotonic time used for admission and expiry.
// Exception: None. The original playback error is retained and logged by the effects owner.
void update_cody_now_sound(DeviceEffectsModel &model, const LUNASHELL::CodexTechnicalObservation *observation,
    CodyNowSoundPhase phase, const LUNASHELL::VoiceSnapshot *voice, int64_t now_us);

// model: Sole owner of consumed event identities and observed playback disposition.
// status: Already-aged connection snapshot shared with the device model.
// status_valid: True only after the canonical status projection was read successfully.
// hardware: Canonical local Wi-Fi and PMU observations already acquired by the dashboard.
// hardware_valid: Read success of the hardware projection, independent of app presence.
// battery: Current canonical threshold notice; its sequence admits at most one sound.
// voice: Optional current voice snapshot, null when the feature is absent.
// now_us: Monotonic runtime time, never a wall clock or a scene animation clock.
// startup_wifi_offline: The saved-network startup wait settled without a local Wi-Fi lease.
// Exception: Returns the first original projection/admission failure and retains its cause.
esp_err_t update_device_effects(DeviceEffectsModel &model,
    const LUNASHELL::CodexPresenceStatus &status, bool status_valid,
    const LUNASHELL::HardwareStatus &hardware, bool hardware_valid,
    const BatteryAlertNotice &battery, const LUNASHELL::VoiceSnapshot *voice, int64_t now_us,
    bool startup_wifi_offline = false);

// model: Last successfully observed canonical event and its current source health.
// Attention is presentation-independent; hidden pages cannot silence a pending question.
bool device_effects_require_attention(const DeviceEffectsModel &model);

} // namespace CODY
