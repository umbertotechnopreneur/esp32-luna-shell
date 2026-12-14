/* Copyright (c) 2026 Umberto Giacobbi */
#include "../../components/CODY_companion/src/runtime/CODY_recorded_voice_client.hpp"

#include "CODY_recorded_voice.hpp"
#include "CODY_audio_test.hpp"
#include "CODY_codex_pairing.hpp"
#include "CODY_openai_credential.hpp"
#include "CODY_settings.hpp"
#include "CODY_standalone_profile.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_recorded_voice.hpp"
#include "LUNASHELL_voice_reply.hpp"
#include "esp_timer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <thread>

#if defined(_WIN32)
#define LIVE_HOST_API extern "C" __declspec(dllexport)
#else
#define LIVE_HOST_API extern "C" __attribute__((visibility("default")))
#endif

namespace {
using namespace std::chrono_literals;
using CODY::RecordedVoiceClient::kLiveInterrupted;
constexpr unsigned kSockets = 4;
constexpr size_t kBlock = 320;
std::mutex s_source_lock;
LUNASHELL::recorded_voice::Source s_source{};
std::atomic_bool s_enabled{false};
std::atomic_bool s_test_mic{false};
std::mutex s_pairing_lock;
CODY::CodexPairingView s_simulated_pairing{};
std::atomic_uint32_t s_opened{}, s_allowed{}, s_ready{}, s_interrupted{}, s_canceled{}, s_late_rejected{}, s_live_workers{};
std::array<std::atomic_uint32_t, kSockets> s_markers{};
constexpr std::array<int16_t, 3> kWakeMarkers{1487, 1879, 2301};
std::array<std::atomic_uint32_t, kWakeMarkers.size()> s_wake_markers{};
std::atomic_bool s_review_reply_ready{false};
std::atomic_uint32_t s_transcriptions{}, s_audio_turns{}, s_text_turns{}, s_review_frames{}, s_review_checksum{};
constexpr char kTestTranscript[] = "Ciao, Sof\xC3\xAC.";
constexpr char kTestAnswer[] = "The recording arrived. Here's my spoken reply.";

struct WorkerGuard {
    WorkerGuard() { ++s_live_workers; }
    ~WorkerGuard() { --s_live_workers; }
};

// Generate distinguishable test tones. A retired socket generates one deliberately late block.
std::array<uint8_t, kBlock * 2> tone(unsigned socket, unsigned blocks)
{
    std::array<uint8_t, kBlock * 2> bytes{};
    for (size_t i = 0; i < kBlock; ++i) {
        const double position = static_cast<double>(blocks * kBlock + i);
        const auto pcm = static_cast<uint16_t>(static_cast<int16_t>(
            std::sin(position * (350 + 120 * socket) * 6.283185307179586 / 16000) * 5000));
        bytes[i * 2] = static_cast<uint8_t>(pcm);
        bytes[i * 2 + 1] = static_cast<uint8_t>(pcm >> 8);
    }
    return bytes;
}
} // namespace

// No parameters. Simulate a previous login only when the test explicitly requests one.
// Exception: None. No token, physical device or network is used.
LIVE_HOST_API void cody_host_simulate_existing_login()
{
    std::lock_guard lock(s_pairing_lock);
    s_simulated_pairing = {};
    s_simulated_pairing.phase = CODY::CodexPairingPhase::Linked;
    s_simulated_pairing.meter = CODY::CodexMeterPhase::Loading;
}

// verified: Synthetic result of an authenticated Codex read over the current simulated route.
// Exception: Rejects missing simulated login or an unusable route for a positive result.
LIVE_HOST_API esp_err_t cody_host_simulate_codex_connection(bool verified)
{
    CODY::CodexConnectionProof proof{};
    if (verified) {
        LUNASHELL::HardwareStatus hardware{};
        const auto error = LUNASHELL::DeviceSnapshotService::instance().readHardwareStatus(hardware);
        if (error != ESP_OK) return error;
        if (!CODY::codex_wifi_route_available(hardware.wifi)) return ESP_ERR_INVALID_STATE;
        proof = {esp_timer_get_time(), hardware.wifi.event_sequence};
    }
    std::lock_guard lock(s_pairing_lock);
    if (!s_simulated_pairing.has_login()) return ESP_ERR_INVALID_STATE;
    s_simulated_pairing.meter = verified ? CODY::CodexMeterPhase::Ready : CODY::CodexMeterPhase::Failed;
    s_simulated_pairing.connection = proof;
    return ESP_OK;
}

namespace CODY {
// No parameters. Exception: The simulator has no quota transport.
esp_err_t start_codex_meter() { return ESP_OK; }

// replace_existing: Mirrors the device's explicit replacement confirmation.
// Exception: A synthetic login requires the explicit host fixture.
esp_err_t start_codex_pairing(bool replace_existing)
{
    std::lock_guard lock(s_pairing_lock);
    if (!s_simulated_pairing.has_login()) return ESP_ERR_NOT_SUPPORTED;
    if (!replace_existing || s_simulated_pairing.pairing_pending()) return ESP_ERR_INVALID_STATE;
    s_simulated_pairing.phase = CodexPairingPhase::AwaitingPhone;
    return ESP_OK;
}

// No parameters. Exception: The offline fixture has no authenticated usage transport.
esp_err_t refresh_codex_meter() { return ESP_ERR_NOT_SUPPORTED; }

// No parameters. Exception: None. Retire only the simulated request.
void cancel_codex_pairing()
{
    std::lock_guard lock(s_pairing_lock);
    s_simulated_pairing.phase = CodexPairingPhase::Idle;
}

// No parameters. Exception: None. This marker is never a usable authorization code.
CodexPairingView read_codex_pairing()
{
    std::lock_guard lock(s_pairing_lock);
    auto view = s_simulated_pairing;
    if (view.phase == CodexPairingPhase::AwaitingPhone) std::strcpy(view.code, "SIMU-LATE");
    return view;
}
} // namespace CODY

namespace LUNASHELL::recorded_voice {
void bind_source(Source source)
{
    std::lock_guard<std::mutex> lock(s_source_lock);
    s_source = source;
}
// No parameters. Exception: None. Synthetic input does not enable the provider.
bool source_available() { return s_enabled.load() || s_test_mic.load(); }
} // namespace LUNASHELL::recorded_voice

extern "C" esp_err_t LUNASHELL_wifi_expedite_reconnect(void) { return ESP_ERR_NOT_SUPPORTED; }
extern "C" esp_err_t cody_host_seed_previous_companion();

namespace CODY::RecordedVoiceClient {
// audio: Test-only recording submitted by the real coordinator.
// frames: Exact number of source samples received by the simulated provider.
// Exception: None. Publishes a receipt without retaining the submitted audio.
static void observe_review_pcm(const int16_t *audio, size_t frames)
{
    uint32_t checksum = 2166136261U;
    for (size_t i = 0; i < frames; ++i)
        checksum = (checksum ^ static_cast<uint16_t>(audio[i])) * 16777619U;
    s_review_checksum = checksum;
    s_review_frames = static_cast<uint32_t>(frames);
}

// audio and frames: Test PCM submitted for transcription.
// text and capacity: Bounded UTF-8 transcript output.
// io: Production cancellation boundary, without a network call.
// Exception: Rejects an empty, oversize or already canceled request.
esp_err_t transcribe(const int16_t *audio, size_t frames, char *text, size_t capacity, const Callbacks &io)
{
    if (!s_enabled.load()) return ESP_ERR_NOT_SUPPORTED;
    if (!audio || !frames || !text || capacity < sizeof(kTestTranscript)) return ESP_ERR_INVALID_ARG;
    if (io.cancelled(io.context)) return ESP_ERR_INVALID_STATE;
    observe_review_pcm(audio, frames);
    ++s_transcriptions;
    std::memcpy(text, kTestTranscript, sizeof(kTestTranscript));
    return ESP_OK;
}

// audio and frames: Reviewed recording, when submitted as audio.
// text: UTF-8 test transcript, when submitted as text.
// nickname: Receives the device profile name, unused by this fixture.
// response and capacity: Bounded test reply transcript, returned after sending the PCM.
// io: Actual coordinator's cancellation and playback callbacks.
// Exception: Preserves cancellation and mixer errors; never opens a real network connection.
esp_err_t reply(const int16_t *audio, size_t frames, const char *text, const char *,
    char *response, size_t capacity, const Callbacks &io)
{
    if (!s_enabled.load()) return ESP_ERR_NOT_SUPPORTED;
    if (!response || capacity < sizeof(kTestAnswer)) return ESP_ERR_INVALID_ARG;
    if (io.cancelled(io.context)) return ESP_ERR_INVALID_STATE;
    if (audio && frames && !text) {
        observe_review_pcm(audio, frames);
        ++s_audio_turns;
    } else if (!audio && !frames && text && std::strcmp(text, kTestTranscript) == 0) {
        ++s_text_turns;
    } else {
        return ESP_ERR_INVALID_ARG;
    }
    const auto deadline = std::chrono::steady_clock::now() + 8s;
    while (!s_review_reply_ready.load()) {
        if (io.cancelled(io.context)) return ESP_ERR_INVALID_STATE;
        if (std::chrono::steady_clock::now() >= deadline) return ESP_ERR_TIMEOUT;
        std::this_thread::sleep_for(5ms);
    }
    for (unsigned block = 0; block < 65; ++block) {
        if (io.cancelled(io.context)) return ESP_ERR_INVALID_STATE;
        const auto bytes = tone(1, block);
        int16_t pcm[kBlock];
        std::memcpy(pcm, bytes.data(), sizeof(pcm));
        const auto error = io.play(io.context, pcm, kBlock);
        if (error != ESP_OK) return error;
    }
    std::memcpy(response, kTestAnswer, sizeof(kTestAnswer));
    return ESP_OK;
}

esp_err_t live(const char *, LiveHistory &, bool resumed, int64_t deadline, const LiveCallbacks &io)
{
    if (!s_enabled.load()) return ESP_ERR_NOT_SUPPORTED;
    WorkerGuard active;
    const auto socket = ++s_opened;
    if (socket >= kSockets || resumed != (socket > 1)) return ESP_ERR_INVALID_STATE;
    const auto late = tone(socket, 0);
    const auto canceled = [&] {
        if (!io.session.cancelled(io.session.context)) return false;
        ++s_canceled;
        if (io.queue_output(io.session.context, late.data(), late.size(), true) == ESP_ERR_INVALID_STATE)
            ++s_late_rejected;
        return true;
    };
    // The scenario owns the point where the simulated session.started can arrive.
    while (s_allowed.load() < socket) {
        if (canceled()) return ESP_ERR_INVALID_STATE;
        if (esp_timer_get_time() >= deadline) return ESP_ERR_TIMEOUT;
        std::this_thread::sleep_for(5ms);
    }
    if (canceled()) return ESP_ERR_INVALID_STATE;
    io.ready(io.session.context);
    s_ready = socket;
    unsigned blocks = 0;
    int16_t pcm[kBlock]{};
    auto next_output = std::chrono::steady_clock::now();
    for (;;) {
        if (canceled()) return ESP_ERR_INVALID_STATE;
        const auto service = io.service_output(io.session.context);
        if (service == kLiveInterrupted) {
            ++s_interrupted;
            if (io.queue_output(io.session.context, late.data(), late.size(), true) == kLiveInterrupted)
                ++s_late_rejected;
            return service;
        }
        if (service != ESP_OK) return service;
        if (esp_timer_get_time() >= deadline) return ESP_ERR_TIMEOUT;
        const auto read = io.take_input(io.session.context, pcm, kBlock);
        if (socket == 1) {
            for (size_t i = 0; i < read; ++i)
                for (size_t marker = 0; marker < kWakeMarkers.size(); ++marker)
                    if (pcm[i] == kWakeMarkers[marker]) ++s_wake_markers[marker];
        }
        const auto marker = static_cast<int16_t>((socket - 1) * 1111);
        for (size_t i = 0; marker && i < read; ++i)
            if (pcm[i] == marker) ++s_markers[socket];
        // A replacement replies only after it has received the retained correction.
        const bool input_received = socket == 1 || s_markers[socket].load() >= 960;
        if (const auto now = std::chrono::steady_clock::now(); input_received && now >= next_output && blocks < 200) {
            const auto bytes = tone(socket, blocks++);
            next_output = now + 20ms;
            const auto error = io.queue_output(io.session.context, bytes.data(), bytes.size(), true);
            if (error == kLiveInterrupted) continue;
            if (error != ESP_OK) return error;
        }
        std::this_thread::sleep_for(5ms);
    }
}
} // namespace CODY::RecordedVoiceClient

LIVE_HOST_API esp_err_t cody_host_standalone_live_seed()
{
    auto error = cody_host_seed_previous_companion();
    if (error != ESP_OK) return error;
    CODY::StandaloneProfile profile{};
    error = CODY::load_standalone_profile(profile);
    if (error != ESP_OK) return error;
    profile.step = CODY::MuseSetupStep::Complete;
    return CODY::save_standalone_profile(profile);
}

// connected: Synthetic Wi-Fi availability, independent of local microphone and playback owners.
// Exception: Preserves the snapshot writer's status.
LIVE_HOST_API esp_err_t cody_host_standalone_review_wifi(bool connected)
{
    LUNASHELL::HardwareStatus hardware{};
    auto &snapshots = LUNASHELL::DeviceSnapshotService::instance();
    const auto error = snapshots.readHardwareStatus(hardware);
    if (error != ESP_OK) return error;
    LUNASHELL::WifiSnapshot wifi{};
    wifi.health = LUNASHELL::DeviceHealth::Ready;
    wifi.data_valid = wifi.connection_state_valid = wifi.started = true;
    wifi.connected = wifi.ip_acquired = connected;
    wifi.last_error = ESP_OK;
    wifi.last_attempt_at_us = wifi.last_success_at_us = esp_timer_get_time();
    wifi.event_sequence = hardware.wifi.event_sequence + 1U;
    if (connected) std::strcpy(wifi.ip_address, "192.0.2.31");
    return snapshots.reportWifi(wifi);
}

LIVE_HOST_API esp_err_t cody_host_standalone_live_enable()
{
    const auto result = cody_host_standalone_review_wifi(true);
    if (result == ESP_OK) s_enabled = true;
    return result;
}

// ready: Lets the simulated provider speak after the test observes the Sending scene.
LIVE_HOST_API void cody_host_standalone_review_reply_ready(bool ready) { s_review_reply_ready = ready; }

// out and capacity: Fixed-size counters for the native scene, mixer and simulated provider.
// text and text_capacity: The current test-only transcript, always NUL terminated on success.
// Exception: Rejects insufficient storage without a partial receipt.
LIVE_HOST_API esp_err_t cody_host_standalone_review_state(uint32_t *out, size_t capacity,
    char *text, size_t text_capacity)
{
    CODY::RecordedVoiceView view{};
    CODY::read_recorded_voice(view);
    if (!out || capacity != 12 || !text || text_capacity < sizeof(view.text)) return ESP_ERR_INVALID_ARG;
    const auto playback = LUNASHELL::voice_reply::status();
    out[0] = static_cast<uint32_t>(view.phase);
    out[1] = view.announcing || playback.playing;
    out[2] = view.error;
    out[3] = view.elapsed_ms;
    out[4] = view.generation;
    out[5] = s_transcriptions.load();
    out[6] = s_audio_turns.load();
    out[7] = s_text_turns.load();
    out[8] = s_review_frames.load();
    out[9] = s_review_checksum.load();
    out[10] = playback.active;
    out[11] = playback.retired_frames;
    std::memcpy(text, view.text, sizeof(view.text));
    return ESP_OK;
}

LIVE_HOST_API void cody_host_standalone_live_ready(unsigned socket) { s_allowed = socket; }

// age_ms: Age of a synthetic detector result. No acoustic recognition is run at this boundary.
// Exception: Rejects timestamps outside the native monotonic clock range.
LIVE_HOST_API esp_err_t cody_host_standalone_live_wake(uint32_t age_ms)
{
    const auto observed = esp_timer_get_time() - static_cast<int64_t>(age_ms) * 1000;
    if (observed <= 0) return ESP_ERR_INVALID_ARG;
    return LUNASHELL::DeviceSnapshotService::instance().reportVoice(
        LUNASHELL::VoiceState::Listening, ESP_OK, observed);
}

// enabled: Real Sofia setting applied to the isolated simulator preferences.
// Exception: Preserves the settings owner's storage and publication errors.
LIVE_HOST_API esp_err_t cody_host_standalone_live_sofia(bool enabled)
{
    return CODY::persist_companion_preference(CODY::PreferenceId::Sofia, enabled ? 1U : 0U);
}

// out and capacity: Counts of old lead-in, retained tail and post-wake samples sent on socket one.
// Exception: Requires the exact receipt size.
LIVE_HOST_API esp_err_t cody_host_standalone_live_wake_pcm(uint32_t *out, size_t capacity)
{
    if (!out || capacity != s_wake_markers.size()) return ESP_ERR_INVALID_ARG;
    for (size_t i = 0; i < s_wake_markers.size(); ++i) out[i] = s_wake_markers[i].load();
    return ESP_OK;
}

// enabled: Permit explicitly injected microphone blocks without linking a provider.
// Exception: None. Does not open a physical input device or change Wi-Fi.
LIVE_HOST_API void cody_host_audio_test_mic(bool enabled) { s_test_mic = enabled; }

// out and capacity: Exact test state, retired mixer samples and provider invocation counters.
// Exception: Reject an invalid output buffer before changing it.
LIVE_HOST_API esp_err_t cody_host_audio_test_state(uint32_t *out, size_t capacity)
{
    if (!out || capacity != 8) return ESP_ERR_INVALID_ARG;
    const auto test = CODY::read_audio_test();
    const auto playback = LUNASHELL::voice_reply::status();
    out[0] = static_cast<uint32_t>(test.phase);
    out[1] = test.tenths;
    out[2] = test.ready;
    out[3] = test.error;
    out[4] = playback.active;
    out[5] = playback.retired_frames;
    out[6] = s_opened.load() + s_transcriptions.load() + s_audio_turns.load() + s_text_turns.load();
    out[7] = s_review_frames.load();
    return ESP_OK;
}

LIVE_HOST_API esp_err_t cody_host_standalone_live_feed(int16_t sample, bool speech, uint32_t frames)
{
    if (!frames || frames > kBlock) return ESP_ERR_INVALID_ARG;
    LUNASHELL::recorded_voice::Source source{};
    {
        std::lock_guard<std::mutex> lock(s_source_lock);
        source = s_source;
    }
    if (!source.samples) return ESP_ERR_INVALID_STATE;
    int16_t block[kBlock];
    std::fill_n(block, frames, sample);
    source.samples(block, frames, speech);
    return ESP_OK;
}

LIVE_HOST_API esp_err_t cody_host_standalone_live_state(uint32_t *out, size_t capacity)
{
    if (!out || capacity < 12) return ESP_ERR_INVALID_ARG;
    CODY::RecordedVoiceView view{};
    CODY::read_recorded_voice(view);
    out[0] = static_cast<uint32_t>(view.phase);
    out[1] = view.announcing;
    out[2] = view.resuming_live;
    out[3] = view.error;
    out[4] = s_opened.load();
    out[5] = s_ready.load();
    out[6] = s_interrupted.load();
    out[7] = s_canceled.load();
    out[8] = s_late_rejected.load();
    out[9] = s_live_workers.load();
    out[10] = s_markers[2].load();
    out[11] = s_markers[3].load();
    return ESP_OK;
}
