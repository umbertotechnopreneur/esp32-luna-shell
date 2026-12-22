/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include "esp_log.h"

namespace CODY {

// The two workers never share mutable recognition state. Only admitted events
// cross into display, power and audio policy.
struct CompanionShakeState {
    float baseline[3]{};
    float previous_peak[3]{};
    int64_t sampled_at_us = 0;
    int64_t calm_since_us = 0;
    int64_t burst_started_us = 0;
    int64_t blocked_until_us = 0;
    uint8_t alternating_peaks = 0;
    bool baseline_valid = false;
    bool armed = false;
    bool above_threshold = false;
};

// state: Navigation recognizer; sensor ownership remains in the canonical IMU owner.
// now_us: Device monotonic time, never a host clock.
// Exception: None.
inline void suspend_companion_shake(CompanionShakeState &state, int64_t now_us)
{
    state = {};
    // A wake-causing movement must settle before it can become navigation.
    state.blocked_until_us = now_us + 2000000;
}

namespace MotionGestureService {

enum class ShakeAction : uint8_t { Navigate, QuickHome, Power };

// state: Separate history for each display or power worker.
// acceleration: Bias-corrected measurement before artistic smoothing, in m/s^2.
// timestamp: Original matching acquisition time, or zero if unavailable.
// now_us: Current device time.
// active: The caller has admitted this route and health observation.
// action: Standalone Home has a shorter gesture window than power transitions.
// Exception: None. Rejects gaps, stale observations and invalid axes.
inline bool shake(CompanionShakeState &state, const float (&acceleration)[3],
    int64_t timestamp, int64_t now_us, bool active, ShakeAction action)
{
    const bool quick_burst = action == ShakeAction::QuickHome;
    const int64_t freshness_us = quick_burst ? 350000 : 250000;
    if (!active || timestamp <= 0 ||
        now_us < timestamp || now_us - timestamp > freshness_us) {
        suspend_companion_shake(state, now_us);
        return false;
    }
    if (timestamp == state.sampled_at_us) {
        return false;
    }
    if (timestamp < state.sampled_at_us ||
        (state.sampled_at_us > 0 && timestamp - state.sampled_at_us > freshness_us)) {
        suspend_companion_shake(state, now_us);
    }
    for (float value : acceleration) {
        if (!std::isfinite(value)) {
            ESP_LOGE("CODY_gesture", "Shake rejected non-finite acceleration");
            suspend_companion_shake(state, now_us);
            return false;
        }
    }
    state.sampled_at_us = timestamp;
    if (!state.baseline_valid) {
        for (uint8_t axis = 0; axis < 3; ++axis) {
            state.baseline[axis] = acceleration[axis];
        }
        state.baseline_valid = true;
        state.calm_since_us = timestamp;
        return false;
    }
    float dynamic[3]{};
    float magnitude_squared = 0;
    for (uint8_t axis = 0; axis < 3; ++axis) {
        dynamic[axis] = acceleration[axis] - state.baseline[axis];
        magnitude_squared += dynamic[axis] * dynamic[axis];
        state.baseline[axis] += .08f * dynamic[axis];
    }
    // Thresholds are deliberate initial parameters, not physically calibrated claims.
    if (magnitude_squared < 4.f) {
        if (state.calm_since_us == 0) {
            state.calm_since_us = timestamp;
        }
        if (timestamp - state.calm_since_us >= (quick_burst ? 320000 : 500000) && now_us >= state.blocked_until_us) {
            state.armed = true;
            state.alternating_peaks = 0;
        }
    } else {
        state.calm_since_us = 0;
    }
    if (magnitude_squared < 16.f) {
        state.above_threshold = false;
    }
    if (!state.armed || magnitude_squared < (quick_burst ? 32.f : 49.f) || now_us < state.blocked_until_us) {
        return false;
    }
    bool opposing_peak = false;
    if (state.alternating_peaks != 0) {
        float dot = 0;
        float previous_squared = 0;
        for (uint8_t axis = 0; axis < 3; ++axis) {
            dot += dynamic[axis] * state.previous_peak[axis];
            previous_squared += state.previous_peak[axis] * state.previous_peak[axis];
        }
        opposing_peak = dot < -.35f * std::sqrt(previous_squared * magnitude_squared);
    }
    // Discrete canonical samples can measure opposite strong vectors without
    // ever measuring their intervening zero crossing.
    // Preserve same-direction hysteresis, but admit a genuinely measured reversal.
    if (state.above_threshold && !opposing_peak) {
        return false;
    }
    state.above_threshold = true;
    if (state.alternating_peaks == 0 || timestamp - state.burst_started_us > (quick_burst ? 720000 : 900000)) {
        state.burst_started_us = timestamp;
        state.alternating_peaks = 1;
    } else if (opposing_peak) {
        ++state.alternating_peaks;
    } else {
        return false;
    }
    for (uint8_t axis = 0; axis < 3; ++axis) {
        state.previous_peak[axis] = dynamic[axis];
    }
    // A knock and its rebound can supply two peaks without a deliberate shake.
    if (state.alternating_peaks < 3) {
        return false;
    }
    state.armed = false;
    state.alternating_peaks = 0;
    state.calm_since_us = 0;
    state.blocked_until_us = now_us + (action == ShakeAction::Power ? 2000000 : 1500000);
    return true;
}

struct TiltPaging {
    int64_t sampled_at_us = 0;
    int64_t started_at_us = 0;
    float neutral_horizontal = 0.f;
    float neutral_vertical = 0.f;
    uint32_t route_revision = 0;
    uint16_t rotation = 0;
    uint8_t layer = 0;
    int8_t progress = 0;
    bool level = false;
};

struct PageRoute {
    uint8_t layer;
    uint32_t revision;
    bool pageable;
    bool previous;
    bool next;
};

// tilt: Display worker state, reset across lifecycle handoffs.
// acceleration: Filtered gravity in sensor coordinates, m/s^2.
// sampled_at: Valid acquisition time, zero if unavailable or claimed by shake.
// now_us: Clock after acquisition.
// rotation: Current logical screen orientation.
// route: Only destinations admitted by the currently displayed page.
// Exception: None. Returns -1 for previous, +1 for next and zero while holding.
inline int turn_page(TiltPaging &tilt, const float (&acceleration)[3], int64_t sampled_at,
    int64_t now_us, uint16_t rotation, PageRoute route)
{
    if (sampled_at <= 0 || sampled_at > now_us || now_us - sampled_at > 350000) {
        tilt = {};
        return 0;
    }
    const auto clear = [&tilt] { tilt.progress = 0; tilt.started_at_us = 0; };
    float horizontal = -acceleration[1];
    float vertical = -acceleration[0];
    const float z = acceleration[2];
    const float magnitude = horizontal * horizontal + vertical * vertical + z * z;
    switch (rotation) {
    case 90: std::swap(horizontal, vertical); vertical = -vertical; break;
    case 180: horizontal = -horizontal; vertical = -vertical; break;
    case 270: std::swap(horizontal, vertical); horizontal = -horizontal; break;
    default: break;
    }
    if (tilt.rotation != rotation || sampled_at < tilt.sampled_at_us ||
        (tilt.sampled_at_us != 0 && sampled_at - tilt.sampled_at_us > 350000)) {
        tilt = {};
        tilt.rotation = rotation;
    }
    const bool fresh = sampled_at > tilt.sampled_at_us;
    tilt.sampled_at_us = sampled_at;

    // Gravity from a steady hold admits paging. Translational bursts belong to shake.
    if (!std::isfinite(magnitude) || z < -6.4f || magnitude < 7.8f * 7.8f || magnitude > 11.6f * 11.6f) {
        tilt.level = false;
        clear();
        return 0;
    }
    // A screen held upright has a large steady vertical gravity component.
    // Reject a diagonal push relative to the user's grip, not to a flat desk.
    if (!tilt.level && fresh && std::abs(horizontal) < 2.15f) {
        tilt.neutral_horizontal = horizontal;
        tilt.neutral_vertical = vertical;
        tilt.level = true;
    }
    if (tilt.level && std::abs(horizontal - tilt.neutral_horizontal) < 1.45f) {
        if (fresh) tilt.neutral_vertical = vertical;
        clear();
        return 0;
    }
    horizontal -= tilt.neutral_horizontal;

    // Rotation and grip calibration precede the logical left/right mapping.
    const int sign = horizontal < 0 ? 1 : -1;
    if (tilt.layer != route.layer || tilt.route_revision != route.revision || tilt.progress * sign < 0) clear();
    tilt.layer = route.layer;
    tilt.route_revision = route.revision;
    const bool available = sign < 0 ? route.previous : route.next;
    const float threshold = tilt.started_at_us == 0 ? 2.55f : 1.9f;
    if (!tilt.level || !route.pageable || std::abs(horizontal) < threshold ||
        std::abs(vertical - tilt.neutral_vertical) > std::abs(horizontal) * 0.88f) {
        clear();
        return 0;
    }
    if (!fresh) return 0;

    if (tilt.started_at_us == 0) tilt.started_at_us = sampled_at;
    const auto held_us = sampled_at - tilt.started_at_us;
    // Keep a short indication at the edge of a carousel without initiating a transition.
    tilt.progress = static_cast<int8_t>(sign * std::min<int64_t>(available ? 16 : 4, 1 + held_us * 16 / 610000));
    if (!available || held_us < 650000) return 0;

    tilt.level = false;
    clear();
    return sign;
}

} // namespace MotionGestureService
} // namespace CODY
