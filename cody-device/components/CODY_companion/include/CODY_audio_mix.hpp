/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include "sdkconfig.h"
#include "CODY_settings.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_platform.h"
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
#include "LUNASHELL_tts.hpp"
#endif

namespace CODY {

// id: Stable audio control selecting the required bank.
// mix: Receives the canonical settings at admission, never polled per PCM sample.
// Exception: Preserves missing, invalid or unreadable settings.
inline esp_err_t read_audio_mix(PreferenceId id, LUNASHELL::CodyAudioMixSnapshot &mix)
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (!is_audio_mix(id)) return ESP_ERR_INVALID_ARG;
    const auto error = LUNASHELL::DeviceSnapshotService::instance().readCodyAudioMix(mix);
    if (error != ESP_OK) return error;
    return mix.errors[audio_mix_index(id) / mix.kBankSize];
#else
    (void)id;
    (void)mix;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

// request: Authored cue with its original gain and policy.
// status: Receives a suppressed, failed or admitted cue, including the original identity.
// level: One source trim. Zero bypasses the mixer entirely, including its ducking logic.
// Exception: Returns the source preference or original audio owner error.
inline esp_err_t submit_audio_cue(const lunashell_audio_request_t &request,
    lunashell_audio_cue_status_t &status, PreferenceId level)
{
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    LUNASHELL::CodyAudioMixSnapshot mix{};
    const auto error = read_audio_mix(level, mix);
    if (error != ESP_OK) {
        status = {LUNASHELL_CUE_FAILED, error, 0, request.cue_id};
        return error;
    }
    auto scaled = request;
    scaled.gain = static_cast<uint16_t>(request.gain * mix.values[audio_mix_index(level)] / 100U);
    if (scaled.gain == 0) {
        status = {LUNASHELL_CUE_SUPPRESSED, ESP_OK, 0, request.cue_id};
        return ESP_OK;
    }
    return LUNASHELL_audio_submit(&scaled, &status);
#else
    (void)level;
    return LUNASHELL_audio_submit(&request, &status);
#endif
}

#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS && CONFIG_LUNA_SHELL_CODY_STANDALONE
// request: Local greeting, borrowed until the speech owner copies it.
// id: Receives the admitted speech generation.
// Exception: Keeps codec, policy, settings and admission failures distinct.
inline esp_err_t request_local_voice(LUNASHELL::SpeechRequest &request, uint32_t &id)
{
    LUNASHELL::CodyAudioMixSnapshot mix{};
    const auto error = read_audio_mix(PreferenceId::LocalVoiceLevel, mix);
    if (error != ESP_OK) return error;
    const auto tuning = mix.errors[audio_mix_index(PreferenceId::SpeechRate) / mix.kBankSize];
    if (tuning != ESP_OK) return tuning;
    request.volume_percent = mix.values[audio_mix_index(PreferenceId::LocalVoiceLevel)];
    if (request.volume_percent == 0) return ESP_ERR_INVALID_STATE;
    request.words_per_minute = mix.values[audio_mix_index(PreferenceId::SpeechRate)];
    request.pitch = mix.values[audio_mix_index(PreferenceId::SpeechPitch)];
    request.pitch_range = mix.values[audio_mix_index(PreferenceId::SpeechRange)];
    return LUNASHELL::request_speech(request, id);
}
#endif
} // namespace CODY
