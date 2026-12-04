// The production downlink control loop uses a synthetic LAN clock and speaker.
// AES-GCM and the peer's response cache are tested separately in verify_cody_voice_gateway.
#include "LUNASHELL_voice_downlink.hpp"
#include "LUNASHELL_voice_input.hpp"
#include "LUNASHELL_voice_reply.hpp"
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <deque>
#include <vector>

using LUNASHELL::VoiceInputFailure;
using LUNASHELL::VoiceInputMode;
using LUNASHELL::VoiceInputPhase;
using LUNASHELL::voice_downlink::Kind;
constexpr size_t kHeader = 49, kChunk = 480, kPacket = kHeader + kChunk * 2 + 16;
uint8_t s_packet[kPacket]{}, s_reply[kPacket + 7]{}, s_plain[kChunk * 2 + 7]{};
#include "downlink_state.inc"
ReplyControl s_control{};
LUNASHELL::voice_downlink::Window s_downlink{};
LUNASHELL::VoiceInputObservation s_observation{};
bool s_begun = true, s_final = false;
int64_t s_last_ack_at = 0, clock_us = 1000;
struct Request { uint32_t sequence, value; uint8_t flag; };
std::vector<Request> sends;
std::deque<uint8_t> speaker;
bool audio_active = false;
esp_err_t playback_error = ESP_OK;

// phase: Observed transition. error and failure preserve the owner of a terminal fault.
esp_err_t publish(VoiceInputPhase phase, esp_err_t error = ESP_OK, VoiceInputFailure failure = VoiceInputFailure::None)
{
    s_observation.phase = phase;
    s_observation.error = error;
    s_observation.failure = failure;
    if (!LUNASHELL::voice_input_phase_active(phase)) s_observation.reply_playing = false;
    return error;
}
// error: This fixture's sends always succeed.
bool retryable_socket_error(int error) { (void)error; return false; }

// encrypt: Selects plaintext framing for the fixture's simulated wire.
// packet: Authenticated shape with dummy tag. AES is exercised by the Python peer test.
// size: Input length.
// output: Result buffer.
// capacity: Exact output bound.
// written: Actual result length.
// domain: Original firmware nonce domain.
// Exception: A fixture bounds violation fails the test.
esp_err_t crypt(bool encrypt, const uint8_t *packet, size_t size, uint8_t *output,
                size_t capacity, size_t &written, const char *domain = nullptr)
{
    (void)domain;
    written = encrypt ? size + 16 : size - 16;
    assert(written <= capacity);
    std::memcpy(output, packet + kHeader, encrypt ? size : written);
    if (encrypt) std::memset(output + size, 0, 16);
    return ESP_OK;
}

uint32_t get32(const uint8_t *input);
namespace voice_port {
// data: Firmware request.
// size: Exact datagram size.
// Exception: A malformed request fails the test.
int send(const uint8_t *data, size_t size)
{
    assert(size == kHeader + 4 + 16);
    sends.push_back({get32(data + 42), get32(data + kHeader), data[46]});
    return static_cast<int>(size);
}
}
namespace LUNASHELL::voice_reply {
// No parameters. Three network blocks fit, matching the device's reply producer.
Status status() { return {audio_active, speaker.size() < 3 && playback_error == ESP_OK, 0, playback_error}; }
// pcm: One block marked with a sample index.
// frames: 30 ms of synthetic audio.
// Exception: Returns backpressure while all three speaker slots are occupied.
esp_err_t enqueue(const uint8_t *pcm, size_t frames)
{
    if (playback_error != ESP_OK) return playback_error;
    assert(frames == kChunk && (s_observation.phase == VoiceInputPhase::Listening ||
        (s_observation.mode == VoiceInputMode::Ask && s_observation.phase == VoiceInputPhase::Received)));
    if (speaker.size() == 3) return ESP_ERR_NOT_FINISHED;
    speaker.push_back(pcm[0]);
    audio_active = true;
    return ESP_OK;
}
// discard: Immediate local stop vs a normal drain to the clocked speaker.
void finish(bool discard)
{
    if (discard) speaker.clear();
    audio_active = !speaker.empty();
}
}
#include "downlink_control.inc"

// No parameters. Start a fresh in-process session with the same production control state as START.
void start()
{
    sends.clear();
    speaker.clear();
    audio_active = false;
    playback_error = ESP_OK;
    s_final = false;
    s_control = {};
    s_observation = {};
    s_observation.mode = VoiceInputMode::Live;
    s_observation.phase = VoiceInputPhase::Listening;
    clock_us = 1000;
}

// request: Originating pull/interrupt, including stale in-flight packets.
// kind: PCM or control marker.
// ordinal: Packet position within this reply.
// count: Negotiated packet count.
// value: Test PCM ID or cursor.
// Exception: Any rejected valid fixture reply fails the test.
void received(Request request, Kind kind, uint8_t ordinal, uint8_t count, uint32_t value)
{
    std::memcpy(s_reply, "CYA2", 4);
    s_reply[46] = request.flag;
    const size_t payload = request.flag == 6 ? 4 : kind == Kind::Pcm ? kChunk * 2 : 0;
    const size_t size = 7 + payload;
    s_reply[47] = uint8_t(size >> 8);
    s_reply[48] = uint8_t(size);
    put32(request.sequence, s_reply + kHeader);
    s_reply[kHeader + 4] = uint8_t(kind);
    s_reply[kHeader + 5] = ordinal;
    s_reply[kHeader + 6] = count;
    if (request.flag == 6) put32(value, s_reply + kHeader + 7);
    else if (payload) std::memset(s_reply + kHeader + 7, uint8_t(value), payload);
    assert(receive_control(kHeader + size + 16, clock_us) == ESP_OK);
}

// No parameters. Output clocks continuously at one block per 30 ms after initial startup.
// The peer delays every reply by 40–43 ms, reorders each four-packet window and loses a packet once.
void loss_and_jitter()
{
    start();
    struct Arrival { int64_t time; Request request; uint8_t ordinal; };
    std::vector<Arrival> arrivals;
    unsigned played = 0;
    size_t requests = 0;
    bool dropped = false;
    unsigned second_window_requests = 0;
    int64_t next_play = 0;
    for (; clock_us <= 900000; clock_us += 1000) {
        for (auto &event : arrivals) {
            if (event.time != clock_us) continue;
            received(event.request, Kind::Pcm, event.ordinal, 4, event.request.value + event.ordinal);
        }
        if (next_play && clock_us == next_play) {
            assert(!speaker.empty() && speaker.front() == played);
            speaker.pop_front();
            ++played;
            next_play += 30000;
        }
        if ((clock_us - 1000) % 5000 == 0) assert(tick_control(clock_us) == ESP_OK);
        if (!next_play && !speaker.empty()) next_play = clock_us + 30000;
        while (requests < sends.size()) {
            const auto request = sends[requests++];
            assert(request.flag == 5);
            if (request.sequence == 2) ++second_window_requests;
            for (uint8_t i = 0; i < 4; ++i) {
                if (!dropped && request.sequence == 2 && i == 1) { dropped = true; continue; }
                arrivals.push_back({clock_us + 40000 + (3-i)*1000, request, i});
            }
            arrivals.push_back({clock_us + 49000, request, 0}); // Duplicate, possibly already retired.
        }
    }
    assert(dropped && second_window_requests >= 2 && played >= 27);
    std::printf("40-43 ms RTT, reordered datagrams, one loss: %u contiguous 30-ms blocks played\n", played);
}

// No parameters. A missing pull cannot block interruption, and microphone ACKs cannot mask a dead downlink.
void interrupt_and_timeout()
{
    start();
    assert(tick_control(clock_us) == ESP_OK);
    const auto old = sends.back();
    s_control.interrupt_sample = 8765;
    s_control.interrupt = true;
    assert(tick_control(clock_us += 5000) == ESP_OK);
    const auto stop = sends.back();
    assert(stop.sequence == old.sequence + 1 && stop.flag == 6 && stop.value == 8765);
    received(old, Kind::Pcm, 0, 1, 255);
    assert(speaker.empty());
    received(stop, Kind::Pending, 0, 1, 4);
    assert(tick_control(clock_us += 5000) == ESP_OK);
    assert(sends.back().flag == 5 && sends.back().value == 4);
    clock_us += LUNASHELL::voice_poll::kAckTimeoutUs;
    s_last_ack_at = clock_us; // The other direction is still healthy.
    assert(tick_control(clock_us) == ESP_ERR_TIMEOUT);
}

// No parameters. Finish may race an in-flight burst; discard its prefix while acknowledging EOF.
void finish_with_pending_pcm()
{
    start();
    assert(tick_control(clock_us) == ESP_OK);
    const auto request = sends.back();
    s_observation.phase = VoiceInputPhase::Sending;
    s_observation.end_sent = true;
    received(request, Kind::Eof, 2, 3, 0);
    received(request, Kind::Pcm, 0, 3, 7);
    received(request, Kind::Pcm, 1, 3, 8);
    assert(tick_control(clock_us += 5000) == ESP_OK);
    assert(speaker.empty() && s_observation.phase == VoiceInputPhase::Delivered);
}

// No parameters. Driver failure after END must surface even while a complete window waits for space
// or while the last block is draining at EOF.
void ask_playback_failure_after_end()
{
    for (const bool draining : {false, true}) {
        start();
        s_final = true;
        s_observation.mode = VoiceInputMode::Ask;
        s_observation.phase = VoiceInputPhase::Received;
        s_observation.end_sent = true;
        assert(tick_control(clock_us) == ESP_OK);
        const auto request = sends.back();
        received(request, Kind::Pcm, 0, 4, 10);
        received(request, Kind::Pcm, 1, 4, 11);
        received(request, Kind::Pcm, 2, 4, 12);
        received(request, draining ? Kind::Eof : Kind::Pcm, 3, 4, 13);
        assert(tick_control(clock_us += 5000) == ESP_OK);
        assert(s_observation.reply_playing && speaker.size() == 3);
        assert(draining ? s_control.final : s_control.pending == 5);
        audio_active = false;
        speaker.clear();
        playback_error = ESP_ERR_NOT_FINISHED;
        assert(tick_control(clock_us += 5000) == playback_error);
        assert(s_observation.phase == VoiceInputPhase::Failed && s_observation.failure == VoiceInputFailure::Playback);
        assert(s_observation.error == playback_error && !s_observation.reply_playing && sends.size() == 1);
    }
}

// No parameters. A confirmed remote error never becomes an ambiguous delivery or a local playback fault.
void confirmed_host_reply_failure()
{
    for (const auto mode : {VoiceInputMode::Ask, VoiceInputMode::Live}) {
        start();
        s_observation.mode = mode;
        if (mode == VoiceInputMode::Ask) {
            s_final = true;
            s_observation.phase = VoiceInputPhase::Received;
            s_observation.end_sent = true;
        }
        assert(tick_control(clock_us) == ESP_OK);
        received(sends.back(), Kind::Failed, 0, 1, 0);
        assert(tick_control(clock_us += 5000) == ESP_FAIL);
        assert(s_observation.phase == VoiceInputPhase::Failed && s_observation.failure == VoiceInputFailure::PcReply);
        assert(!s_observation.reply_playing && speaker.empty() && sends.size() == 1);
    }
}

// No parameters. Execute the production receive, drain and send loop with timing controlled above.
int main()
{
    loss_and_jitter();
    interrupt_and_timeout();
    finish_with_pending_pcm();
    ask_playback_failure_after_end();
    confirmed_host_reply_failure();
}
