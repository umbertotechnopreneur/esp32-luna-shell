#pragma once

#include <algorithm>
#include <cstdio>
#include <limits>

#include "LUNASHELL_device_snapshot.hpp"

namespace CODY {

// Each counter keeps its source and the time of the last observation independently.
struct CounterReading {
    enum class Origin : uint8_t { Waiting, Live, History };
    Origin origin = Origin::Waiting;
    int64_t revision = 0;
    uint32_t age_minutes = UINT32_MAX;

    // other: Last reading used to build the visible page.
    bool operator==(const CounterReading &other) const
    { return origin == other.origin && revision == other.revision && age_minutes == other.age_minutes; }
};

// sample: Aged live observation for the selected metric.
// source_age_ms: Original age at receipt, as reported by the authenticated source.
// observed: The live packet actually carries this metric, including an explicit zero.
// history: Last authenticated observation of this metric for the same retained owner.
// now_us: Current monotonic time for samples received during this boot.
// now_utc: Trusted calendar time in seconds, or zero when unavailable.
inline CounterReading counter_reading(const LUNASHELL::ComponentSnapshot &sample, uint32_t source_age_ms,
    bool observed, const LUNASHELL::CodexCounterStamp &history, int64_t now_us, int64_t now_utc)
{
    CounterReading result{};
    LUNASHELL::CodexCounterStamp live{};
    const bool current = sample.data_valid && !sample.data_stale && sample.last_error == ESP_OK &&
        sample.health == LUNASHELL::DeviceHealth::Ready;
    if (current && observed) {
        live.received_at_us = sample.last_success_at_us;
        live.source_age_at_receive_ms = source_age_ms;
        result.origin = CounterReading::Origin::Live;
    } else if (history.present()) {
        result.origin = CounterReading::Origin::History;
    } else {
        return result;
    }
    const auto &stamp = result.origin == CounterReading::Origin::Live ? live : history;
    result.revision = stamp.received_at_us > 0 ? stamp.received_at_us : -stamp.observed_utc;
    uint64_t seconds = 0;
    if (stamp.age_seconds(now_us, now_utc, seconds)) {
        result.age_minutes = static_cast<uint32_t>(std::min<uint64_t>(seconds / 60U, UINT32_MAX - 1U));
    }
    return result;
}

// reading: Qualified observation; a missing clock never supplies a made-up age.
// text: English ASCII caption for one complete display line.
inline void format_counter_age(const CounterReading &reading, char (&text)[32])
{
    const char *label = reading.origin == CounterReading::Origin::History ? "Last seen" : "Updated";
    const auto minutes = reading.age_minutes;
    if (minutes == UINT32_MAX) {
        std::snprintf(text, sizeof(text), "%s - age unknown", label);
    } else if (minutes == 0) {
        std::snprintf(text, sizeof(text), "%s <1 min ago", label);
    } else {
        const auto amount = minutes < 60U ? minutes : minutes < 1440U ? minutes / 60U : minutes / 1440U;
        const char *unit = minutes < 60U ? "min" : minutes < 1440U ? "h" : "d";
        std::snprintf(text, sizeof(text), "%s %lu %s ago", label, static_cast<unsigned long>(amount), unit);
    }
}

} // namespace CODY
