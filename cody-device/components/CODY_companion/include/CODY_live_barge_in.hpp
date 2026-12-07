/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include <algorithm>
#include <cstddef>

namespace CODY {

// AFE data and frame counts are in native mono PCM at 16 kHz.
class LiveBargeIn {
public:
    static constexpr std::size_t kRetainedFrames = 3200; // 200 ms during speaker output.
    static constexpr std::size_t kSpeechFrames = 960;    // 60 ms of consecutive AFE speech.
    static constexpr std::size_t kQuietFrames = 1600;    // 100 ms to rearm after overlap.
    static constexpr std::size_t kLeadFrames = 960;     // Preserve the 60 ms before VAD onset.

    constexpr void set_output(bool audible)
    {
        if (audible == audible_) return;
        audible_ = audible;
        spoken_ = 0;
        armed_ = audible && quiet_ >= kQuietFrames;
    }

    constexpr bool observe(bool speech, std::size_t frames)
    {
        if (!frames || pending_) return false;
        if (!speech) {
            quiet_ += std::min(frames, kQuietFrames - quiet_);
            spoken_ = 0;
            if (audible_ && quiet_ >= kQuietFrames) armed_ = true;
            return false;
        }
        quiet_ = 0;
        if (!audible_ || !armed_) return false;
        spoken_ += std::min(frames, kRetainedFrames);
        return spoken_ >= kSpeechFrames && request();
    }

    constexpr bool request()
    {
        if (!audible_ || pending_) return false;
        pending_ = true;
        return true;
    }

    // Keep a tail withheld from the old socket long enough to include the first VAD block.
    constexpr std::size_t sendable(std::size_t queued) const
    {
        if (pending_) return 0;
        return audible_ ? queued - std::min(queued, kRetainedFrames) : queued;
    }

    constexpr std::size_t keep_after_cut(std::size_t queued) const
    {
        return pending_ ? std::min({queued, kRetainedFrames, spoken_ + kLeadFrames}) : queued;
    }

    constexpr bool pending() const { return pending_; }

private:
    std::size_t quiet_ = 0;
    std::size_t spoken_ = 0;
    bool audible_ = false;
    bool armed_ = false;
    bool pending_ = false;
};

} // namespace CODY
