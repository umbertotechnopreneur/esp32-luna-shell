// The AFE owns microphone PCM. The paired CCP worker authenticates upload and reply controls.
#include "LUNASHELL_voice_input.hpp"
#include "LUNASHELL_voice_reply.hpp"
#include "LUNASHELL_voice_downlink.hpp"
#include "esp_attr.h"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_platform.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#ifdef CODY_HOST_SIMULATOR
#include "CODY_host_voice_port.hpp"
#else
#include "esp_random.h"
#include "psa/crypto.h"
#include "LUNASHELL_voice_udp.hpp"
#endif
#include <cerrno>
#include <cstdlib>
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
// Each independent reply stays below the LAN MTU and is ordered by its authenticated ordinal.
uint8_t s_reply[kPacket + 7]{};
uint8_t s_plain[7 + kChunk * 2]{};
EXT_RAM_BSS_ATTR LUNASHELL::voice_downlink::Window s_downlink;
struct ReplyControl {
    uint8_t packet[kHeader + 4 + 16]{};
    uint32_t sequence = 0, block = 0;
    int64_t sent_at = 0, started_at = 0, poll_after = 0;
    uint32_t speech_frames = 0, interrupt_sample = 0;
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
    int64_t sent_at = 0, first_sent_at = 0;
};
constexpr size_t kWindow = 4;
PendingAudioPacket s_window[kWindow]{};
static_assert(sizeof(s_window) <= 4352, "Audio ciphertext window is component-owned, never task stack storage");
size_t s_window_read, s_window_count, s_reserved;
uint32_t s_sequence, s_ack_counter;
size_t s_packet_size;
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
// The component mutex serializes publication with both PCM producers and transport consumers.
// Exception: Returns a real publication failure rather than admitting invisible capture.
esp_err_t publish(LUNASHELL::VoiceInputPhase phase, esp_err_t error = ESP_OK,
                  LUNASHELL::VoiceInputFailure failure = LUNASHELL::VoiceInputFailure::None)
{
    if (!LUNASHELL::voice_input_phase_active(phase)) {
        if (s_observation.mode != LUNASHELL::VoiceInputMode::Dictation) LUNASHELL::voice_reply::release();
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
        if (s_observation.mode != LUNASHELL::VoiceInputMode::Dictation) LUNASHELL::voice_reply::release();
        s_observation.reply_playing = false;
        s_observation.phase = s_observation.end_sent ? LUNASHELL::VoiceInputPhase::Unconfirmed : LUNASHELL::VoiceInputPhase::Failed;
        s_observation.countdown_seconds = 0;
        s_observation.error = result;
        s_observation.failure = LUNASHELL::VoiceInputFailure::None;
    }
    if (!LUNASHELL::voice_input_phase_active(s_observation.phase) && s_ring != nullptr) {
        heap_caps_free(s_ring);
        s_ring = nullptr;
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
#ifdef CODY_HOST_SIMULATOR
    return voice_port::key_for(link_key, reinterpret_cast<const uint8_t *>(text), 79, s_key);
#else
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
#endif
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
#ifdef CODY_HOST_SIMULATOR
    return voice_port::aead(encrypt, s_key, nonce, packet, kHeader, input_size, output, output_capacity, output_size);
#else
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
#endif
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
        if (named_mode) s_packet[kHeader + bytes - 1] = 1; // Version 1 grants a four-packet reply window.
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

// received: Bytes actually received from the retained peer.
// now: Monotonic arrival time. Stale replies never complete a newer window.
// Exception: Returns an authenticated formatting failure; unauthenticated packets are ignored.
esp_err_t receive_control(size_t received, int64_t now)
{
    using namespace LUNASHELL::voice_downlink;
    if (s_observation.phase == LUNASHELL::VoiceInputPhase::Cancelling ||
        !s_control.pending || received < kHeader + 7 + 16 || received > sizeof(s_reply) ||
        s_reply[46] != s_control.pending || std::memcmp(s_reply, "CYA2", 4) ||
        std::memcmp(s_reply + 4, s_packet + 4, 38)) return ESP_OK;
    const size_t bytes = (size_t(s_reply[47]) << 8) | s_reply[48];
    if (received != kHeader + bytes + 16) return ESP_OK;
    size_t decoded = 0;
    if (crypt(false, s_reply, received - kHeader, s_plain, sizeof(s_plain), decoded) != ESP_OK ||
        decoded != bytes || get32(s_plain) != s_control.sequence) return ESP_OK;
    const auto kind = static_cast<Kind>(s_plain[4]);
    if (s_control.pending == 6) {
        if (kind != Kind::Pending || s_plain[5] || s_plain[6] != 1 || bytes != 11) return ESP_ERR_INVALID_RESPONSE;
        // The host may have processed or missed our superseded pull. Its cursor disambiguates the two.
        s_control.block = get32(s_plain + 7);
        s_control.pending = 0;
        s_control.interrupt = false;
        s_control.barrier = true;
        s_control.speech_frames = 0;
        s_last_ack_at = now;
        return set_reply_playing(false);
    }
    if (!s_downlink.accept(s_plain[5], s_plain[6], kind, s_plain + 7, bytes - 7)) return ESP_ERR_INVALID_RESPONSE;
    s_last_ack_at = now;
    return ESP_OK;
}

// now: Monotonic time for polling an empty provider queue.
// finishing_live: The user has stopped Live and no further PCM may enter the speaker.
// Exception: Preserves local playback, status and authenticated protocol errors.
esp_err_t deliver_window(int64_t now, bool finishing_live)
{
    using namespace LUNASHELL;
    using voice_downlink::Kind;
    while (s_downlink.read < s_downlink.count) {
        const auto &slot = s_downlink.blocks[s_downlink.read];
        switch (slot.kind) {
        case Kind::Pcm:
            if (!finishing_live) {
                const auto error = voice_reply::enqueue(slot.pcm, slot.size / 2);
                if (error == ESP_ERR_NOT_FINISHED) return ESP_OK; // The caller checks the sticky player status.
                if (error != ESP_OK) return publish(VoiceInputPhase::Failed, error, VoiceInputFailure::Playback);
                const auto published = set_reply_playing(true);
                if (published != ESP_OK) return published;
            }
            ++s_control.block;
            break;
        case Kind::Pending: s_control.poll_after = now + 30000; break;
        case Kind::Eof:
            if (!s_observation.end_sent) return ESP_ERR_INVALID_RESPONSE;
            s_control.final = true;
            if (!finishing_live) voice_reply::finish(false);
            break;
        case Kind::Failed:
            // The authenticated host confirmed a terminal error while producing the reply.
            return publish(VoiceInputPhase::Failed, ESP_FAIL, VoiceInputFailure::PcReply);
        case Kind::Reset:
        case Kind::SegmentEnd:
            if (slot.kind == Kind::SegmentEnd) {
                if (s_observation.mode != VoiceInputMode::Live) return ESP_ERR_INVALID_RESPONSE;
                ++s_control.block;
            }
            if (!finishing_live) {
                voice_reply::finish(slot.kind == Kind::Reset);
                s_control.barrier = true;
            }
            break;
        }
        ++s_downlink.read;
    }
    s_control.pending = 0;
    return ESP_OK;
}

// now: Monotonic control-service time, independent of microphone ACK progress.
// Exception: Returns original transport, publication or playback error.
esp_err_t tick_control(int64_t now)
{
    using namespace LUNASHELL;
    if (!has_reply() || !s_begun || s_observation.phase == VoiceInputPhase::Cancelling) return ESP_OK;
    if (s_observation.mode == VoiceInputMode::Ask && !s_final) return ESP_OK;
    const bool finishing_live = s_observation.mode == VoiceInputMode::Live &&
        (s_observation.phase == VoiceInputPhase::Sending || s_observation.phase == VoiceInputPhase::Received);
    if (finishing_live) s_control.interrupt = false;
    if (s_control.interrupt && s_control.pending == 5) s_control.pending = 0;
    if (s_control.pending == 5 && s_downlink.complete()) {
        const auto error = deliver_window(now, finishing_live);
        if (error != ESP_OK) return error;
    }
    // A full queue and a retired mixer can both return ESP_ERR_NOT_FINISHED on enqueue.
    // Read status after admission so an asynchronous driver failure wins over backpressure or EOF.
    const auto player = voice_reply::status();
    if (player.error != ESP_OK) return publish(VoiceInputPhase::Failed, player.error, VoiceInputFailure::Playback);
    if (s_control.pending == 5 && s_downlink.complete()) return ESP_OK;
    if (s_control.final) {
        if (!player.active) return publish(VoiceInputPhase::Delivered);
        return ESP_OK;
    }
    if (s_control.barrier && (!player.active || finishing_live)) {
        s_control.barrier = false;
        s_control.speech_frames = 0;
        const auto publication = set_reply_playing(false);
        if (publication != ESP_OK) return publication;
    }
    if (!s_control.pending) {
        if (!s_control.interrupt && (s_control.barrier || now < s_control.poll_after)) return ESP_OK;
        uint8_t *packet = s_control.packet;
        std::memcpy(packet, s_packet, 42);
        if (++s_control.sequence == 0) return ESP_ERR_INVALID_SIZE;
        put32(s_control.sequence, packet + 42);
        packet[46] = s_control.interrupt ? 6 : 5;
        packet[47] = 0;
        packet[48] = 4;
        put32(s_control.interrupt ? s_control.interrupt_sample : s_control.block, packet + kHeader);
        size_t encrypted = 0;
        const auto error = crypt(true, packet, 4, s_reply, sizeof(s_reply), encrypted, "CTL1");
        if (error != ESP_OK || encrypted != 20) return error == ESP_OK ? ESP_ERR_INVALID_SIZE : error;
        std::memcpy(packet + kHeader, s_reply, encrypted);
        s_downlink.reset();
        s_control.pending = packet[46];
        s_control.sent_at = 0;
        s_control.started_at = now;
    }
    if (now - s_control.started_at >= voice_poll::kAckTimeoutUs) return ESP_ERR_TIMEOUT;
    if (s_control.sent_at && now - s_control.sent_at < voice_downlink::kRetryUs) return ESP_OK;
    const auto sent = voice_port::send(s_control.packet, sizeof(s_control.packet));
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
#ifdef CODY_HOST_SIMULATOR
    if (!voice_port::open() || mode == VoiceInputMode::Dictation) return ESP_ERR_NOT_SUPPORTED;
#endif
    const bool conversation = mode == VoiceInputMode::Ask || mode == VoiceInputMode::Live;
    if (mode != VoiceInputMode::Dictation && !conversation) return ESP_ERR_INVALID_ARG;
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
    if (conversation) {
        const auto player = voice_reply::reset();
        if (player != ESP_OK) return player;
    }
    s_control = {};
    s_observation = {};
    s_destination_refresh_requested = false;
    s_observation.mode = mode;
    s_observation.trigger = trigger;
    if (conversation) {
        // Both conversation modes use the paired PC independently of the followed Codex chat.
        std::memset(s_destination_digest, 0, sizeof(s_destination_digest));
        std::strcpy(s_observation.destination_title, "ChatGPT");
    }
    s_observation.started_at_us = esp_timer_get_time();
    s_ring = static_cast<int16_t *>(heap_caps_malloc(kSamples * sizeof(*s_ring), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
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
    const bool dictation = s_observation.mode == VoiceInputMode::Dictation;
    if (dictation && !speech) {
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
    } else if (dictation) {
        // Count only successfully acquired 16 kHz non-speech PCM. A stalled
        // producer or scheduling gap must never manufacture silent audio.
        s_silence_samples += static_cast<uint32_t>(admitted);
    }
    // Preserve only the acquired prefix, in at most two contiguous spans.
    if (admitted != 0) {
        const size_t first = std::min(admitted, kSamples - s_write);
        std::memcpy(s_ring + s_write, samples, first * sizeof(*samples));
        if (admitted > first) {
            std::memcpy(s_ring, samples + first, (admitted - first) * sizeof(*samples));
        }
        s_write = (s_write + admitted) % kSamples;
    }
    if (live && s_observation.reply_playing && !s_control.interrupt && !s_control.barrier) {
        // Three consecutive 20-ms equivalent AFE speech blocks reject transient echo/cues.
        s_control.speech_frames = speech ? s_control.speech_frames + static_cast<uint32_t>(admitted) : 0;
        if (s_control.speech_frames >= 960) {
            // The replacement session starts with the first captured VAD frame in this run.
            s_control.interrupt_sample = s_observation.captured_samples + static_cast<uint32_t>(admitted)
                - s_control.speech_frames;
            s_control.interrupt = true;
            voice_reply::finish(true);
        }
    }
    s_count += admitted;
    s_observation.captured_samples += static_cast<uint32_t>(admitted);
    LUNASHELL_power_manager_note_activity();
    if ((dictation && s_silence_samples >= kSilenceSamples) ||
        now - s_observation.capturing_started_at_us >= int64_t(limit) * 1000000 / 16000 ||
        s_observation.captured_samples == limit) {
        // Initial silence is valid acquired audio too. Missing blocks cannot manufacture it.
        if (dictation) start_countdown_locked(VoiceInputPhase::SendCountdown, now);
        else {
            if (live) {
                voice_reply::release();
                s_observation.reply_playing = false;
            }
            publish(VoiceInputPhase::Sending);
        }
    }
}
// session: Identity of the fully retired Live screen.
// Exception: A stale or duplicate touch leaves the retained microphone cutoff unchanged.
esp_err_t LUNASHELL::interruptVoiceReply(int64_t session)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (session != s_observation.started_at_us || s_observation.mode != VoiceInputMode::Live ||
        !s_observation.reply_playing || !active() || s_control.interrupt || s_control.barrier) return ESP_OK;
    // A tap can follow the start of speech. Retain up to 60 ms of real microphone input.
    const uint32_t captured = s_observation.captured_samples;
    s_control.interrupt_sample = captured - std::min(captured, uint32_t{960});
    s_control.interrupt = true;
    voice_reply::finish(true);
    return ESP_OK;
}

// No parameters: caller holds s_mutex and has admitted an explicit cancellation.
// Exception: Returns the original canonical publication error.
static esp_err_t cancel_voice_input_locked()
{
    using LUNASHELL::VoiceInputPhase;
    s_count = s_silence_samples = 0;
    if (s_observation.mode != LUNASHELL::VoiceInputMode::Dictation) LUNASHELL::voice_reply::release();
    s_observation.reply_playing = false;
    s_countdown_deadline_us = 0;
    if (!s_begun && (s_observation.mode == LUNASHELL::VoiceInputMode::Dictation || s_packet_size == 0)) {
        // A conversation with no prepared START has no retained PC endpoint or worker.
        return publish(VoiceInputPhase::Cancelled);
    }
    // A sealed START can already have reached the PC. Retain its endpoint and key
    // but retire its ciphertext, using a distinct sequence/nonce even before its ACK.
    ++s_sequence;
    s_final = false;
    s_packet_size = 0;
    s_window_count = s_reserved = 0;
    return publish(VoiceInputPhase::Cancelling);
}
// No parameters: legacy owner cancellation cannot revoke an already transmitted END.
// Exception: Returns invalid state for a terminal/post-END session or the real publication error.
esp_err_t LUNASHELL::cancelVoiceInput()
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (!voice_input_can_stop(s_observation)) {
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
        s_observation.phase != VoiceInputPhase::Listening ||
        s_observation.captured_samples == 0) {
        return ESP_OK;
    }
    if (s_observation.mode == VoiceInputMode::Live) {
        voice_reply::release();
        s_observation.reply_playing = false;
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
        !voice_input_can_stop(s_observation)) {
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
    if (!active() || s_observation.phase == VoiceInputPhase::Cancelling) return ESP_OK;
    if (s_observation.mode != VoiceInputMode::Dictation) return cancel_voice_input_locked();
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
    // Cancellation retains the original binding, including while replacing an unacknowledged START.
    const bool cancelling = s_observation.phase == VoiceInputPhase::Cancelling;
    if (connected && (s_begun || s_packet_size != 0 || cancelling)) {
        if (std::memcmp(s_retained_link_key, link_key, sizeof(s_retained_link_key)) != 0 ||
            !voice_port::matches(peer_ip)) {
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
    if (!voice_port::open()) {
        transportFailure(ESP_FAIL);
        return false;
    }
    if (!s_begun && !cancelling && s_packet_size == 0) {
        // A new FIND retires its previous nonce before READY is confirmed.
        if (presence_nonce[0] == '\0') return true;
        if (!voice_port::select_peer(peer_ip)) {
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
    // One microphone window and one playback window can arrive together. Bound work under the AFE lock.
    for (size_t datagram = 0; datagram < kWindow + LUNASHELL::voice_downlink::kWindow; ++datagram) {
        bool from_peer = false;
        const int received = voice_port::receive(s_reply, sizeof(s_reply), from_peer);
        if (received >= 0 && !from_peer) {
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
            if (error == ESP_OK && decoded == 5 && (control_ack || data_ack) &&
                (!cancelling || (control_ack && s_packet[46] == 4 && s_plain[4] == 5))) {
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
                    if (s_observation.phase != VoiceInputPhase::Received && publish(VoiceInputPhase::Received) != ESP_OK)
                        return false;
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
        } else if (received < 0) {
            const int receive_error = errno;
            if (receive_error == EAGAIN || receive_error == EWOULDBLOCK) break;
            if (!retryable_socket_error(receive_error)) {
                ESP_LOGE(kTag, "Audio receive failed: errno=%d", receive_error);
                transportFailure(ESP_FAIL);
                return false;
            }
            // Retain ciphertext and deadlines. A fresh ACK will confirm recovery.
            break;
        }
    }
    const auto control_error = tick_control(now);
    if (control_error != ESP_OK) {
        if (active()) transportFailure(control_error);
        return false;
    }
    if (!active()) return false;
    while (s_begun && !s_final && s_window_count < kWindow && s_count > s_reserved &&
        (s_observation.phase == VoiceInputPhase::Listening || s_observation.phase == VoiceInputPhase::SendCountdown ||
         s_observation.phase == VoiceInputPhase::Sending)) {
        const esp_err_t error = prepare(device_id, 2);
        if (error != ESP_OK) { transportFailure(error); return false; }
        auto &pending = s_window[(s_window_read + s_window_count) % kWindow];
        std::memcpy(pending.bytes, s_packet, s_packet_size);
        pending.size = s_packet_size;
        pending.samples = s_inflight_samples;
        pending.sequence = s_sequence++;
        pending.sent_at = pending.first_sent_at = 0;
        s_reserved += pending.samples;
        ++s_window_count;
        s_packet_size = 0;
    }
    if (s_packet_size == 0 && s_window_count == 0 &&
        (cancelling || (s_begun && s_observation.phase == VoiceInputPhase::Sending))) {
        const esp_err_t error = prepare(device_id, cancelling ? 4 : 3);
        if (error != ESP_OK) { transportFailure(error); return false; }
    }
    for (size_t offset = 0; offset < s_window_count; ++offset) {
        auto &pending = s_window[(s_window_read + offset) % kWindow];
        if (pending.first_sent_at && now - pending.first_sent_at >= voice_poll::kAckTimeoutUs) {
            transportFailure(ESP_ERR_TIMEOUT);
            return false;
        }
        if (pending.sent_at != 0 && now - pending.sent_at < 100000) continue;
        if (!pending.first_sent_at) pending.first_sent_at = now;
        const int sent = voice_port::send(pending.bytes, pending.size);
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
    if (s_packet_size != 0 && (s_sent_at == 0 || now - s_sent_at >= 100000)) {
        const int sent = voice_port::send(s_packet, s_packet_size);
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

#ifdef CODY_HOST_SIMULATOR
// No parameters. An explicitly disconnected synthetic session no longer owns the device output.
void cody_host_retire_voice_session()
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (active()) publish(LUNASHELL::VoiceInputPhase::Cancelled);
}
#endif
