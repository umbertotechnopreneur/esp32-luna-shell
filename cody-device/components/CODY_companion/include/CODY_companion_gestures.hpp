#pragma once

#include <cmath>
#include <cstdint>
#include "CODY_response.hpp"
#include "LUNASHELL_motion_gestures.hpp"

namespace CODY {

// Serialized presentation state; recognition never performs navigation itself.
struct CompanionTapState {
    int64_t started_at_us = 0;
    int64_t last_sample_at_us = 0;
    int16_t origin_x = 0;
    int16_t origin_y = 0;
    uint16_t rotation_degrees = 0;
    bool candidate = false;
    bool contact_active = false;
};

// state: Contact to invalidate without manufacturing an acquired release.
inline void cancel_companion_tap(CompanionTapState &state)
{
    state.candidate = false;
}

// state: Presentation-owned recognizer retained throughout a physical contact.
// x: Successfully acquired logical horizontal coordinate.
// y: Successfully acquired logical vertical coordinate.
// pressed: Successfully acquired contact state, including an actual release.
// pressed_edge: First sample of a new acquired contact.
// sampled_at_us: Original touch acquisition timestamp.
// rotation_degrees: Orientation of the fully displayed view.
// eligible: Whether this contact started on visible passive companion content.
// consumed: Whether an explicit control or another gesture owns this contact.
inline bool observe_companion_tap(CompanionTapState &state, int16_t x, int16_t y,
    bool pressed, bool pressed_edge, int64_t sampled_at_us, uint16_t rotation_degrees,
    bool eligible, bool consumed)
{
    if (pressed_edge) {
        state = {sampled_at_us, sampled_at_us, x, y, rotation_degrees,
                 eligible && !consumed && sampled_at_us > 0, true};
        return false;
    }
    if (!state.contact_active) {
        return false;
    }
    const int dx = static_cast<int>(x) - state.origin_x;
    const int dy = static_cast<int>(y) - state.origin_y;
    const int64_t elapsed_us = sampled_at_us - state.started_at_us;
    const int64_t gap_us = sampled_at_us - state.last_sample_at_us;
    // A genuine release has no contact coordinates in the BSP contract. Only
    // acquired pressed samples can measure travel; release still validates time and ownership.
    // IRQ-driven stationary contacts may have no intermediate report; their release
    // uses the complete short-contact limit rather than inventing held samples.
    if (consumed || !eligible || rotation_degrees != state.rotation_degrees ||
        gap_us <= 0 || (pressed && gap_us > 150000) || elapsed_us > 450000 ||
        (pressed && dx * dx + dy * dy > 144)) {
        state.candidate = false;
    }
    state.last_sample_at_us = sampled_at_us;
    if (pressed) {
        return false;
    }
    const bool accepted = state.candidate && elapsed_us >= 30000;
    state.contact_active = false;
    state.candidate = false;
    return accepted;
}

// state: Presentation-owned recognizer consuming distinct canonical measurements.
// sample: Existing response projection of the canonical IMU sample, never a driver read.
// now_us: Device observation time used only for freshness and gesture debounce.
// active: Whether navigation can operate on an awake, visible companion view.
// quick_burst: Standalone timing and amplitude thresholds for measured peaks.
// Exception: Rejects invalid, stale, replayed or non-finite measurements without navigation.
inline bool observe_companion_shake(CompanionShakeState &state,
    const MotionSample &sample, int64_t now_us, bool active, bool quick_burst = false)
{
    using MotionGestureService::ShakeAction;
    return MotionGestureService::shake(state, sample.acceleration_mps2.values, sample.stamp.sampled_at_us,
        now_us, active && sample.stamp.health == SampleHealth::Current,
        quick_burst ? ShakeAction::QuickHome : ShakeAction::Navigate);
}

} // namespace CODY
