/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include <cstdint>
#include "esp_err.h"

namespace CODY {
enum class AudioTestPhase : uint8_t { Idle, Recording, Playing, Chime };
struct AudioTestState {
    esp_err_t error = ESP_OK;
    AudioTestPhase phase = AudioTestPhase::Idle;
    uint8_t tenths = 0;
    bool ready = false;
    // other: Last visible projection. Exception: None.
    bool operator==(const AudioTestState &other) const
    {
        return error == other.error && phase == other.phase && tenths == other.tenths && ready == other.ready;
    }
};

// No parameters. Return the local test snapshot, retiring a stalled capture at its deadline.
// Exception: None. Operation errors are retained in the snapshot.
AudioTestState read_audio_test();

// phase: Requested local operation, independent of the voice draft and network client.
// Exception: Refusals are reported through read_audio_test().
void start_audio_test(AudioTestPhase phase);

// erase: Discard the volatile sample on standby, after the last reader retires.
// Exception: None. Stopping playback never waits for the codec on the touch thread.
void stop_audio_test(bool erase = false);
} // namespace CODY
