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

#pragma once
#include "esp_err.h"
#include <cstdint>
#include "CODY_settings_model.hpp"

namespace CODY {
enum class PreferenceId : uint8_t {
    ShakeWake = 0, AutoRotate = 1, Sounds = 2, Orientation = 3, Brightness = 5,
    Dictation = 6, Screensaver = 7, SynthEnabled = 8, SynthVolume = 9, SynthVoice = 10,
    AssistantQuotaRing = 11, BatteryRing = 12, AutoTime = 13,
    PlaybackVolume = 15, MicrophoneGain = 16,
    QuietEnabled = 14, QuietStart = 17, QuietEnd = 18,
    Sofia = 19, CounterMode = 20, WeeklyAlarm = 21, IdleMode = 22, IdleDelay = 23, EventCody = 24, Parallax = 25, CharacterTheme = 26,
    CounterPin = 27, ScreensaverClock = 28, ScreensaverDelaySeconds = 29,
    DeskMode = 30, BatteryDim = 31, TimeZone = 32,
    // Stable NVS order, four bytes per word. Keep display order independent.
    LocalVoiceLevel = 33, ReplyLevel = 34, LiveLevel = 35, ListenLevel = 36,
    MuseLevel = 37, AlertLevel = 38, TouchLevel = 39, TourLevel = 40,
    ListenBoost = 41, ListenLowCut = 42, ListenPresence = 43, ListenHighCut = 44,
    SpeechRate = 45, SpeechPitch = 46, SpeechRange = 47, KeyLevel = 48,
    SideButtons = 49,
};

// id: Stable setting identity from the settings owner.
// Exception: None. Unrelated identities are rejected.
constexpr bool is_audio_mix(PreferenceId id)
{
    return id >= PreferenceId::LocalVoiceLevel && id <= PreferenceId::KeyLevel;
}

// id: Audio setting previously checked by is_audio_mix.
// Exception: None. The offset maps to a fixed byte in the corresponding NVS word.
constexpr unsigned audio_mix_index(PreferenceId id)
{
    return static_cast<unsigned>(id) - static_cast<unsigned>(PreferenceId::LocalVoiceLevel);
}

// id: Audio level, speech parameter or Listen-only processing setting.
// Exception: None. Processing options have four selectable positions each.
constexpr unsigned audio_mix_max(PreferenceId id)
{
    if (id == PreferenceId::SpeechRate) return 240U;
    return id >= PreferenceId::ListenBoost && id <= PreferenceId::ListenHighCut ? 3U : 100U;
}

// id: Audio setting selected by its stable identity.
// Exception: None. The local voice engine requires at least 80 words per minute.
constexpr unsigned audio_mix_min(PreferenceId id)
{
    return id == PreferenceId::SpeechRate ? 80U : 0U;
}

inline constexpr int16_t kLocalTimeZoneOffsets[]{0, 60, 120, 420};
inline constexpr const char *kLocalTimeZoneLabels[]{"UTC", "UTC+01:00", "UTC+02:00", "UTC+07:00"};

inline constexpr uint16_t kScreensaverDefaultDelaySeconds = 15;
inline constexpr uint16_t kScreensaverMinDelaySeconds = 5;
inline constexpr uint16_t kScreensaverMaxDelaySeconds = 300;

// No parameters: loads exact persisted values, creating only genuinely absent keys.
// Exception: Returns the real storage, owner-policy or publication error.
esp_err_t load_companion_preferences();

// preference: Stable identity of the explicit user choice.
// value: Boolean, mode, angle, percent, delay in seconds, local quiet minute or stable Counter pin.
// Exception: Returns the real validation, persistence, application or publication error.
esp_err_t persist_companion_preference(PreferenceId preference, uint32_t value);

// No parameters: reconcile stored output and microphone preferences with the codec on a worker.
// Exception: Returns the first original NVS, codec, readback or snapshot-publication error.
esp_err_t reconcile_audio_preferences();

// No parameters: restore only the saved output policy before the optional boot cue.
// Exception: Returns the original NVS, codec, readback or snapshot-publication error.
esp_err_t reconcile_audio_output_preference();

// No parameters: restore saved microphone gain before the continuous voice feed starts.
// Exception: Returns the original NVS, codec, readback or snapshot-publication error.
esp_err_t reconcile_audio_input_preference();

// settings: Receives persisted/default/explicit-development decisions on success only.
esp_err_t load_onboarding_settings(OnboardingSettings &settings);

// first_boot: Explicit user preference; greeting completion never writes this key.
// Exception: Returns the original write/readback error or ESP_ERR_INVALID_RESPONSE for a mismatched value.
esp_err_t persist_first_boot(bool first_boot);

// pending: Whether the first-run Muse introduction still needs to retire.
// Exception: Returns the original write/readback error or a readback mismatch.
esp_err_t persist_birth_intro_pending(bool pending);

// pending: Whether the one-time first-boot music has yet to be admitted for an attempt.
// Exception: Returns the original storage or readback error.
esp_err_t persist_first_boot_music_pending(bool pending);

// step: Guide pages 0..4 or 6; 5 retains its existing completed/skipped meaning.
// Exception: Returns the original persistence or readback error.
esp_err_t persist_onboarding_tour_step(uint32_t step);

// pending: Whether the initial Wi-Fi and Codex connection milestone remains outstanding.
// Exception: Returns the original write/readback error or a readback mismatch.
esp_err_t persist_setup_progress_pending(bool pending);
} // namespace CODY
