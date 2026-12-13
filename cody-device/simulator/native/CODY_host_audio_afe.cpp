#include "LUNASHELL_platform.h"
#include "LUNASHELL_voice_input.hpp"
#include "../../components/LUNASHELL_platform/src/audio/LUNASHELL_voice_capture_guard.hpp"
#include <mutex>

// No parameters: the explicit host AFE backend is unavailable, not a physical observation.
extern "C" bool LUNASHELL_voice_afe_running(void) { return false; }

// No parameters: no simulated AFE consumes microphone samples on the host.
extern "C" bool LUNASHELL_voice_afe_capture_active(void) { return false; }

// samples: Borrowed speaker reference PCM from the real audio owner.
// count: Number of source samples.
// rate: Source sample rate in Hz.
// Exception: No host AFE exists to accept a reference signal.
extern "C" esp_err_t LUNASHELL_voice_afe_push_speaker_pcm16(const int16_t *samples,
    size_t count, uint32_t rate)
{
    (void)samples; (void)count; (void)rate;
    return ESP_ERR_NOT_SUPPORTED;
}

namespace LUNASHELL {
// No parameters: the host has one process-lifetime capture exclusion owner.
std::timed_mutex &voice_capture_guard()
{
    static std::timed_mutex guard;
    return guard;
}

} // namespace LUNASHELL
