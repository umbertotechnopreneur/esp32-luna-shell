/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once
#include <cstddef>
#include <cstdint>
#include "esp_err.h"

namespace CODY::RecordedVoiceClient {
inline constexpr int kCaptureRate = 16000;
inline constexpr std::size_t kMaximumFrames = kCaptureRate * 30;
inline constexpr std::size_t kMaximumReviewBytes = 4096;
inline constexpr esp_err_t kRateLimited = 0xCA01;
inline constexpr esp_err_t kProviderUnavailable = 0xCA02;
inline constexpr esp_err_t kLiveInterrupted = 0xCA04;
struct Callbacks {
    void *context = nullptr;
    bool (*cancelled)(void *) = nullptr;
    esp_err_t (*play)(void *, const int16_t *, std::size_t) = nullptr;
};

// pcm and frames: One reviewed local recording, mono PCM16 at 16 kHz.
// text and capacity: Caller-owned NUL-terminated UTF-8 transcript on success.
// callbacks: Cancellation for the synchronous network worker.
// Exception: Preserves network and provider failures. Does not retry an upload.
esp_err_t transcribe(const int16_t *pcm, std::size_t frames, char *text, std::size_t capacity,
    const Callbacks &callbacks);

// pcm and frames: Use a recorded turn when pcm is present.
// text: UTF-8 submitted instead of audio when pcm is absent and frames is zero.
// nickname: Saved pet name included as quoted data in the session instructions.
// response and capacity: Caller-owned UTF-8 reply transcript, bounded at a code point.
// callbacks: Cancellation and a synchronous 16-kHz playback consumer.
// Exception: Preserves network, protocol and playback failures. Never retries a turn.
esp_err_t reply(const int16_t *pcm, std::size_t frames, const char *text, const char *nickname,
    char *response, std::size_t capacity, const Callbacks &callbacks);
struct LiveCallbacks {
    Callbacks session;
    std::size_t (*take_input)(void *, int16_t *, std::size_t);
    esp_err_t (*queue_output)(void *, const uint8_t *, std::size_t, bool voiced);
    esp_err_t (*service_output)(void *);
    void (*ready)(void *);
};
// Live uses native-rate PCM concurrently in both directions after session.started.
// The callbacks own bounded queues. ESP_ERR_NOT_FINISHED from service_output ends a quiet call normally.
inline constexpr std::size_t kLiveHistoryCapacity = 769;
struct LiveHistory {
    char previous_user[kLiveHistoryCapacity]{};
    char pending_user[kLiveHistoryCapacity]{};
};
esp_err_t live(const char *nickname, LiveHistory &history, bool resumed, int64_t call_deadline,
    const LiveCallbacks &callbacks);

} // namespace CODY::RecordedVoiceClient
