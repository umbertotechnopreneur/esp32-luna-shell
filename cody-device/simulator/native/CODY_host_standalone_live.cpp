/* Copyright (c) 2026 Umberto Giacobbi */
#include "../../components/CODY_companion/src/runtime/CODY_recorded_voice_client.hpp"

#include "CODY_recorded_voice.hpp"
#include "CODY_openai_credential.hpp"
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
std::atomic_uint32_t s_opened{}, s_allowed{}, s_ready{}, s_interrupted{}, s_canceled{}, s_late_rejected{}, s_live_workers{};
std::array<std::atomic_uint32_t, kSockets> s_markers{};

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

namespace LUNASHELL::recorded_voice {
void bind_source(Source source)
{
    std::lock_guard<std::mutex> lock(s_source_lock);
    s_source = source;
}
bool source_available() { return s_enabled.load(); }
} // namespace LUNASHELL::recorded_voice

extern "C" esp_err_t LUNASHELL_wifi_expedite_reconnect(void) { return ESP_ERR_NOT_SUPPORTED; }
extern "C" esp_err_t cody_host_seed_previous_companion();
bool CODY::openai_credential_is_persistent() { return false; }

namespace CODY::RecordedVoiceClient {
esp_err_t transcribe(const int16_t *, size_t, char *, size_t, const Callbacks &) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t reply(const int16_t *, size_t, const char *, const char *, char *, size_t, const Callbacks &)
{
    return ESP_ERR_NOT_SUPPORTED;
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

LIVE_HOST_API esp_err_t cody_host_standalone_live_enable()
{
    LUNASHELL::WifiSnapshot wifi{};
    wifi.health = LUNASHELL::DeviceHealth::Ready;
    wifi.data_valid = wifi.connection_state_valid = wifi.started = wifi.connected = wifi.ip_acquired = true;
    wifi.last_error = ESP_OK;
    wifi.last_attempt_at_us = wifi.last_success_at_us = esp_timer_get_time();
    std::strcpy(wifi.ip_address, "192.0.2.31");
    const auto result = LUNASHELL::DeviceSnapshotService::instance().reportWifi(wifi);
    if (result == ESP_OK) s_enabled = true;
    return result;
}

LIVE_HOST_API void cody_host_standalone_live_ready(unsigned socket) { s_allowed = socket; }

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
