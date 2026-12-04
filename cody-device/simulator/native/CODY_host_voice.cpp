#include "CODY_host_voice_port.hpp"
#include "LUNASHELL_voice_input.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_platform.h"
#include "esp_timer.h"
#include <mutex>
#include <array>

#ifdef _WIN32
#define VOICE_API extern "C" __declspec(dllexport)
#else
#define VOICE_API extern "C" __attribute__((visibility("default")))
#endif

namespace voice_port {
std::atomic<bool> enabled{false};
Crypto crypto = nullptr;
Datagram datagram = nullptr;
}
namespace {
std::mutex port_mutex;
std::array<uint8_t, 32> link{};
std::array<char, 33> presence{};
constexpr char kDevice[] = "020000000001";
}
extern "C" esp_err_t cody_host_audio_prepare();
esp_err_t cody_host_prepare_voice_snapshot();
void cody_host_retire_voice_session();

// key: Ephemeral 32-byte simulated pairing key.
// nonce: Lowercase hex simulated presence identity.
// crypto: Borrowed HMAC/GCM callback owned by the Studio session.
// datagram: Borrowed callback for an isolated connected loopback socket.
// Exception: Reports the original policy or audio startup error.
VOICE_API int cody_host_voice_enable(const uint8_t *key, const char *nonce, voice_port::Crypto crypto,
                                     voice_port::Datagram datagram)
{
    if (!key || !nonce || std::strlen(nonce) != 32 || std::strspn(nonce, "0123456789abcdef") != 32 ||
        !crypto || !datagram) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> guard(port_mutex);
    if (voice_port::open() || cody_host_manual_time_us.load() != 0) return ESP_ERR_INVALID_STATE;
    auto error = cody_host_audio_prepare();
    if (error == ESP_OK) error = cody_host_prepare_voice_snapshot();
    if (error != ESP_OK) return error;
    std::memcpy(link.data(), key, link.size());
    std::memcpy(presence.data(), nonce, presence.size());
    voice_port::crypto = crypto;
    voice_port::datagram = datagram;
    voice_port::enabled.store(true, std::memory_order_release);
    return ESP_OK;
}

// pcm: Optional borrowed enhanced mono microphone samples, isolated from physical inputs.
// frames: Number of acquired 16 kHz samples.
// speech: Explicit simulated VAD classification.
// Exception: Returns original snapshot errors; transport results are published by the firmware.
VOICE_API int cody_host_voice_step(const int16_t *pcm, size_t frames, uint32_t speech)
{
    if ((frames && !pcm) || frames > 1600 || speech > 1) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> guard(port_mutex);
    if (!voice_port::open()) return ESP_ERR_INVALID_STATE;
    auto &snapshots = LUNASHELL::DeviceSnapshotService::instance();
    if (frames) {
        const auto error = snapshots.reportVoice(LUNASHELL::VoiceState::Listening, ESP_OK, 0);
        if (error != ESP_OK) return error;
        LUNASHELL::feedVoiceInput(pcm, frames, speech != 0, ESP_OK);
    }
    bool refresh = false;
    LUNASHELL::tickVoiceInputTransport(link.data(), kDevice, "127.0.0.1", presence.data(), true, refresh);
    return ESP_OK;
}

// action: Studio automation equivalent of the retired UI actions, from Ask through Stop.
// Exception: Refuses stale/unavailable actions and preserves session owner errors.
VOICE_API int cody_host_voice_action(uint32_t action)
{
    using namespace LUNASHELL;
    std::lock_guard<std::mutex> guard(port_mutex);
    if (!voice_port::open()) return ESP_ERR_INVALID_STATE;
    VoiceSnapshot voice{};
    auto error = DeviceSnapshotService::instance().readVoiceObservation(voice);
    if (error != ESP_OK) return error;
    bool accepted = false;
    switch (action) {
    case 1: case 2:
        setVoiceInputRouteAvailable(true);
        error = requestVoiceInput(VoiceInputTrigger::DeviceButton, &accepted,
            action == 1 ? VoiceInputMode::Ask : VoiceInputMode::Live);
        break;
    case 3: error = beginVoiceInputCountdown(voice.input.started_at_us, accepted); break;
    case 4: error = finishVoiceInput(voice.input.started_at_us, accepted); break;
    case 5: return interruptVoiceReply(voice.input.started_at_us);
    case 6: error = cancelVoiceInput(voice.input.started_at_us, accepted); break;
    default: return ESP_ERR_INVALID_ARG;
    }
    return error != ESP_OK ? error : accepted ? ESP_OK : ESP_ERR_INVALID_STATE;
}

// phase: Receives the actual firmware capture/delivery phase.
// playing: Receives the firmware speaker state.
// Exception: Reports snapshot acquisition failure.
VOICE_API int cody_host_voice_state(uint32_t *phase, uint32_t *playing)
{
    if (!phase || !playing) return ESP_ERR_INVALID_ARG;
    LUNASHELL::VoiceSnapshot voice{};
    const auto error = LUNASHELL::DeviceSnapshotService::instance().readVoiceObservation(voice);
    if (error == ESP_OK) {
        *phase = static_cast<uint32_t>(voice.input.phase);
        *playing = voice.input.reply_playing;
    }
    return error;
}

// No parameters. The caller joins its pump before releasing callback references.
// Exception: Reports the stopped microphone state to the canonical snapshot.
VOICE_API int cody_host_voice_disable()
{
    std::lock_guard<std::mutex> guard(port_mutex);
    if (!voice_port::enabled.exchange(false)) return ESP_OK;
    cody_host_retire_voice_session();
    voice_port::crypto = nullptr;
    voice_port::datagram = nullptr;
    link.fill(0);
    presence.fill(0);
    return LUNASHELL::DeviceSnapshotService::instance().reportVoice(LUNASHELL::VoiceState::Disabled, ESP_OK, 0);
}
