#pragma once

#include <cstdint>
#include <cstring>
#include <limits>

#include "CODY_pet_audio.hpp"
#include "LUNASHELL_device_snapshot.hpp"

namespace CODY {

// Thresholds are distinct percentages in decreasing order. Each value is a
// stable identity: editing one threshold does not rearm an already seen value.
struct UsageAlarmOptions {
    bool enabled = false;
    uint8_t thresholds = 0x1f;
    uint8_t percentages[5] = {70, 50, 20, 10, 5};
};

inline constexpr size_t kUsageAlarmBits = 13; // Percentages 0 through 100 inclusive.

struct UsageAlarmChannel {
    int64_t weekly_reset = 0;
    uint64_t pending_sequence = 0;
    uint8_t acknowledged[kUsageAlarmBits]{};
    uint8_t configured[5]{};
    uint8_t pending_level = 0;
    uint8_t pending_percent = 0;
    bool initialized = false;
};

// Retained by the display owner, never by a source acquisition worker.
struct UsageAlarmState {
    UsageAlarmChannel weekly{};
    uint64_t next_sequence = 0;
};
static_assert(sizeof(UsageAlarmState) <= 64, "Usage alarm state must remain bounded");

struct UsageAlarmNotice {
    uint64_t sequence = 0;
    uint16_t remaining_basis_points = 0;
    uint8_t threshold_percent = 0;
    uint8_t intensity = 0;
    uint8_t reached[kUsageAlarmBits]{};
    PetCue cue = PetCue::Jump;
};

namespace UsageAlarmDetail {

// bits: Bounded percentage identity set.
// percent: Percentage between 0 and 100 inclusive.
// Exception: None; callers validate percent first.
inline bool contains(const uint8_t *bits, uint8_t percent)
{
    return (bits[percent / 8U] & (1U << (percent % 8U))) != 0;
}

// bits: Bounded percentage identity set receiving the selected value.
// percent: Percentage between 0 and 100 inclusive.
// Exception: None; callers validate percent first.
inline void include(uint8_t *bits, uint8_t percent)
{
    bits[percent / 8U] |= static_cast<uint8_t>(1U << (percent % 8U));
}

// sample: Canonical component observation already aged by its snapshot owner.
// Exception: None; stale, failed and unavailable data never trigger an alarm.
inline bool current(const LUNASHELL::ComponentSnapshot &sample)
{
    return sample.health == LUNASHELL::DeviceHealth::Ready && sample.data_valid &&
        !sample.data_stale && sample.last_error == ESP_OK;
}

} // namespace UsageAlarmDetail

// state: Retained weekly observations and identities already presented.
// options: Alarm switch, enabled threshold bits and ordered actual percentage values.
// weekly: Canonical current weekly allowance, never a saved historical value.
// clock: Canonical clock, required to confirm that the weekly reset is in the future.
// notice: Receives the exact current allowance and a stable pending identity.
// Exception: Rejects invalid settings or exhausted identities; no data are invented.
inline esp_err_t observe_usage_alarms(UsageAlarmState &state, const UsageAlarmOptions &options,
    const LUNASHELL::CodexWeeklyLimitSnapshot &weekly, const LUNASHELL::ClockSnapshot &clock,
    UsageAlarmNotice &notice)
{
    notice = {};
    if ((options.thresholds & ~0x1fU) != 0) return ESP_ERR_INVALID_ARG;
    for (uint8_t i = 0; i < 5; ++i) {
        if (options.percentages[i] > 100 ||
            (i > 0 && options.percentages[i - 1U] <= options.percentages[i])) return ESP_ERR_INVALID_ARG;
    }
    if (!options.enabled) {
        state.weekly.pending_level = 0;
        state.weekly.pending_sequence = 0;
        return ESP_OK;
    }
    const bool weekly_current = UsageAlarmDetail::current(weekly) && UsageAlarmDetail::current(clock) &&
        clock.utc_epoch_seconds > 0 && weekly.reset_unix_seconds > clock.utc_epoch_seconds &&
        weekly.remaining_basis_points <= 10000;
    if (!weekly_current) return ESP_OK;
    auto &channel = state.weekly;
    if (channel.weekly_reset != weekly.reset_unix_seconds) {
        channel = {};
        channel.weekly_reset = weekly.reset_unix_seconds;
    }
    // Editing a threshold must not turn an already-low balance into a new
    // alert. Suppress only newly introduced values already reached; a future
    // crossing of a new lower value remains eligible in this weekly window.
    if (channel.initialized) {
        for (uint8_t i = 0; i < 5; ++i) {
            const uint8_t percent = options.percentages[i];
            bool known = false;
            for (uint8_t previous : channel.configured) {
                if (previous == percent) { known = true; break; }
            }
            if (!known && (options.thresholds & (1U << i)) != 0 &&
                weekly.remaining_basis_points <= static_cast<uint16_t>(percent) * 100U) {
                UsageAlarmDetail::include(channel.acknowledged, percent);
            }
        }
    }
    std::memcpy(channel.configured, options.percentages, sizeof(channel.configured));
    channel.initialized = true;
    uint8_t selected_level = 0;
    uint8_t selected_percent = 0;
    for (uint8_t i = 0; i < 5; ++i) {
        const uint8_t percent = options.percentages[i];
        if ((options.thresholds & (1U << i)) != 0 &&
            weekly.remaining_basis_points <= static_cast<uint16_t>(percent) * 100U) {
            UsageAlarmDetail::include(notice.reached, percent);
            if (!UsageAlarmDetail::contains(channel.acknowledged, percent)) {
                selected_level = static_cast<uint8_t>(i + 1U);
                selected_percent = percent;
            }
        }
    }
    if (selected_level == 0) {
        channel.pending_level = 0;
        channel.pending_sequence = 0;
        return ESP_OK;
    }
    if (channel.pending_sequence == 0 || channel.pending_level != selected_level ||
        channel.pending_percent != selected_percent) {
        if (state.next_sequence == std::numeric_limits<uint64_t>::max()) return ESP_ERR_INVALID_STATE;
        channel.pending_level = selected_level;
        channel.pending_percent = selected_percent;
        channel.pending_sequence = ++state.next_sequence;
    }
    notice.sequence = channel.pending_sequence;
    notice.remaining_basis_points = weekly.remaining_basis_points;
    notice.intensity = channel.pending_level;
    notice.threshold_percent = channel.pending_percent;
    notice.cue = channel.pending_level >= 4U ? PetCue::Surprise : PetCue::Jump;
    return ESP_OK;
}

// state: Same display owner that observed this alert.
// notice: Exact notice whose first animation frame retired successfully.
// Exception: None; stale or superseded identities never consume a newer threshold.
inline void acknowledge_usage_alarm(UsageAlarmState &state, const UsageAlarmNotice &notice)
{
    auto &channel = state.weekly;
    if (notice.sequence != 0 && notice.sequence == channel.pending_sequence &&
        notice.intensity > 0 && notice.intensity <= 5 && channel.pending_level == notice.intensity &&
        notice.threshold_percent == channel.pending_percent) {
        for (size_t i = 0; i < kUsageAlarmBits; ++i) channel.acknowledged[i] |= notice.reached[i];
        channel.pending_level = 0;
        channel.pending_sequence = 0;
    }
}

} // namespace CODY
