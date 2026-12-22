/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include <cmath>
#include <cstdint>

namespace CODY::MotionGestureService {

// Waveshare 1.75C reports +Z with the glass facing up. Thresholds follow the
// Muse Gadget SDK motion model, using Cody's m/s^2 projections and microseconds.
class Posture {
    struct Vector {
        float x, y, z;

        // other: Reference vector in the same coordinates and units.
        // Exception: None.
        float distance_squared(Vector other) const
        {
            const float dx = x - other.x, dy = y - other.y, dz = z - other.z;
            return dx * dx + dy * dy + dz * dz;
        }

        // No parameters. Only called for a nonzero gravity vector.
        // Exception: None.
        Vector unit() const
        {
            const float scale = 1.f / std::sqrt(distance_squared({}));
            return {x * scale, y * scale, z * scale};
        }
    };

    // A fixed anchor prevents a slow turn or landing from counting as rest.
    struct Hold {
        Vector anchor{};
        int64_t since = 0;

        // value: Current measurement.
        // at: Acquisition timestamp.
        // duration: Minimum dwell in microseconds.
        // Exception: None.
        bool settled(Vector value, int64_t at, int64_t duration)
        {
            if (!since || anchor.distance_squared(value) > .06f * .06f) {
                anchor = value;
                since = at;
            }
            return at - since >= duration;
        }
    };

    struct Pickup {
        Hold rest{};
        Vector reference{};
        bool armed = false;
        bool landing = false;
        int64_t impulse_us = 0;
        int64_t tilt_us = 0;
        float furthest = 0;

        // raw: Measured acceleration in g.
        // magnitude: Norm of raw in g.
        // direction: Smoothed gravity direction.
        // at: Acquisition timestamp in microseconds.
        // Exception: None. Each successful pickup disarms until another settled rest.
        bool update(Vector raw, float magnitude, Vector direction, int64_t at)
        {
            if (magnitude < .90f) {
                *this = {};
                landing = true;
                return false;
            }
            if (!armed) {
                if (magnitude > 1.10f) rest = {};
                else if (rest.settled(raw, at, landing || direction.z < .8f ? 600000 : 300000)) {
                    reference = direction;
                    armed = true;
                }
                return false;
            }

            // Already readable on the desk. Require two samples of upward impulse.
            if (magnitude > 1.15f && reference.z >= -.25f) {
                if (!impulse_us) impulse_us = at;
                tilt_us = 0;
                return at - impulse_us >= 40000;
            }
            impulse_us = 0;
            if (magnitude > 1.25f) {
                tilt_us = 0;
                return false;
            }

            const float progress = std::sqrt(reference.distance_squared(raw.unit()));
            const bool toward_view = direction.z >= -.25f &&
                (reference.z <= -.65f || (reference.z >= .30f && direction.z <= reference.z - .015f));
            if (!toward_view || reference.distance_squared(direction) < .18f * .18f ||
                (tilt_us && progress + .09f < furthest)) {
                tilt_us = 0;
                if (rest.settled(raw, at, 600000)) reference = direction;
                return false;
            }
            if (!tilt_us) {
                tilt_us = at;
                furthest = progress;
            } else if (progress > furthest) furthest = progress;
            return at - tilt_us >= 40000;
        }
    };

    int64_t last_us_ = 0;
    int64_t last_gravity_us_ = 0;
    Vector filtered_{};
    Hold down_{};
    Pickup pickup_{};
    bool quiet_ = false;
    bool wake_allowed_ = false;

public:
    // No parameters. Only the power worker reads this result.
    // Exception: None.
    bool quiet() const { return quiet_; }

    // acceleration: Canonical bias-corrected pre-filter acceleration, m/s^2.
    // at: Original acquisition timestamp, zero on missing or failed input.
    // now_us: Device time after the snapshot read.
    // allow_wake: The owner admits pickup during a visible nap or software standby.
    // Exception: None. A gap clears both quiet and any pending lift.
    bool observe(const float (&acceleration)[3], int64_t at, int64_t now_us, bool allow_wake)
    {
        constexpr float g = 9.80665f;
        const Vector raw{acceleration[0] / g, acceleration[1] / g, acceleration[2] / g};
        const float magnitude = std::sqrt(raw.distance_squared({}));
        if (at <= 0 || now_us < at || now_us - at > 350000 || !std::isfinite(magnitude)) {
            *this = {};
            return false;
        }
        if (at < last_us_ || at - last_us_ > 350000) *this = {};
        if (allow_wake != wake_allowed_) {
            pickup_ = {};
            wake_allowed_ = allow_wake;
        }
        if (at == last_us_) return false;
        last_us_ = at;
        if (magnitude >= .75f && magnitude <= 1.25f) {
            const Vector a = raw.unit();
            filtered_ = last_gravity_us_ ? Vector{filtered_.x + 2 * a.x, filtered_.y + 2 * a.y,
                filtered_.z + 2 * a.z}.unit() : a;
            last_gravity_us_ = at;
            if (filtered_.z > -.65f) quiet_ = false;
            if (filtered_.z <= -.80f && magnitude >= .90f && magnitude <= 1.10f) {
                if (down_.settled(raw, at, 600000)) quiet_ = true;
            } else down_ = {};
        } else {
            down_ = {};
            if (at - last_gravity_us_ > 350000) {
                last_gravity_us_ = 0;
                quiet_ = false;
                pickup_ = {};
            }
        }
        if (!allow_wake || !pickup_.update(raw, magnitude, filtered_, at)) return false;
        pickup_ = {};
        return true;
    }
};

} // namespace CODY::MotionGestureService
