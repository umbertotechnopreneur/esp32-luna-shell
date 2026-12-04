#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace LUNASHELL::voice_downlink {

constexpr uint8_t kWindow = 4;
constexpr size_t kPcmBytes = 960;
constexpr int64_t kRetryUs = 60000;

enum class Kind : uint8_t { Pending, Pcm, Eof, Failed, Reset, SegmentEnd };

struct Block {
    uint8_t pcm[kPcmBytes];
    uint16_t size;
    Kind kind;
};

// One request grants up to four independently authenticated MTU-sized replies.
// This object lives in PSRAM. Resetting the window never copies the PCM storage.
struct Window {
    Block blocks[kWindow];
    uint8_t mask, count, read;

    // No parameters. Start a new request; only a slot in the new mask may be played.
    void reset() { mask = count = read = 0; }

    // ordinal: Authenticated position within the current pull.
    // total: Authenticated number of packets; constant for the entire pull.
    // kind: PCM or a final control marker.
    // pcm: Borrowed authenticated payload.
    // size: Exact number of payload bytes.
    // Exception: Returns false for an inconsistent or malformed authenticated batch.
    bool accept(uint8_t ordinal, uint8_t total, Kind kind, const uint8_t *pcm, size_t size)
    {
        if (!total || total > kWindow || ordinal >= total || (count && total != count)) return false;
        if (kind > Kind::SegmentEnd || (kind == Kind::Pcm ?
                (size == 0 || size > kPcmBytes || (size % 2) != 0) : (size != 0 || ordinal + 1 != total))) return false;
        const uint8_t bit = uint8_t(1U << ordinal);
        if (!(mask & bit)) {
            auto &slot = blocks[ordinal];
            slot.kind = kind;
            slot.size = static_cast<uint16_t>(size);
            if (size) std::memcpy(slot.pcm, pcm, size);
            count = total;
            mask |= bit;
        }
        return true;
    }

    // No parameters. The complete batch is a small bounded jitter buffer before playout.
    bool complete() const { return count && mask == uint8_t((1U << count) - 1U); }
};

} // namespace LUNASHELL::voice_downlink
