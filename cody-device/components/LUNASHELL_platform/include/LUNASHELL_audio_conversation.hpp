#pragma once

#include <atomic>

namespace LUNASHELL {

// The conversation reply worker owns this reservation, including between Live segments.
// Local synthesis observes it at admission and at each engine PCM callback.
inline std::atomic<bool> conversation_speech_reserved{false};

} // namespace LUNASHELL
