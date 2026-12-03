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

#include <cstdint>
#include "esp_err.h"
#include "LUNASHELL_platform.h"
#include "codex_audio_assets.hpp"
#include "CODY_question_audio.hpp"

namespace CODY {

enum class CodexAudioState : uint8_t {
    Idle = 0, Dispatched = 1, Playing = 2, Completed = 3, DroppedBusy = 4,
    DroppedCooldown = 5, Suppressed = 6, Expired = 7, Failed = 8, Unavailable = 9,
};

struct CodexAudioStatus {
    CodexAudioState state = CodexAudioState::Idle;
    esp_err_t last_error = ESP_OK;
    uint32_t request_sequence = 0;
    CodexAudioCue cue = CodexAudioCue::None;
};

// cue: Authored semantic cue or due question reminder, never a polling/repaint event.
// status: Receives admitted/dropped/suppressed disposition; Dispatched is not completed playback.
// role: Override the default class when a notification recording accompanies a local UI action.
// Exception: Returns rejected identities or the original shared audio owner error.
esp_err_t notify_codex_audio(CodexAudioCue cue, CodexAudioStatus &status,
    lunashell_audio_mix_role_t role = LUNASHELL_AUDIO_MIX_AUTO);
// cue: Existing short notice clip reused without storing another PCM asset.
// repetitions: One through five plays in one admitted notice.
// gap_ms: Bounded silence between plays, zero through 200 ms.
// status: Receives the shared owner's actual admission or failure.
// Exception: Returns an unknown identity or the original sequence/admission failure.
esp_err_t notify_codex_audio_sequence(CodexAudioCue cue, uint8_t repetitions,
    uint16_t gap_ms, CodexAudioStatus &status);
// alert: One sustained soft bell or shorter reminder for a currently pending question.
// status: Receives the shared owner's actual admission result; dropped cues are not queued.
// Exception: Returns an invalid alert identity or the original audio-owner failure.
esp_err_t notify_question_audio(QuestionAudioAlert alert, CodexAudioStatus &status);
// suspended: True when the companion presentation is hidden; cancels pending audio without replay.
// Exception: Returns the original retained owner error.
esp_err_t set_codex_audio_suspended(bool suspended);
// enabled: Explicit session preference; volume, quiet hours and immutable build policy still apply.
// Exception: Returns the original retained owner error.
esp_err_t set_codex_audio_enabled(bool enabled);
// sequence: Exact sequence of the admitted request.
// cue: Stable identity submitted with the sequence.
// status: Receives this request's actual owner outcome.
// Exception: Returns the original retained asynchronous owner failure.
esp_err_t get_codex_audio_status(uint32_t sequence, CodexAudioCue cue, CodexAudioStatus &status);

} // namespace CODY
