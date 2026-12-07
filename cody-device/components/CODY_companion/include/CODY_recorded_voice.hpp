/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include <cstdint>
#include "esp_err.h"

namespace CODY {
inline constexpr unsigned kRecordedVoiceTextCapacity = 769;
inline constexpr unsigned kRecordedVoiceLimitMs = 12000;
inline constexpr esp_err_t kRecordedVoicePlaybackMuted = 0xCA03;

enum class RecordedVoiceMode : uint8_t { Quick, Review, Live };
enum class RecordedVoicePhase : uint8_t { Idle, Introducing, Recording, Draft, Previewing, Transcribing, Transcript, Sending, Speaking, Answer, Error, LiveConnecting, Live };

struct RecordedVoiceView {
    uint32_t generation = 0;
    RecordedVoiceMode mode = RecordedVoiceMode::Quick;
    RecordedVoicePhase phase = RecordedVoicePhase::Idle;
    uint16_t elapsed_ms = 0;
    bool announcing = false;
    bool resuming_live = false;
    esp_err_t error = ESP_OK;
    char text[kRecordedVoiceTextCapacity]{};
};

// The native display owns gestures. Commands are scoped to a generation and never wait for HTTPS.
void read_recorded_voice(RecordedVoiceView &view);
esp_err_t begin_recorded_voice(RecordedVoiceMode mode, bool after_wake_word = false);
void arm_recorded_voice_wake(bool enabled);
esp_err_t stop_recorded_voice(uint32_t generation);
esp_err_t play_recorded_voice(uint32_t generation);
esp_err_t transcribe_recorded_voice(uint32_t generation);
esp_err_t send_recorded_voice(uint32_t generation);
esp_err_t edit_recorded_voice(uint32_t generation, const char *text);
esp_err_t interrupt_live_reply(uint32_t generation);
void cancel_recorded_voice(uint32_t generation);
} // namespace CODY
