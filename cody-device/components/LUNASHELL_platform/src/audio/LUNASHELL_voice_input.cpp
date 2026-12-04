// The AFE owns microphone PCM. The paired CCP worker authenticates upload and reply controls.
#include "LUNASHELL_voice_input.hpp"
#include "LUNASHELL_voice_reply.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_platform.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "psa/crypto.h"
#include "lwip/sockets.h"
#include "lwip/inet.h"
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <cstring>
#include <mutex>
#include <algorithm>

namespace {
constexpr char kTag[] = "LUNASHELL_voice_input";
constexpr size_t kSamples = 160000; // Ten seconds of unacknowledged mono PCM16.
constexpr uint32_t kUtteranceSamples = 60U * 16000U;
constexpr uint32_t kSilenceSamples = 5U * 16000U;
constexpr int64_t kCountdownUs = 3000000;
constexpr int64_t kPrepareTimeoutUs = 15000000;
constexpr size_t kChunk = 480;
constexpr size_t kHeader = 49;
constexpr size_t kPacket = kHeader + kChunk * 2 + 16;
constexpr uint8_t kDestinationRejected = 7;
std::mutex s_mutex;
int16_t *s_ring;
size_t s_read, s_write, s_count, s_inflight_samples;
LUNASHELL::VoiceInputObservation s_observation{};
uint8_t s_session[16]{};
uint8_t s_destination_digest[32]{};
uint8_t s_presence[16]{};
uint8_t s_packet[kPacket]{};
// Control replies carry the echoed request sequence, record kind and up to 480 PCM frames.
uint8_t s_reply[kPacket + 5]{};
uint8_t s_plain[5 + kChunk * 2]{};
struct ReplyControl {
    uint8_t packet[kHeader + 4 + 16]{};
    uint32_t sequence = 0, block = 0, acknowledged = 0;
    int64_t sent_at = 0, poll_after = 0;
    uint32_t speech_frames = 0;
    uint8_t pending = 0;
    bool interrupt = false, barrier = false, final = false;
};
ReplyControl s_control;
uint8_t s_key[32]{};
uint8_t s_retained_link_key[32]{};
struct PendingAudioPacket {
    uint8_t bytes[kPacket]{};
    size_t size = 0;
    size_t samples = 0;
    uint32_t sequence = 0;
    int64_t sent_at = 0;
};
constexpr size_t kWindow = 4;
PendingAudioPacket s_window[kWindow]{};
static_assert(sizeof(s_window) <= 4352, "Audio ciphertext window is component-owned, never task stack storage");
size_t s_window_read, s_window_count, s_reserved;
uint32_t s_sequence, s_ack_counter;
size_t s_packet_size;
int s_socket = -1;
sockaddr_in s_peer{};
int64_t s_sent_at, s_last_ack_at;
int64_t s_countdown_deadline_us = 0;
uint32_t s_silence_samples = 0;
bool s_begun, s_final;
bool s_publication_pending = false;
bool s_destination_refresh_requested = false;
bool s_route_available = false;

// value: Host-order counter encoded in the protocol header.
// output: Four owned writable bytes.
void put32(uint32_t value, uint8_t *output)
{
    for (size_t i = 0; i < 4; ++i) output[i] = static_cast<uint8_t>(value >> (24 - i * 8));
}
// input: Four authenticated network-order bytes.
uint32_t get32(const uint8_t *input)
{
    return uint32_t(input[0]) << 24 | uint32_t(input[1]) << 16 |
           uint32_t(input[2]) << 8 | uint32_t(input[3]);
}
// phase: Confirmed capture/transport transition.
// error: Original failing operation, or ESP_OK for an actual successful transition.
// failure: Owner of a terminal failure when it is known.
// Exception: Returns a real publication failure rather than admitting invisible capture.
esp_err_t publish(LUNASHELL::VoiceInputPhase phase, esp_err_t error = ESP_OK,
                  LUNASHELL::VoiceInputFailure failure = LUNASHELL::VoiceInputFailure::None)
{
    if (!LUNASHELL::voice_input_phase_active(phase)) {
        LUNASHELL::voice_reply::finish(true);
        s_observation.reply_playing = false;
    }
    s_observation.phase = phase;
    if (phase != LUNASHELL::VoiceInputPhase::StartCountdown &&
        phase != LUNASHELL::VoiceInputPhase::SendCountdown) {
        s_observation.countdown_seconds = 0;
    }
    s_observation.error = error;
    s_observation.failure = failure;
    s_observation.changed_at_us = esp_timer_get_time();
    const esp_err_t result = LUNASHELL::DeviceSnapshotService::instance().reportVoiceInput(s_observation);
    s_publication_pending = result != ESP_OK;
    if (result != ESP_OK) ESP_LOGE(kTag, "Canonical voice input publication failed (%s)", esp_err_to_name(result));
    if (error != ESP_OK) ESP_LOGE(kTag, "Voice input operation failed (%s)", esp_err_to_name(error));
    if (result != ESP_OK) {
        s_observation.phase = s_observation.end_sent ? LUNASHELL::VoiceInputPhase::Unconfirmed : LUNASHELL::VoiceInputPhase::Failed;
        s_observation.countdown_seconds = 0;
        s_observation.error = result;
        s_observation.failure = LUNASHELL::VoiceInputFailure::None;
    }
    return error != ESP_OK ? error : result;
}
// No parameters: called only while the component mutex owns the utterance state.
bool active()
{
    return LUNASHELL::voice_input_phase_active(s_observation.phase);
}
// phase: StartCountdown or SendCountdown, both still locally cancellable before END.
// now_us: Actual owner transition time; subsequent updates never extend this deadline.
// Exception: Returns the original canonical publication error.
esp_err_t start_countdown_locked(LUNASHELL::VoiceInputPhase phase, int64_t now_us)
{
    s_countdown_deadline_us = now_us + kCountdownUs;
    s_observation.countdown_seconds = 3;
    return publish(phase);
}
// now_us: Actual start of capture after the countdown and a confirmed PC acknowledgement.
// Exception: Returns the original microphone or publication failure.
esp_err_t begin_listening_locked(int64_t now_us)
{
    using Phase = LUNASHELL::VoiceInputPhase;
    LUNASHELL::VoiceSnapshot voice{};
    const esp_err_t read_error = LUNASHELL::DeviceSnapshotService::instance().readVoiceObservation(voice);
    if (read_error != ESP_OK || !voice.data_valid || voice.data_stale || voice.last_error != ESP_OK ||
        voice.state != LUNASHELL::VoiceState::Listening) {
        const esp_err_t error = read_error != ESP_OK ? read_error :
            voice.last_error != ESP_OK ? voice.last_error : ESP_ERR_INVALID_STATE;
        ESP_LOGE(kTag, "Recording start rejected: AFE state=%u (%s)", unsigned(voice.state), esp_err_to_name(error));
        return publish(Phase::Failed, error, LUNASHELL::VoiceInputFailure::Microphone);
    }
    s_observation.capturing_started_at_us = now_us;
    return publish(Phase::Listening);
}

// now_us: Actual monotonic service time after the transport deadline check.
// connected: The paired PC still has a current authenticated connection.
// Exception: Returns the original canonical publication or microphone failure.
esp_err_t advance_countdown_locked(int64_t now_us, bool connected)
{
    using Phase = LUNASHELL::VoiceInputPhase;
    const auto phase = s_observation.phase;
    if (phase == Phase::AwaitingPc) {
        return s_begun && connected ? begin_listening_locked(now_us) : ESP_OK;
    }
    if (phase != Phase::StartCountdown && phase != Phase::SendCountdown) return ESP_OK;
    if (s_countdown_deadline_us <= 0) return publish(Phase::Failed, ESP_ERR_INVALID_STATE);
    if (now_us >= s_countdown_deadline_us) {
        s_countdown_deadline_us = 0;
        if (phase == Phase::StartCountdown) {
            return s_begun && connected ? begin_listening_locked(now_us) : publish(Phase::AwaitingPc);
        }
        return publish(Phase::Sending);
    }
    const auto seconds = static_cast<uint8_t>((s_countdown_deadline_us - now_us + 999999) / 1000000);
    if (seconds != s_observation.countdown_seconds) {
        s_observation.countdown_seconds = seconds;
        return publish(phase);
    }
    return ESP_OK;
}
// error: Original socket errno. Keep the same bound socket through transient LAN failures.
bool retryable_socket_error(int error)
{
    return error == EAGAIN || error == EWOULDBLOCK || error == ENOBUFS || error == ENETDOWN ||
        error == ENETUNREACH || error == EHOSTUNREACH || error == ECONNRESET || error == ECONNREFUSED;
}

// error: Actual transport failure; END transmission makes delivery potentially irreversible.
// Exception: Returns the original transport or canonical publication error.
esp_err_t transportFailure(esp_err_t error)
{
    return publish(s_observation.end_sent ? LUNASHELL::VoiceInputPhase::Unconfirmed : LUNASHELL::VoiceInputPhase::Failed,
        error, LUNASHELL::VoiceInputFailure::Transport);
}
// link_key: Existing paired credential; never exposed to consumers or logs.
// presence_nonce: Fresh READY nonce; START must prove this exact current discovery event.
// Exception: Returns original PSA-derived error without a fabricated session key.
esp_err_t derive(const uint8_t *link_key, const char *presence_nonce)
{
    char text[80] = "cody-audio-v1|";
    constexpr char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < 16; ++i) {
        text[14 + i * 2] = hex[s_session[i] >> 4];
        text[15 + i * 2] = hex[s_session[i] & 15];
    }
    text[46] = '|';
    std::memcpy(text + 47, presence_nonce, 32);
    for (size_t i = 0; i < 16; ++i) {
        const char pair[3] = {presence_nonce[i * 2], presence_nonce[i * 2 + 1], 0};
        s_presence[i] = static_cast<uint8_t>(std::strtoul(pair, nullptr, 16));
    }
    // The domain is 14 bytes including its trailing separator.
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attributes, PSA_KEY_TYPE_HMAC);
    psa_set_key_bits(&attributes, 256);
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_set_key_algorithm(&attributes, PSA_ALG_HMAC(PSA_ALG_SHA_256));
    mbedtls_svc_key_id_t key = MBEDTLS_SVC_KEY_ID_INIT;
    psa_status_t status = psa_import_key(&attributes, link_key, 32, &key);
    const bool imported = status == PSA_SUCCESS;
    psa_reset_key_attributes(&attributes);
    size_t length = 0;
    if (status == PSA_SUCCESS) status = psa_mac_compute(key, PSA_ALG_HMAC(PSA_ALG_SHA_256),
        reinterpret_cast<const uint8_t *>(text), 79, s_key, sizeof(s_key), &length);
    const psa_status_t cleanup = imported ? psa_destroy_key(key) : PSA_SUCCESS;
    if (status != PSA_SUCCESS || cleanup != PSA_SUCCESS || length != sizeof(s_key)) {
        ESP_LOGE(kTag, "Audio key derivation failed: PSA=%ld cleanup=%ld", long(status), long(cleanup));
        return ESP_FAIL;
    }
    return ESP_OK;
}
// encrypt: Selects data encryption versus authenticated reply decryption.
// domain: Independent CTL1 domain for encrypted controls, otherwise DAT1/ACK1.
// packet: Immutable authenticated protocol header followed by input/ciphertext.
// input_size: Actual plaintext/ciphertext bytes including tag only when decrypting.
// output: Component-owned result buffer.
// output_capacity: Exact available bytes.
// output_size: Actual successfully produced bytes.
// Exception: Returns logged PSA crypto failure without accepting plaintext.
esp_err_t crypt(bool encrypt, const uint8_t *packet, size_t input_size,
                uint8_t *output, size_t output_capacity, size_t &output_size, const char *domain = nullptr)
{
    uint8_t nonce[12]{};
    std::memcpy(nonce, domain ? domain : (encrypt ? "DAT1" : "ACK1"), 4);
    std::memcpy(nonce + 8, packet + 42, 4);
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attributes, PSA_KEY_TYPE_AES);
    psa_set_key_bits(&attributes, 256);
    psa_set_key_usage_flags(&attributes, encrypt ? PSA_KEY_USAGE_ENCRYPT : PSA_KEY_USAGE_DECRYPT);
    psa_set_key_algorithm(&attributes, PSA_ALG_GCM);
    mbedtls_svc_key_id_t key = MBEDTLS_SVC_KEY_ID_INIT;
    psa_status_t status = psa_import_key(&attributes, s_key, sizeof(s_key), &key);
    const bool imported = status == PSA_SUCCESS;
    psa_reset_key_attributes(&attributes);
    if (status == PSA_SUCCESS) {
        status = encrypt ? psa_aead_encrypt(key, PSA_ALG_GCM, nonce, sizeof(nonce), packet, kHeader,
            packet + kHeader, input_size, output, output_capacity, &output_size)
            : psa_aead_decrypt(key, PSA_ALG_GCM, nonce, sizeof(nonce), packet, kHeader,
            packet + kHeader, input_size, output, output_capacity, &output_size);
    }
    const psa_status_t cleanup = imported ? psa_destroy_key(key) : PSA_SUCCESS;
    if (status != PSA_SUCCESS || cleanup != PSA_SUCCESS) {
        ESP_LOGE(kTag, "Audio %s failed: PSA=%ld cleanup=%ld", encrypt ? "encryption" : "authentication", long(status), long(cleanup));
        return ESP_FAIL;
    }
    return ESP_OK;
}
// destination: Canonical digest and caption from the same authenticated activity sample.
// Exception: Returns the original publication error when freezing the destination.
esp_err_t freeze_destination_locked(const LUNASHELL::VoiceInputDestinationObservation &destination)
{
    // The activity decoder has already validated the 64-digit hex identity and printable ASCII title.
    for (size_t index = 0; index < sizeof(s_destination_digest); ++index) {
        const char pair[3] = {destination.chat_id[index * 2], destination.chat_id[index * 2 + 1], '\0'};
        s_destination_digest[index] = static_cast<uint8_t>(std::strtoul(pair, nullptr, 16));
    }
    std::memcpy(s_observation.destination_title, destination.title, sizeof(destination.title));
    return publish(LUNASHELL::VoiceInputPhase::Preparing);
}

// device_id: Paired identity already validated by CCP.
// flags: Start=1, PCM=2, end=3 or explicit cancel=4.
// Exception: Returns original crypto error, preserving queue contents until ACK.
esp_err_t prepare(const char *device_id, uint8_t flags)
{
    std::memcpy(s_packet, "CYA1", 4);
    for (size_t i = 0; i < 6; ++i) {
        const char pair[3] = {device_id[i * 2], device_id[i * 2 + 1], 0};
        s_packet[4 + i] = static_cast<uint8_t>(std::strtoul(pair, nullptr, 16));
    }
    std::memcpy(s_packet + 10, s_session, 16);
    std::memcpy(s_packet + 26, s_presence, 16);
    put32(s_sequence, s_packet + 42);
    s_packet[46] = flags;
    s_inflight_samples = flags == 2 ? std::min(kChunk, s_count - s_reserved) : 0;
    const bool named_mode = s_observation.mode != LUNASHELL::VoiceInputMode::Dictation;
    const size_t bytes = flags == 1 ? sizeof(s_destination_digest) + static_cast<size_t>(named_mode) : s_inflight_samples * 2;
    if (flags == 1) {
        if (named_mode) s_packet[kHeader] = static_cast<uint8_t>(s_observation.mode);
        std::memcpy(s_packet + kHeader + static_cast<size_t>(named_mode), s_destination_digest, sizeof(s_destination_digest));
    }
    s_packet[47] = static_cast<uint8_t>(bytes >> 8);
    s_packet[48] = static_cast<uint8_t>(bytes);
    for (size_t i = 0; i < s_inflight_samples; ++i) {
        const uint16_t value = static_cast<uint16_t>(s_ring[(s_read + s_reserved + i) % kSamples]);
        s_packet[kHeader + i * 2] = static_cast<uint8_t>(value);
        s_packet[kHeader + i * 2 + 1] = static_cast<uint8_t>(value >> 8);
    }
    // PSA does not promise overlapping input/output; ciphertext has its own owned scratch.
    size_t encrypted = 0;
    const esp_err_t error = crypt(true, s_packet, bytes, s_reply, sizeof(s_reply), encrypted);
    if (error != ESP_OK) return error;
    std::memcpy(s_packet + kHeader, s_reply, encrypted);
    s_packet_size = kHeader + encrypted;
    s_sent_at = 0;
    return ESP_OK;
}

// No parameters: only Ask and Live negotiate a speaker stream.
bool has_reply()
{
    return s_observation.mode == LUNASHELL::VoiceInputMode::Ask || s_observation.mode == LUNASHELL::VoiceInputMode::Live;
}

// playing: The remote response has an active local playback owner.
// Exception: Returns any canonical snapshot publication failure.
esp_err_t set_reply_playing(bool playing)
{
    if (s_observation.reply_playing == playing) return ESP_OK;
    s_observation.reply_playing = playing;
    return publish(s_observation.phase);
}

// received: Actual authenticated-peer datagram length.
// now: Monotonic receive time. No arrival alone extends an acknowledgement deadline.
// Exception: Authenticated semantic/codec failures terminate the current voice session.
esp_err_t receive_control(size_t received, int64_t now)
{
    if (!s_control.pending || received < kHeader + 5 + 16 || received > sizeof(s_reply) ||
        s_reply[46] != s_control.pending || std::memcmp(s_reply, "CYA2", 4) ||
        std::memcmp(s_reply + 4, s_packet + 4, 38) || get32(s_reply + 42) <= s_control.acknowledged)
        return ESP_OK;
    const size_t bytes = (size_t(s_reply[47]) << 8) | s_reply[48];
    if (received != kHeader + bytes + 16) return ESP_OK;
    size_t decoded = 0;
    if (crypt(false, s_reply, received - kHeader, s_plain, sizeof(s_plain), decoded) != ESP_OK ||
        decoded != bytes || get32(s_plain) != s_control.sequence) return ESP_OK;
    const uint8_t kind = s_plain[4], flag = s_control.pending;
    if ((flag == 6 && kind != 0) || (kind != 1 && bytes != 5) || kind > 5) return ESP_ERR_INVALID_RESPONSE;
    if (kind == 1 && (bytes <= 5 || (bytes - 5) % 2 != 0 || (bytes - 5) / 2 > kChunk))
        return ESP_ERR_INVALID_RESPONSE;
    s_control.acknowledged = get32(s_reply + 42);
    s_control.pending = 0;
    s_last_ack_at = now;
    if (flag == 6) {
        s_control.interrupt = false;
        s_control.speech_frames = 0;
        return set_reply_playing(false);
    }
    switch (kind) {
    case 0: s_control.poll_after = now + 30000; break;
    case 1: {
        if (!s_control.interrupt) {
            const auto error = LUNASHELL::voice_reply::enqueue(s_plain + 5, (bytes - 5) / 2);
            if (error != ESP_OK) return error;
            const auto publication = set_reply_playing(true);
            if (publication != ESP_OK) return publication;
        }
        ++s_control.block;
        break;
    }
    case 2:
        if (!s_observation.end_sent) return ESP_ERR_INVALID_RESPONSE;
        s_control.final = true;
        LUNASHELL::voice_reply::finish(false);
        break;
    case 3: return ESP_FAIL;
    case 4:
        LUNASHELL::voice_reply::finish(true);
        s_control.barrier = true;
        break;
    case 5:
        if (s_observation.mode != LUNASHELL::VoiceInputMode::Live) return ESP_ERR_INVALID_RESPONSE;
        ++s_control.block;
        LUNASHELL::voice_reply::finish(false);
        s_control.barrier = true;
        break;
    }
    return ESP_OK;
}

// now: Monotonic control-service time. DAT1 and CTL1 have separate sequential nonce spaces.
// Exception: Reports only original crypto, socket, playback or canonical state failures.
esp_err_t tick_control(int64_t now)
{
    using namespace LUNASHELL;
    if (!has_reply() || !s_begun || s_observation.phase == VoiceInputPhase::Cancelling) return ESP_OK;
    if (s_observation.mode == VoiceInputMode::Ask && !s_final) return ESP_OK;
    const auto player = voice_reply::status();
    if (player.error != ESP_OK) return player.error;
    if (s_control.final) {
        if (!player.active) return publish(VoiceInputPhase::Delivered);
        return ESP_OK;
    }
    if (s_control.barrier && !player.active) {
        s_control.barrier = false;
        s_control.speech_frames = 0;
        const auto publication = set_reply_playing(false);
        if (publication != ESP_OK) return publication;
    }
    if (!s_control.pending) {
        if (s_control.barrier || (s_control.interrupt ? player.active : (!player.writable || now < s_control.poll_after)))
            return ESP_OK;
        uint8_t *packet = s_control.packet;
        // The same session identity as START; controls cannot create sessions.
        std::memcpy(packet, s_packet, 42);
        if (++s_control.sequence == 0) return ESP_ERR_INVALID_SIZE;
        put32(s_control.sequence, packet + 42);
        packet[46] = s_control.interrupt ? 6 : 5;
        packet[47] = 0;
        packet[48] = 4;
        put32(s_control.interrupt ? player.retired_frames : s_control.block, packet + kHeader);
        size_t encrypted = 0;
        const auto error = crypt(true, packet, 4, s_reply, sizeof(s_reply), encrypted, "CTL1");
        if (error != ESP_OK || encrypted != 20) return error == ESP_OK ? ESP_ERR_INVALID_SIZE : error;
        std::memcpy(packet + kHeader, s_reply, encrypted);
        s_control.pending = packet[46];
        s_control.sent_at = 0;
    }
    if (s_control.sent_at && now - s_control.sent_at < 100000) return ESP_OK;
    const auto sent = sendto(s_socket, s_control.packet, sizeof(s_control.packet), 0,
        reinterpret_cast<const sockaddr *>(&s_peer), sizeof(s_peer));
    if (sent != int(sizeof(s_control.packet)) && !(sent < 0 && retryable_socket_error(errno))) return ESP_FAIL;
    s_control.sent_at = now;
    return ESP_OK;
}
}

// available: Retained route admission from the display owner, including across standby.
bool LUNASHELL::setVoiceInputRouteAvailable(bool available)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    s_route_available = available;
    return active();
}

// trigger: Explicit event identity; all triggers enter the same capture owner.
// mode: Product destination frozen for the entire recording.
// started: Optional output confirming this request published a Preparing session.
// Exception: Returns original errors. An intentionally suppressed request is ESP_OK with started=false.
esp_err_t LUNASHELL::requestVoiceInput(VoiceInputTrigger trigger, bool *started, VoiceInputMode mode)
{
    if (started != nullptr) {
        *started = false;
    }
    std::lock_guard<std::mutex> guard(s_mutex);
    if (trigger != VoiceInputTrigger::WakeWord && trigger != VoiceInputTrigger::DoubleTap &&
        trigger != VoiceInputTrigger::StandbyWake && trigger != VoiceInputTrigger::DeviceButton) {
        ESP_LOGE(kTag, "Voice input rejected unknown trigger=%u (%s)", unsigned(trigger), esp_err_to_name(ESP_ERR_INVALID_ARG));
        return ESP_ERR_INVALID_ARG;
    }
    if (mode != VoiceInputMode::Dictation && mode != VoiceInputMode::WorkNote &&
        mode != VoiceInputMode::Ask && mode != VoiceInputMode::Live) return ESP_ERR_INVALID_ARG;
    if (!s_route_available) return ESP_OK;
    VoiceInputAdmissionObservation admission{};
    auto &snapshots = DeviceSnapshotService::instance();
    const esp_err_t admission_error = snapshots.readVoiceInputAdmissionObservation(admission);
    if (admission_error != ESP_OK) {
        ESP_LOGE(kTag, "Voice admission observation failed (%s)", esp_err_to_name(admission_error));
        return admission_error;
    }
    if (!admission.dictation_valid || admission.dictation_error != ESP_OK) {
        const esp_err_t error = admission.dictation_error != ESP_OK
            ? admission.dictation_error : ESP_ERR_INVALID_STATE;
        ESP_LOGE(kTag, "Dictation preference unavailable (%s)", esp_err_to_name(error));
        return error;
    }
    const bool manual = trigger == VoiceInputTrigger::DoubleTap || trigger == VoiceInputTrigger::DeviceButton;
    if (!admission.dictation_enabled || (manual && !admission.lan_ready)) {
        return ESP_OK;
    }
    VoiceSnapshot voice{};
    const esp_err_t read_error = snapshots.readVoiceObservation(voice);
    // A completed standby wake can precede the AFE's first resumed publication.
    // Preparing admits no PCM; the countdown boundary requires a fresh Listening sample.
    const bool resumed_pause = trigger == VoiceInputTrigger::StandbyWake && voice.state == VoiceState::Paused &&
        voice.last_error == ESP_OK;
    const bool microphone_ready = voice.data_valid && !voice.data_stale && voice.last_error == ESP_OK &&
        voice.state == VoiceState::Listening;
    if (read_error != ESP_OK || (!microphone_ready && !resumed_pause) || active()) {
        const esp_err_t error = read_error != ESP_OK ? read_error :
            voice.last_error != ESP_OK ? voice.last_error : ESP_ERR_INVALID_STATE;
        ESP_LOGE(kTag, "Voice input request rejected: trigger=%u AFE=%u active=%u (%s)",
            unsigned(trigger), unsigned(voice.state), unsigned(active()), esp_err_to_name(error));
        return error;
    }
    if (mode == VoiceInputMode::Ask || mode == VoiceInputMode::Live) {
        const auto player = voice_reply::reset();
        if (player != ESP_OK) return player;
    }
    s_control = {};
    s_observation = {};
    s_destination_refresh_requested = false;
    s_observation.mode = mode;
    s_observation.trigger = trigger;
    if (mode == VoiceInputMode::WorkNote) {
        std::memset(s_destination_digest, 0, sizeof(s_destination_digest));
        std::strcpy(s_observation.destination_title, "Work notes on PC");
    }
    s_observation.started_at_us = esp_timer_get_time();
    if (s_ring == nullptr) s_ring = static_cast<int16_t *>(heap_caps_malloc(kSamples * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (s_ring == nullptr) {
        publish(VoiceInputPhase::Failed, ESP_ERR_NO_MEM);
        return ESP_ERR_NO_MEM;
    }
    s_read = s_write = s_count = s_inflight_samples = 0;
    s_sequence = s_ack_counter = 0;
    s_packet_size = 0;
    s_window_read = s_window_count = s_reserved = 0;
    s_begun = s_final = false;
    s_silence_samples = 0;
    s_countdown_deadline_us = 0;
    s_last_ack_at = s_observation.started_at_us;
    esp_fill_random(s_session, sizeof(s_session));
    const esp_err_t publication_error = publish(VoiceInputPhase::Preparing);
    if (publication_error != ESP_OK) return publication_error;
    if (started != nullptr) {
        *started = true;
    }
    LUNASHELL_power_manager_note_activity();
    return ESP_OK;
}
// expected_started_at_us: Session identity from the retired Preparing frame showing the destination.
// accepted: Receives true after that same Preparing session is published as a countdown.
// Exception: Stale/terminal intents are no-ops; original publication errors are returned.
esp_err_t LUNASHELL::beginVoiceInputCountdown(int64_t expected_started_at_us, bool &accepted)
{
    accepted = false;
    std::lock_guard<std::mutex> guard(s_mutex);
    if (expected_started_at_us <= 0 || expected_started_at_us != s_observation.started_at_us ||
        s_observation.phase != VoiceInputPhase::Preparing || s_observation.destination_title[0] == '\0') return ESP_OK;
    const int64_t now = esp_timer_get_time();
    s_last_ack_at = now;
    const esp_err_t error = s_observation.mode == VoiceInputMode::Dictation
        ? start_countdown_locked(VoiceInputPhase::StartCountdown, now) : publish(VoiceInputPhase::AwaitingPc);
    accepted = error == ESP_OK;
    return error;
}
// samples: Real enhanced mono PCM; never a diagnostic or synthetic stream.
// count: Successfully acquired samples, bounded by the AFE result.
// speech: Canonical inference VAD state for this block.
// error: Original acquisition failure.
void LUNASHELL::feedVoiceInput(const int16_t *samples, size_t count, bool speech, esp_err_t error)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (s_observation.phase != VoiceInputPhase::Listening) return;
    const bool live = s_observation.mode == VoiceInputMode::Live;
    const uint32_t limit = live ? 5 * kUtteranceSamples : kUtteranceSamples;
    size_t admitted = std::min<size_t>(count, limit - s_observation.captured_samples);
    const bool note = s_observation.mode == VoiceInputMode::WorkNote;
    if (!live && !note && !speech) {
        // The admitted quiet prefix stops exactly at five acquired seconds,
        // even when the AFE block straddles that boundary. No samples are invented.
        admitted = std::min<size_t>(admitted, kSilenceSamples - s_silence_samples);
    }
    if (error != ESP_OK || samples == nullptr || count == 0) {
        publish(VoiceInputPhase::Failed, error != ESP_OK ? error : ESP_ERR_INVALID_SIZE,
            VoiceInputFailure::Microphone);
        return;
    }
    if (admitted > kSamples - s_count) {
        ESP_LOGE(kTag, "Audio input buffer is full before acknowledgement (%s)", esp_err_to_name(ESP_ERR_INVALID_SIZE));
        publish(VoiceInputPhase::Failed, ESP_ERR_INVALID_SIZE, VoiceInputFailure::Transport);
        return;
    }
    const int64_t now = esp_timer_get_time();
    if (speech) {
        s_silence_samples = 0;
    } else {
        // Count only successfully acquired 16 kHz non-speech PCM. A stalled
        // producer or scheduling gap must never manufacture silent audio.
        s_silence_samples += static_cast<uint32_t>(admitted);
    }
    // Preserve only the acquired prefix admitted by the one-minute utterance bound.
    for (size_t i = 0; i < admitted; ++i) {
        s_ring[s_write] = samples[i];
        s_write = (s_write + 1) % kSamples;
    }
    if (live && s_observation.reply_playing && !s_control.interrupt && !s_control.barrier) {
        // Three consecutive 20-ms equivalent AFE speech blocks reject transient echo/cues.
        s_control.speech_frames = speech ? s_control.speech_frames + static_cast<uint32_t>(admitted) : 0;
        if (s_control.speech_frames >= 960) {
            s_control.interrupt = true;
            voice_reply::finish(true);
        }
    }
    s_count += admitted;
    s_observation.captured_samples += static_cast<uint32_t>(admitted);
    LUNASHELL_power_manager_note_activity();
    if ((!live && !note && s_silence_samples >= kSilenceSamples) ||
        now - s_observation.capturing_started_at_us >= int64_t(limit) * 1000000 / 16000 ||
        s_observation.captured_samples == limit) {
        // Initial silence is valid acquired audio too. Missing blocks cannot manufacture it.
        if (note) publish(VoiceInputPhase::ReviewNote);
        else if (s_observation.mode == VoiceInputMode::Dictation) start_countdown_locked(VoiceInputPhase::SendCountdown, now);
        else publish(VoiceInputPhase::Sending);
    }
}
// session: Identity of the fully retired Live screen.
// Exception: A stale touch is ignored. The CCP worker awaits real DMA retirement before sending STOP.
esp_err_t LUNASHELL::interruptVoiceReply(int64_t session)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (session != s_observation.started_at_us || s_observation.mode != VoiceInputMode::Live ||
        !s_observation.reply_playing || !active()) return ESP_OK;
    s_control.interrupt = true;
    voice_reply::finish(true);
    return ESP_OK;
}

// No parameters: caller holds s_mutex and has admitted a pre-END cancellation.
// Exception: Returns the original canonical publication error.
static esp_err_t cancel_voice_input_locked()
{
    using LUNASHELL::VoiceInputPhase;
    s_count = s_silence_samples = 0;
    LUNASHELL::voice_reply::finish(true);
    s_countdown_deadline_us = 0;
    if (!s_begun) {
        // No END can have left before START acknowledgement; the PC expires partial state.
        return publish(VoiceInputPhase::Cancelled);
    } else {
        // Retire the old ciphertext and use a new sequence/nonce for explicit CANCEL.
        ++s_sequence;
        s_packet_size = 0;
        s_window_count = s_reserved = 0;
        return publish(VoiceInputPhase::Cancelling);
    }
}
// No parameters: legacy owner cancellation cannot revoke an already transmitted END.
// Exception: Returns invalid state for a terminal/post-END session or the real publication error.
esp_err_t LUNASHELL::cancelVoiceInput()
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (s_observation.end_sent || !voice_input_phase_cancellable(s_observation.phase)) {
        ESP_LOGE(kTag, "Voice cancellation rejected (%s)", esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    return cancel_voice_input_locked();
}
// expected_started_at_us: Original identity from the displayed canonical recording.
// accepted: Receives false for a late/inapplicable gesture, true after successful publication.
// Exception: Returns actual publication failure; a late gesture is an explicit no-op.
esp_err_t LUNASHELL::finishVoiceInput(int64_t expected_started_at_us, bool &accepted)
{
    accepted = false;
    std::lock_guard<std::mutex> guard(s_mutex);
    if (expected_started_at_us <= 0 || expected_started_at_us != s_observation.started_at_us ||
        (s_observation.phase != VoiceInputPhase::Listening && s_observation.phase != VoiceInputPhase::ReviewNote) ||
        s_observation.captured_samples == 0) {
        return ESP_OK;
    }
    const esp_err_t error = s_observation.mode == VoiceInputMode::Dictation
        ? start_countdown_locked(VoiceInputPhase::SendCountdown, esp_timer_get_time()) : publish(VoiceInputPhase::Sending);
    accepted = error == ESP_OK;
    return error;
}
// expected_started_at_us: Original identity from the displayed canonical recording.
// accepted: Receives protocol/local cancellation admission, never remote delivery proof.
// Exception: Returns actual publication failure; stale or post-END gestures are no-ops.
esp_err_t LUNASHELL::cancelVoiceInput(int64_t expected_started_at_us, bool &accepted)
{
    accepted = false;
    std::lock_guard<std::mutex> guard(s_mutex);
    if (expected_started_at_us <= 0 || expected_started_at_us != s_observation.started_at_us ||
        s_observation.end_sent || !voice_input_phase_cancellable(s_observation.phase)) {
        return ESP_OK;
    }
    const esp_err_t error = cancel_voice_input_locked();
    accepted = error == ESP_OK;
    return error;
}
// No parameters: an explicit microphone pause must not be undone by transport activity.
// Exception: Returns the original canonical publication failure.
esp_err_t LUNASHELL::pauseVoiceInput()
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (!active()) {
        return ESP_OK;
    }
    s_count = 0;
    s_countdown_deadline_us = 0;
    s_packet_size = 0;
    s_window_count = s_reserved = 0;
    // A transmitted END can already have reached native input; a local pause cannot revoke it.
    return publish(s_observation.end_sent ? VoiceInputPhase::Unconfirmed : VoiceInputPhase::Cancelled);
}

// link_key: Freshly retained paired credential, borrowed by the CCP worker.
// device_id: Stable paired device identity.
// peer_ip: Authenticated current PC endpoint.
// presence_nonce: Real current CCP discovery nonce, retained for this utterance.
// connected: Real CCP liveness, not saved pairing alone.
// refresh_destination: Receives a one-time request to advance the ordinary CCP discovery poll.
bool LUNASHELL::tickVoiceInputTransport(const uint8_t *link_key, const char *device_id,
                                       const char *peer_ip, const char *presence_nonce,
                                       bool connected, bool &refresh_destination)
{
    refresh_destination = false;
    std::lock_guard<std::mutex> guard(s_mutex);
    if (s_publication_pending) {
        // Retry only the retained failed observation, with its original timestamp/error.
        const esp_err_t error = LUNASHELL::DeviceSnapshotService::instance().reportVoiceInput(s_observation);
        s_publication_pending = error != ESP_OK;
        if (error != ESP_OK) ESP_LOGE(kTag, "Failed voice observation publication retry (%s)", esp_err_to_name(error));
    }
    if (!active()) return false;
    const int64_t now = esp_timer_get_time();
    LUNASHELL_power_manager_note_activity();
    if (s_observation.phase == VoiceInputPhase::Preparing) {
        const bool destination_known = s_observation.destination_title[0] != '\0';
        if (now - s_observation.started_at_us >= kPrepareTimeoutUs) {
            publish(VoiceInputPhase::Failed, ESP_ERR_TIMEOUT,
                destination_known ? VoiceInputFailure::None : VoiceInputFailure::Destination);
        } else if (!destination_known && connected) {
            VoiceInputDestinationObservation destination{};
            const auto error = DeviceSnapshotService::instance().readVoiceInputDestination(
                s_observation.started_at_us, destination);
            if (error == ESP_OK) {
                freeze_destination_locked(destination);
            } else if (error == ESP_ERR_NOT_FINISHED) {
                refresh_destination = !s_destination_refresh_requested;
                s_destination_refresh_requested = true;
            } else {
                publish(VoiceInputPhase::Failed, error, VoiceInputFailure::Destination);
            }
        }
        return false;
    }
    const int64_t timeout = s_observation.mode == VoiceInputMode::Live ? 330000000 :
        (s_observation.mode == VoiceInputMode::Dictation ? voice_poll::kSessionTimeoutUs : 180000000);
    if (now - s_observation.started_at_us > timeout) {
        transportFailure(ESP_ERR_TIMEOUT);
        return false;
    }
    if (now - s_last_ack_at > voice_poll::kAckTimeoutUs) {
        transportFailure(ESP_ERR_TIMEOUT);
        return false;
    }
    // Verify the frozen destination before a recovered link can open the microphone.
    if (connected && (s_begun || s_packet_size != 0)) {
        in_addr current_address{};
        if (std::memcmp(s_retained_link_key, link_key, sizeof(s_retained_link_key)) != 0 ||
            inet_pton(AF_INET, peer_ip, &current_address) != 1 || current_address.s_addr != s_peer.sin_addr.s_addr) {
            ESP_LOGE(kTag, "Audio resume rejected: authenticated peer changed");
            transportFailure(ESP_ERR_INVALID_STATE);
            return false;
        }
    }
    if (advance_countdown_locked(now, connected) != ESP_OK) return false;
    if (s_observation.phase == VoiceInputPhase::StartCountdown && s_begun) return false;
    // Keep the same recording and retry from the authenticated prefix after a temporary LAN gap.
    if (!connected) {
        return voice_poll::disconnected_needs_fast_poll(now, s_observation.started_at_us, s_last_ack_at);
    }
    if (s_socket < 0) {
        s_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s_socket < 0) {
            ESP_LOGE(kTag, "Audio socket creation failed: errno=%d", errno);
            transportFailure(ESP_FAIL);
            return false;
        }
        const int flags = fcntl(s_socket, F_GETFL, 0);
        if (flags < 0 || fcntl(s_socket, F_SETFL, flags | O_NONBLOCK) < 0) {
            ESP_LOGE(kTag, "Audio socket flags failed: errno=%d", errno);
            if (close(s_socket) != 0) {
                ESP_LOGE(kTag, "Audio socket cleanup failed: errno=%d", errno);
            }
            s_socket = -1;
            transportFailure(ESP_FAIL);
            return false;
        }
    }
    if (!s_begun && s_packet_size == 0) {
        // A new FIND retires its previous nonce before READY is confirmed.
        if (presence_nonce[0] == '\0') return true;
        s_peer = {};
        s_peer.sin_family = AF_INET;
        s_peer.sin_port = htons(42119);
        if (inet_pton(AF_INET, peer_ip, &s_peer.sin_addr) != 1) {
            transportFailure(ESP_ERR_INVALID_ARG);
            return false;
        }
        const esp_err_t key_error = derive(link_key, presence_nonce);
        if (key_error != ESP_OK) {
            transportFailure(key_error);
            return false;
        }
        std::memcpy(s_retained_link_key, link_key, sizeof(s_retained_link_key));
        const esp_err_t error = prepare(device_id, 1);
        if (error != ESP_OK) { transportFailure(error); return false; }
    }
    sockaddr_in source{};
    socklen_t source_size = sizeof(source);
    const int received = recvfrom(s_socket, s_reply, sizeof(s_reply), MSG_DONTWAIT,
        reinterpret_cast<sockaddr *>(&source), &source_size);
    if (received >= 0 && (source.sin_addr.s_addr != s_peer.sin_addr.s_addr || source.sin_port != s_peer.sin_port)) {
        ESP_LOGE(kTag, "Audio reply rejected: unexpected endpoint");
    } else if (received >= int(kHeader + 5 + 16) && has_reply() && (s_reply[46] == 5 || s_reply[46] == 6)) {
        const auto control_error = receive_control(static_cast<size_t>(received), now);
        if (control_error != ESP_OK) { transportFailure(control_error); return false; }
    } else if (received == int(kHeader + 5 + 16) && s_reply[46] == 0 && s_reply[47] == 0 && s_reply[48] == 5 &&
        std::memcmp(s_reply, "CYA2", 4) == 0 &&
        std::memcmp(s_reply + 4, s_packet + 4, 38) == 0 && get32(s_reply + 42) > s_ack_counter) {
        size_t decoded = 0;
        const esp_err_t error = crypt(false, s_reply, size_t(received) - kHeader, s_plain, sizeof(s_plain), decoded);
        const uint32_t acknowledged = decoded == 5 ? get32(s_plain) : 0;
        const bool control_ack = s_packet_size != 0 && acknowledged == s_sequence;
        const bool data_ack = s_window_count != 0 && acknowledged >= s_window[s_window_read].sequence &&
            acknowledged < s_sequence;
        const bool note_hold_ack = s_observation.phase == VoiceInputPhase::ReviewNote && s_window_count == 0 &&
            s_sequence != 0 && acknowledged == s_sequence - 1;
        if (error == ESP_OK && decoded == 5 && (control_ack || data_ack || note_hold_ack)) {
            s_ack_counter = get32(s_reply + 42);
            s_last_ack_at = now;
            const uint8_t status = s_plain[4];
            if (status < 1 || status > kDestinationRejected) {
                ESP_LOGE(kTag, "Audio acknowledgement status rejected: %u", unsigned(status));
                transportFailure(ESP_ERR_INVALID_RESPONSE);
                return false;
            }
            if (status == 6) {
                publish(VoiceInputPhase::Unconfirmed, ESP_ERR_INVALID_RESPONSE);
                return false;
            }
            if (status == kDestinationRejected) {
                publish(VoiceInputPhase::Failed, ESP_ERR_INVALID_STATE, VoiceInputFailure::Destination);
                return false;
            }
            if (status == 5) {
                if (s_observation.phase != VoiceInputPhase::Cancelling) {
                    // The authenticated PC rejected the transfer. Its more
                    // specific native-admission cause remains in the PC log.
                    ESP_LOGE(kTag, "Audio transfer rejected by PC: phase=%u (%s)",
                        unsigned(s_observation.phase), esp_err_to_name(ESP_ERR_NOT_ALLOWED));
                    publish(VoiceInputPhase::Failed, ESP_ERR_NOT_ALLOWED, VoiceInputFailure::PcRejected);
                } else {
                    publish(VoiceInputPhase::Cancelled);
                }
                return false;
            }
            if (!s_begun && control_ack && status != 1) {
                transportFailure(ESP_ERR_INVALID_RESPONSE);
                return false;
            }
            if (status == 4 && !has_reply()) { publish(VoiceInputPhase::Delivered); return false; }
            if (status == 3 || status == 4) {
                s_final = true;
                if (s_observation.phase != VoiceInputPhase::Received) publish(VoiceInputPhase::Received);
            } else if (data_ack) {
                // A cumulative authenticated ACK retires only the contiguous owned prefix.
                while (s_window_count != 0 && s_window[s_window_read].sequence <= acknowledged) {
                    const size_t samples = s_window[s_window_read].samples;
                    s_read = (s_read + samples) % kSamples;
                    s_count -= samples;
                    s_reserved -= samples;
                    s_observation.acknowledged_samples += static_cast<uint32_t>(samples);
                    s_window_read = (s_window_read + 1) % kWindow;
                    --s_window_count;
                }
            } else if (!s_final && control_ack) {
                s_begun = true;
                ++s_sequence;
                s_packet_size = 0;
            }
        }
    } else if (received < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
        const int receive_error = errno;
        if (!retryable_socket_error(receive_error)) {
            ESP_LOGE(kTag, "Audio receive failed: errno=%d", receive_error);
            transportFailure(ESP_FAIL);
            return false;
        }
        // Retain ciphertext and deadlines. A fresh ACK will confirm recovery.
    }
    const auto control_error = tick_control(now);
    if (control_error != ESP_OK) { transportFailure(control_error); return false; }
    if (!active()) return false;
    while (s_begun && !s_final && s_window_count < kWindow && s_count > s_reserved &&
        (s_observation.phase == VoiceInputPhase::Listening || s_observation.phase == VoiceInputPhase::SendCountdown ||
         s_observation.phase == VoiceInputPhase::ReviewNote || s_observation.phase == VoiceInputPhase::Sending)) {
        const esp_err_t error = prepare(device_id, 2);
        if (error != ESP_OK) { transportFailure(error); return false; }
        auto &pending = s_window[(s_window_read + s_window_count) % kWindow];
        std::memcpy(pending.bytes, s_packet, s_packet_size);
        pending.size = s_packet_size;
        pending.samples = s_inflight_samples;
        pending.sequence = s_sequence++;
        pending.sent_at = 0;
        s_reserved += pending.samples;
        ++s_window_count;
        s_packet_size = 0;
    }
    if (s_packet_size == 0 && s_window_count == 0 && s_begun && (s_observation.phase == VoiceInputPhase::Sending ||
        s_observation.phase == VoiceInputPhase::Cancelling)) {
        const esp_err_t error = prepare(device_id, s_observation.phase == VoiceInputPhase::Cancelling ? 4 : 3);
        if (error != ESP_OK) { transportFailure(error); return false; }
    }
    for (size_t offset = 0; offset < s_window_count; ++offset) {
        auto &pending = s_window[(s_window_read + offset) % kWindow];
        if (pending.sent_at != 0 && now - pending.sent_at < 100000) continue;
        const int sent = sendto(s_socket, pending.bytes, pending.size, 0,
            reinterpret_cast<const sockaddr *>(&s_peer), sizeof(s_peer));
        if (sent != int(pending.size)) {
            const int send_error = errno;
            ESP_LOGE(kTag, "Audio window send failed: errno=%d", send_error);
            if (sent < 0 && retryable_socket_error(send_error)) {
                pending.sent_at = now;
                break;
            }
            transportFailure(ESP_FAIL);
            return false;
        }
        pending.sent_at = now;
    }
    if (s_observation.phase == VoiceInputPhase::ReviewNote && s_window_count == 0 && s_count == 0 &&
        s_packet_size == 0 && now - s_last_ack_at >= 2000000) {
        // A repeated final PCM datagram renews the PC lease. Its original ciphertext and
        // sequence cannot extend the authenticated audio prefix or submit the note.
        auto &last = s_window[(s_window_read + kWindow - 1) % kWindow];
        if (last.size && last.sequence + 1 == s_sequence && now - last.sent_at >= 500000) {
            const auto sent = sendto(s_socket, last.bytes, last.size, 0,
                reinterpret_cast<const sockaddr *>(&s_peer), sizeof(s_peer));
            if (sent != int(last.size) && !(sent < 0 && retryable_socket_error(errno))) {
                transportFailure(ESP_FAIL);
                return false;
            }
            last.sent_at = now;
        }
    }
    if (s_packet_size != 0 && (s_sent_at == 0 || now - s_sent_at >= 100000)) {
        const int sent = sendto(s_socket, s_packet, s_packet_size, 0,
            reinterpret_cast<const sockaddr *>(&s_peer), sizeof(s_peer));
        if (sent != int(s_packet_size)) {
            const int send_error = errno;
            ESP_LOGE(kTag, "Audio send failed: errno=%d", send_error);
            if (sent < 0 && retryable_socket_error(send_error)) {
                s_sent_at = now;
                return true;
            }
            transportFailure(ESP_FAIL);
            return false;
        }
        s_sent_at = now;
        if (s_packet[46] == 3 && !s_observation.end_sent) {
            s_observation.end_sent = true;
            if (publish(VoiceInputPhase::Sending) != ESP_OK) return false;
        }
    }
    return active();
}
