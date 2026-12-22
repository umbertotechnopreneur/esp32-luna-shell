/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include "CODY_pixel_demo.hpp"
#include "CODY_recorded_voice.hpp"
#include "CODY_standalone_pet.hpp"

namespace LUNASHELL { struct AudioSnapshot; }

namespace CODY {

struct VoiceCue {
    PixelDemoActing art{};
    float level = 0;
};

// Display worker only. The pet and voice owners retain their own lifecycles.
// The renderer owns interpolation, gaze, breathing and speech articulation.
class ChoreographyService {
public:
    // pet: Current Home expression and energy.
    // now_us: Display time after the pet update.
    // Exception: None.
    static PixelDemoActing home(const StandalonePetView &pet, int64_t now_us);

    // state: Current voice turn without copying transcript storage.
    // visible_error: First local or voice failure presented on this frame.
    // audio: Canonical input and playback levels.
    // read_error: Original snapshot result.
    // now_us: Device clock after acquisition.
    // Exception: None. Missing audio leaves a quiet pose.
    VoiceCue voice(const RecordedVoiceState &state, esp_err_t visible_error,
        const LUNASHELL::AudioSnapshot &audio, esp_err_t read_error, int64_t now_us);

private:
    uint32_t generation_ = 0;
    int64_t started_us_ = -1;
    PixelAvatarPose pose_ = PixelAvatarPose::Idle;
    bool working_ = false;
};

} // namespace CODY
