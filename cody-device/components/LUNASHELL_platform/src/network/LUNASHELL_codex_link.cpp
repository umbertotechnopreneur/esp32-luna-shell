/* VBWR B
 *
 * Project: ESP32 Luna Shell
 * Repository: https://github.com/umbertotechnopreneur/esp32-luna-shell
 * Creator: Umberto Giacobbi | https://umbertogiacobbi.biz
 *
 * VibeWare: Human intent, AI execution, and plenty of tokens
 * Manifesto: https://umbertogiacobbi.biz/vibeware/manifesto
 *
 * Modified with AI: OpenAI Codex; added VibeWare branding on 2026-10-10.
 * Human guidance: Umberto Giacobbi; requested VibeWare branding.
 *
 * Copyright (c) 2026 Umberto Giacobbi
 *
 * VBWR E */

#include "LUNASHELL_platform.h"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_codex_debug.hpp"
#include "LUNASHELL_codex_name.hpp"
#include "LUNASHELL_codex_transaction.hpp"
#include "LUNASHELL_codex_state_status.hpp"
#include "LUNASHELL_codex_recovery.hpp"

#include "sdkconfig.h"

#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION && \
    CONFIG_LUNASHELL_BUILD_ENABLE_WIFI && CONFIG_LUNA_SHELL_CODY_ENABLE_CODEX

#include "LUNASHELL_codex_state_wire.hpp"
#include "LUNASHELL_codex_compact_chats.hpp"
#include "LUNASHELL_codex_state_saved.hpp"
#include "LUNASHELL_codex_recovery_saved.hpp"
#include "LUNASHELL_settings.hpp"
#include "LUNASHELL_codex_saved.hpp"
#include "LUNASHELL_snapshot_aging.hpp"
#include "LUNASHELL_task_affinity.hpp"

#include <cerrno>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <mutex>
#include <vector>

#include "esp_log.h"
#include "esp_attr.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"
#include "LUNASHELL_voice_input.hpp"
#include "psa/crypto.h"
#include "unistd.h"

namespace {

constexpr char kTag[] = "LUNASHELL_codex";
constexpr char kProtocol[] = "CCP1";
constexpr char kPairingSetting[] = "ccp_pairing";
constexpr char kPendingPairingSetting[] = "ccp_pending";
constexpr char kCodeAlphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
constexpr uint16_t kDevicePort = 42117;
constexpr uint16_t kPluginPort = 42118;
constexpr size_t kMaximumDatagramBytes = 512;
constexpr size_t kMaximumAccountDatagramBytes = 672;
constexpr size_t kMaximumAccountSubscriptionDatagramBytes = 800;
constexpr char kAccountPrefix[] = "CCP1|ACCOUNT|";
constexpr char kAccountSubscriptionPrefix[] = "CCP1|ACCOUNT2|";
constexpr char kVoucherPrefix[] = "CCP1|VOUCHERS|";
constexpr size_t kMaximumActivityDatagramBytes = 2048;
constexpr size_t kMaximumEventDatagramBytes = 4096;
constexpr uint32_t kPbkdf2Iterations = 50000;
constexpr int64_t kDerivationSliceUs = 10000;
constexpr int64_t kPairingWindowUs = 5LL * 60LL * 1000000LL;
constexpr int64_t kFindIntervalUs = 2LL * 1000000LL;
constexpr int64_t kReadyExpiryUs = 8LL * 1000000LL;
constexpr uint32_t kUnansweredFindReportCount = 4;
constexpr int64_t kActivationReplayUs = 10LL * 1000000LL;
constexpr uint32_t kWorkerPollMs = LUNASHELL::voice_poll::kIdleMs;
constexpr uint32_t kMaximumPacketsPerPass = 8;
constexpr int64_t kMaximumReceivePassUs = 5000;
constexpr uint32_t kGlobalIngressRate = 32;
constexpr uint32_t kGlobalIngressBurst = 64;
constexpr uint32_t kSourceIngressRate = 16;
constexpr uint32_t kSourceIngressBurst = 32;
constexpr uint32_t kIngressTokenUnit = 1000000;
constexpr int64_t kRejectionReportUs = 5LL * 1000000LL;
constexpr size_t kWorkerStackSize = 8192;
constexpr UBaseType_t kWorkerPriority = 1;
constexpr uint8_t kPersistedVersion = 1;
static_assert(sizeof(kCodeAlphabet) == 33, "CCP display alphabet must contain exactly 32 symbols");
using State = LUNASHELL::CodexLinkState;

enum class Command : uint8_t {
    None,
    StartPairing,
    StartDiscovery,
    Cancel,
    ForgetPairing,
};

struct PersistedLink {
    uint8_t version = kPersistedVersion;
    uint8_t reserved[3]{};
    uint8_t pc_id[16]{};
    uint8_t link_key[32]{};
    uint32_t crc32 = 0;
};

static_assert(sizeof(PersistedLink) == 56, "CCP persisted link must remain byte-stable");

std::mutex s_mutex;
StaticTask_t s_worker_control{};
// CCP does socket/crypto work; all persisted writes run on the internal settings executor.
EXT_RAM_BSS_ATTR StackType_t s_worker_stack[kWorkerStackSize]{};
static_assert(sizeof(s_worker_stack) == kWorkerStackSize,
    "The ESP-IDF Xtensa CCP task stack budget is 8192 bytes, not 8192 words");
TaskHandle_t s_worker = nullptr;
Command s_pending = Command::None;
bool s_network_ready_pending = false;
uint32_t s_network_ready_attempt_id = 0;
int s_socket = -1;
LUNASHELL::CodexLinkSnapshot s_link_snapshot{};
bool s_link_publication_pending = false;
int64_t s_link_publication_retry_at_us = 0;
PersistedLink s_persisted_link{};
bool s_link_present = false;
PersistedLink s_candidate_link{};
bool s_candidate_present = false;
esp_err_t s_storage_error = ESP_OK;
char s_pairing_code[7]{};
uint8_t s_pairing_salt[16]{};
uint8_t s_pairing_verifier[32]{};
uint32_t s_pairing_session_id = 0;
char s_pairing_pc_id[33]{};
char s_pairing_nonce[33]{};
char s_activation_session_id[9]{};
char s_activation_pc_id[33]{};
char s_activation_nonce[33]{};
int64_t s_activation_replay_until_us = 0;
uint8_t s_find_nonce[16]{};
bool s_find_profile = true;
char s_find_selected_request_id[33]{};
char s_manual_event_id[33]{};
char s_park_request_id[33]{};
char s_find_park_request_id[33]{};
int64_t s_next_find_at_us = 0;
int64_t s_last_ready_at_us = 0;
// Diagnostic count under s_mutex; a successful send only means the local socket accepted FIND.
uint32_t s_finds_since_ready = 0;
uint32_t s_find_retries_sent = 0, s_find_ready_after_retry = 0;
LUNASHELL::codex_presence::FindExchange s_find_exchange{};
struct FindRetryPacket {
    char wire[kMaximumDatagramBytes + 1]{};
    in_addr destination{};
    char station_ip[16]{};
    uint32_t attempt = 0;
    bool candidate = false;
};
EXT_RAM_BSS_ATTR FindRetryPacket s_find_retry{};
bool s_activity_received_for_nonce = false;
bool s_technical_received_for_nonce = false;
// A duplicate may be acknowledged only for the exact authenticated publication.
char s_published_activity_proof[65]{};
char s_published_technical_proof[65]{};
enum class WeeklyLimitExchange : uint8_t { Idle, Requested, Received };
enum class VoucherExchange : uint8_t { Idle, Requested, Received };
enum class AllowanceCapability : uint8_t { Legacy = 1, ExtendedDays = 2, Subscription = 3 };
WeeklyLimitExchange s_weekly_limit_exchange = WeeklyLimitExchange::Idle;
VoucherExchange s_voucher_exchange = VoucherExchange::Idle;
AllowanceCapability s_allowance_capability = AllowanceCapability::Subscription;
bool s_account_received_for_nonce = false;
char s_published_allowance_proof[65]{};
char s_published_account_proof[65]{};
char s_published_voucher_proof[65]{};
int64_t s_allowance_requested_at_us = 0;
int64_t s_vouchers_requested_at_us = 0;
LUNASHELL::CodexAccountSnapshot s_account_candidate{};
LUNASHELL::CodexVoucherSnapshot s_voucher_candidate{};
// Serialized network-owner projection; large metadata never enters nested task frames.
LUNASHELL::CodexTechnicalSnapshot s_technical_snapshot{};
// The single CCP worker reuses this projection for pairing, READY admission and
// maintenance. Public command admissions only enqueue work; references never escape.
LUNASHELL::ConnectivityObservation s_ready_connectivity{};
bool s_event_received_for_nonce = false;
bool s_find_speech_requested = false;
char s_reply_speech_ack_id[33]{};
uint16_t s_reply_speech_ack_segment = 0;
bool s_reply_speech_ack_valid = false;
char s_find_speech_ack[40] = "-";
bool s_inbox_requested = false;
uint8_t s_inbox_offset = 0;
uint8_t s_inbox_requested_offset = 0;
char s_inbox_dismiss[33] = "00000000000000000000000000000000";
LUNASHELL::CodexInboxSnapshot s_inbox_candidate{};
LUNASHELL::CodexInboxSnapshot s_inbox_observation{};
uint64_t s_app_sequence = 0;
char s_ready_nonce[33]{};
LUNASHELL::CodexEventSnapshot s_event_snapshot{};
LUNASHELL::CodexEventPayload s_event_candidate{};
EXT_RAM_BSS_ATTR LUNASHELL::CodexEncryptedReply s_event_encrypted_reply{};
EXT_RAM_BSS_ATTR LUNASHELL::CodexEncryptedPreview s_event_encrypted_preview{};
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
EXT_RAM_BSS_ATTR LUNASHELL::CodyOptionsObservation s_find_speech_options{};
#endif
// The same serialized CCP owner retains dismissal rollback outside nested task frames.
LUNASHELL::CodexEventSnapshot s_event_rollback{};

// No parameters: Caller holds s_mutex; references never escape the serialized CCP owner.
LUNASHELL::CodexTransactionView eventTransactionLocked()
{
    return {s_event_snapshot, s_event_snapshot.request_id, s_event_snapshot.state,
        s_event_snapshot.expires_at_us, s_event_snapshot.last_error, s_event_snapshot.selection_request_id};
}
char s_dismissed_event_id[33]{};
LUNASHELL::CodexEventState s_dismissed_event_state = LUNASHELL::CodexEventState::None;
bool s_event_publication_pending = false;
bool s_reply_pending = false;
int64_t s_next_reply_at_us = 0;
int64_t s_event_clock_us = 0;
char s_reply_nonce[33]{};
char s_clock_consumed_nonce[33]{};
char s_clock_consumed_id[33]{};
struct PcTimeExchange {
    bool queued = false;
    bool waiting = false;
    bool applying = false;
    bool manual = false;
    uint8_t transient_send_retries = 0;
    char nonce[33]{};
    char id[33]{};
    char address[16]{};
    uint32_t attempt = 0;
    int64_t issued_at_us = 0;
    int64_t deadline_us = 0;
    int64_t retry_at_us = 0;
};
PcTimeExchange s_pc_time{};
char s_name_consumed_nonce[33]{};
char s_name_consumed_id[33]{};
LUNASHELL::CodexNameExecutor s_name_executor = nullptr;
#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
struct DebugScreenMailbox {
    LUNASHELL::CodexDebugScreenRequest request{};
    char nonce[33]{};
    char mode[16]{};
    sockaddr_in source{};
    int64_t deadline_us = 0;
    bool pending = false;
    bool taken = false;
    bool complete = false;
    esp_err_t result = ESP_OK;
    uint8_t channel_count = 0;
    uint32_t pairing_attempt_id = 0;
};
DebugScreenMailbox s_debug_screen{};
char s_debug_consumed_nonce[33]{};
struct AnimationMailbox {
    LUNASHELL::CodexAnimationRequest request{};
    char nonce[33]{};
    char scene[32]{};
    char op[16]{};
    sockaddr_in source{};
    int64_t deadline_us = 0;
    uint32_t pairing_attempt_id = 0;
    esp_err_t result = ESP_OK;
    bool pending = false;
    bool taken = false;
    bool complete = false;
};
AnimationMailbox s_animation{};
char s_animation_consumed_nonce[33]{};
#endif
enum class MaintenanceCommand : uint8_t { Restart, FactoryReset };
MaintenanceCommand s_last_maintenance_command = MaintenanceCommand::Restart;
char s_reset_request_id[33]{};
// Only the CCP worker borrows packet/crypto scratch; UI calls submit identities only.
EXT_RAM_BSS_ATTR char s_receive_buffer[kMaximumEventDatagramBytes + 2]{};
EXT_RAM_BSS_ATTR char s_event_parse_buffer[kMaximumEventDatagramBytes + 1]{};
EXT_RAM_BSS_ATTR char s_event_proof_input[kMaximumEventDatagramBytes + 1]{};
EXT_RAM_BSS_ATTR char s_event_ack_packet[kMaximumDatagramBytes + 1]{};
// Fixed receive accounting belongs to the serialized CCP worker, never to a task frame.
struct IngressBucket {
    uint32_t credit = 0;
    int64_t updated_at_us = 0;
};
struct SourceIngressBucket {
    uint32_t address = 0;
    bool occupied = false;
    IngressBucket budget{};
};
IngressBucket s_global_ingress{kGlobalIngressBurst * kIngressTokenUnit, 0};
SourceIngressBucket s_source_ingress[16]{};
static_assert(sizeof(s_source_ingress) <= 512, "CCP source ingress accounting exceeds its static budget");
uint32_t s_suppressed_rejections = 0;
int64_t s_next_rejection_report_us = 0;

// operation: Static non-secret receive operation or rejection reason.
// error: Original rejection cause; incoming packet bytes and secrets are never logged.
void reportDatagramRejection(const char *operation, esp_err_t error)
{
    const int64_t now = esp_timer_get_time();
    if (now < s_next_rejection_report_us) {
        if (s_suppressed_rejections != UINT32_MAX) {
            ++s_suppressed_rejections;
        }
        return;
    }
    ESP_LOGW(kTag, "CCP %s rejected (%s); additional_rejections=%lu", operation,
        esp_err_to_name(error), static_cast<unsigned long>(s_suppressed_rejections));
    s_suppressed_rejections = 0;
    s_next_rejection_report_us = now + kRejectionReportUs;
}

// bucket: One worker-owned token budget.
// now_us: Local monotonic time, never packet metadata.
// rate: Sustained replenishment in packets per second.
// burst: Maximum accumulated packet credits.
bool consumeIngressToken(IngressBucket &bucket, int64_t now_us, uint32_t rate, uint32_t burst)
{
    const uint32_t capacity = burst * kIngressTokenUnit;
    const int64_t elapsed = std::max<int64_t>(0, now_us - bucket.updated_at_us);
    // Clamp before multiplying so long sleeps cannot overflow the fixed-point accumulator.
    const uint64_t replenished = static_cast<uint64_t>(std::min<int64_t>(elapsed, capacity)) * rate;
    bucket.credit = static_cast<uint32_t>(std::min<uint64_t>(capacity,
        static_cast<uint64_t>(bucket.credit) + replenished));
    bucket.updated_at_us = now_us;
    if (bucket.credit < kIngressTokenUnit) {
        return false;
    }
    bucket.credit -= kIngressTokenUnit;
    return true;
}

// source: Socket-observed IPv4 sender; claimed device/PC IDs never bypass ingress budgets.
bool admitDatagram(const sockaddr_in &source)
{
    const int64_t now = esp_timer_get_time();
    if (!consumeIngressToken(s_global_ingress, now, kGlobalIngressRate, kGlobalIngressBurst)) {
        return false;
    }
    SourceIngressBucket *selected = nullptr;
    SourceIngressBucket *oldest = &s_source_ingress[0];
    for (auto &entry : s_source_ingress) {
        if (entry.occupied && entry.address == source.sin_addr.s_addr) {
            selected = &entry;
            break;
        }
        if (!entry.occupied && selected == nullptr) {
            selected = &entry;
        }
        if (entry.budget.updated_at_us < oldest->budget.updated_at_us) {
            oldest = &entry;
        }
    }
    if (selected == nullptr) {
        selected = oldest;
    }
    if (!selected->occupied || selected->address != source.sin_addr.s_addr) {
        selected->address = source.sin_addr.s_addr;
        selected->occupied = true;
        selected->budget = {kSourceIngressBurst * kIngressTokenUnit, now};
    }
    return consumeIngressToken(selected->budget, now, kSourceIngressRate, kSourceIngressBurst);
}

// bytes: Secret or transient storage to erase with volatile writes.
// size: Exact byte count owned by the caller.
void wipe(void *bytes, size_t size)
{
    volatile uint8_t *cursor = static_cast<volatile uint8_t *>(bytes);
    while (size-- != 0) {
        *cursor++ = 0;
    }
}

// event: Exclusive worker candidate, retired snapshot or rollback scratch.
// Exception: None. The speaker opt-out path separately preserves current display excerpts.
void wipePrivateReply(LUNASHELL::CodexEventPayload &event)
{
    wipe(event.reply_speech, sizeof(event.reply_speech));
    event.reply_segment_index = 0;
    event.reply_segment_count = 0;
    if (event.has_reply_preview) {
        wipe(&event.private_preview, sizeof(event.private_preview));
        event.has_reply_preview = false;
    }
}

// record: Fixed persisted bytes excluding the CRC field itself.
uint32_t persistedLinkCrc32(const PersistedLink &record)
{
    const auto *bytes = reinterpret_cast<const uint8_t *>(&record);
    uint32_t crc = UINT32_MAX;
    for (size_t index = 0; index < offsetof(PersistedLink, crc32); ++index) {
        crc ^= bytes[index];
        for (uint8_t bit = 0; bit < 8U; ++bit) {
            const uint32_t mask = static_cast<uint32_t>(
                -static_cast<int32_t>(crc & 1U)
            );
            crc = (crc >> 1U) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

// bytes: Binary value to inspect without exposing it in logs.
// size: Exact byte count.
bool allZero(const uint8_t *bytes, size_t size)
{
    uint8_t combined = 0;
    for (size_t index = 0; index < size; ++index) {
        combined |= bytes[index];
    }
    return combined == 0;
}

// left: First fixed-length proof.
// right: Second fixed-length proof.
// size: Equal byte count for both values.
bool constantTimeEqual(const uint8_t *left, const uint8_t *right, size_t size)
{
    uint8_t difference = 0;
    for (size_t index = 0; index < size; ++index) {
        difference |= left[index] ^ right[index];
    }
    return difference == 0;
}

// bytes: Binary source value.
// size: Exact source length.
// output: Destination with room for two lowercase characters per byte and a terminator.
// output_size: Exact writable destination capacity.
// Exception: Returns ESP_ERR_INVALID_SIZE when the destination cannot hold the complete value.
esp_err_t encodeHex(
    const uint8_t *bytes,
    size_t size,
    char *output,
    size_t output_size
)
{
    static constexpr char digits[] = "0123456789abcdef";
    if (bytes == nullptr || output == nullptr || output_size < size * 2U + 1U) {
        return ESP_ERR_INVALID_SIZE;
    }
    for (size_t index = 0; index < size; ++index) {
        output[index * 2U] = digits[bytes[index] >> 4U];
        output[index * 2U + 1U] = digits[bytes[index] & 0x0FU];
    }
    output[size * 2U] = '\0';
    return ESP_OK;
}

// value: Lowercase hexadecimal input of one exact expected length.
// output: Binary destination.
// output_size: Exact expected binary size.
// Exception: Returns ESP_ERR_INVALID_ARG for uppercase, non-hex or wrong-length input.
esp_err_t decodeHex(const char *value, uint8_t *output, size_t output_size)
{
    if (value == nullptr || output == nullptr || std::strlen(value) != output_size * 2U) {
        return ESP_ERR_INVALID_ARG;
    }
    for (size_t index = 0; index < output_size; ++index) {
        uint8_t byte = 0;
        for (size_t digit_index = 0; digit_index < 2U; ++digit_index) {
            const char digit = value[index * 2U + digit_index];
            uint8_t nibble = 0;
            if (digit >= '0' && digit <= '9') {
                nibble = static_cast<uint8_t>(digit - '0');
            } else if (digit >= 'a' && digit <= 'f') {
                nibble = static_cast<uint8_t>(digit - 'a' + 10);
            } else {
                return ESP_ERR_INVALID_ARG;
            }
            byte = static_cast<uint8_t>((byte << 4U) | nibble);
        }
        output[index] = byte;
    }
    return ESP_OK;
}

// operation: Non-secret crypto operation name.
// status: Exact PSA failure code retained in the log.
esp_err_t logCryptoFailure(const char *operation, psa_status_t status)
{
    ESP_LOGE(kTag, "%s failed: PSA status %ld", operation, static_cast<long>(status));
    return ESP_FAIL;
}

// key: HMAC key retained only by the current operation owner.
// key_size: Exact key length.
// message: Canonical printable-ASCII proof input.
// output: Thirty-two byte SHA-256 HMAC destination.
// Exception: Returns the exact local setup failure and logs the PSA cause.
esp_err_t hmacSha256(
    const uint8_t *key,
    size_t key_size,
    const char *message,
    uint8_t output[32]
)
{
    if (key == nullptr || key_size == 0 || message == nullptr || output == nullptr) {
        return ESP_ERR_INVALID_ARG;
    }
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attributes, PSA_KEY_TYPE_HMAC);
    psa_set_key_bits(&attributes, key_size * 8U);
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_set_key_algorithm(&attributes, PSA_ALG_HMAC(PSA_ALG_SHA_256));
    mbedtls_svc_key_id_t key_id = MBEDTLS_SVC_KEY_ID_INIT;
    psa_status_t status = psa_import_key(&attributes, key, key_size, &key_id);
    psa_reset_key_attributes(&attributes);
    if (status != PSA_SUCCESS) {
        return logCryptoFailure("CCP HMAC key import", status);
    }
    size_t output_length = 0;
    status = psa_mac_compute(
        key_id,
        PSA_ALG_HMAC(PSA_ALG_SHA_256),
        reinterpret_cast<const uint8_t *>(message),
        std::strlen(message),
        output,
        32,
        &output_length
    );
    const psa_status_t destroy_status = psa_destroy_key(key_id);
    if (status != PSA_SUCCESS) {
        return logCryptoFailure("CCP HMAC", status);
    }
    if (destroy_status != PSA_SUCCESS) {
        return logCryptoFailure("CCP HMAC key destroy", destroy_status);
    }
    return output_length == 32 ? ESP_OK : ESP_ERR_INVALID_SIZE;
}

// code: Six-character display-only pairing code.
// salt: Sixteen-byte random salt for this attempt.
// verifier: Thirty-two byte derived verifier destination.
// Exception: Returns the PSA computation or key-cleanup failure without a verifier.
esp_err_t deriveVerifier(
    const char code[7],
    const uint8_t salt[16],
    uint8_t verifier[32]
)
{
    // PBKDF2's single SHA-256 output block: U1 = HMAC(code, salt || INT32_BE(1));
    // verifier = U1 xor ... xor U50000. PSA's monolithic KDF has no scheduling
    // hook, so sequence its official HMAC primitive with bounded idle admission.
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attributes, PSA_KEY_TYPE_HMAC);
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_set_key_algorithm(&attributes, PSA_ALG_HMAC(PSA_ALG_SHA_256));
    mbedtls_svc_key_id_t key_id = MBEDTLS_SVC_KEY_ID_INIT;
    psa_status_t status = psa_import_key(&attributes,
        reinterpret_cast<const uint8_t *>(code), 6, &key_id);
    psa_reset_key_attributes(&attributes);
    if (status != PSA_SUCCESS) {
        return logCryptoFailure("CCP PBKDF2 key import", status);
    }
    const int64_t derivation_started_us = esp_timer_get_time();
    ESP_LOGI(kTag, "CCP verifier HMAC key admitted; cooperative slices=%lld us",
        static_cast<long long>(kDerivationSliceUs));

    uint8_t salt_block[20]{};
    std::memcpy(salt_block, salt, 16);
    salt_block[19] = 1;
    uint8_t previous[32]{};
    uint8_t current[32]{};
    uint8_t accumulated[32]{};
    size_t output_size = 0;
    status = psa_mac_compute(key_id, PSA_ALG_HMAC(PSA_ALG_SHA_256),
        salt_block, sizeof(salt_block), previous, sizeof(previous), &output_size);
    esp_err_t error = ESP_OK;
    if (status == PSA_SUCCESS && output_size != sizeof(previous)) {
        error = ESP_ERR_INVALID_SIZE;
        ESP_LOGE(kTag, "CCP PBKDF2 initial HMAC length rejected: %u (%s)",
            static_cast<unsigned>(output_size), esp_err_to_name(error));
    }
    if (status == PSA_SUCCESS && error == ESP_OK) {
        std::memcpy(accumulated, previous, sizeof(accumulated));
        int64_t slice_started_us = esp_timer_get_time();
        for (uint32_t iteration = 1; iteration < kPbkdf2Iterations; ++iteration) {
            // Distinct input/output storage avoids depending on PSA alias support.
            status = psa_mac_compute(key_id, PSA_ALG_HMAC(PSA_ALG_SHA_256),
                previous, sizeof(previous), current, sizeof(current), &output_size);
            if (status != PSA_SUCCESS) {
                break;
            }
            if (output_size != sizeof(current)) {
                error = ESP_ERR_INVALID_SIZE;
                ESP_LOGE(kTag, "CCP PBKDF2 HMAC length rejected: %u (%s)",
                    static_cast<unsigned>(output_size), esp_err_to_name(error));
                break;
            }
            for (size_t index = 0; index < sizeof(accumulated); ++index) {
                accumulated[index] ^= current[index];
            }
            std::memcpy(previous, current, sizeof(previous));
            if ((iteration + 1U) % 5000U == 0) {
                ESP_LOGI(kTag, "CCP verifier progress: iterations=%lu/%lu elapsed_us=%lld",
                    static_cast<unsigned long>(iteration + 1U),
                    static_cast<unsigned long>(kPbkdf2Iterations),
                    static_cast<long long>(esp_timer_get_time() - derivation_started_us));
            }
            if (esp_timer_get_time() - slice_started_us >= kDerivationSliceUs) {
                // A real blocked tick admits IDLE0; taskYIELD alone would not.
                // No service/snapshot/PSA operation lock survives this boundary.
                vTaskDelay(1);
                slice_started_us = esp_timer_get_time();
            }
        }
    }
    if (status != PSA_SUCCESS) {
        error = logCryptoFailure("CCP PBKDF2 HMAC", status);
    }
    const psa_status_t destroy_status = psa_destroy_key(key_id);
    if (destroy_status != PSA_SUCCESS) {
        const esp_err_t cleanup_error = logCryptoFailure("CCP PBKDF2 key destroy", destroy_status);
        if (error == ESP_OK) {
            error = cleanup_error;
        }
    }
    if (error == ESP_OK) {
        std::memcpy(verifier, accumulated, sizeof(accumulated));
    }
    wipe(salt_block, sizeof(salt_block));
    wipe(previous, sizeof(previous));
    wipe(current, sizeof(current));
    wipe(accumulated, sizeof(accumulated));
    return error;
}

// No parameters: Synchronous owner publication under s_mutex; failed work remains queued.
// Exception: Returns the real publication error and records degraded owner state for retry.
esp_err_t publishLinkObservationLocked()
{
    const esp_err_t error = LUNASHELL::DeviceSnapshotService::instance().reportCodexLink(s_link_snapshot);
    s_link_publication_pending = error != ESP_OK;
    if (error != ESP_OK) {
        s_link_snapshot.last_error = error;
        s_link_snapshot.health = LUNASHELL::DeviceHealth::Degraded;
        s_link_publication_retry_at_us = esp_timer_get_time() + kFindIntervalUs;
    }
    return error;
}

// state: Confirmed service state or admitted pending command.
// error: Original operation error.
// Exception: An asynchronous projection failure remains logged, degraded and queued for the worker.
void publishLocked(State state, esp_err_t error)
{
    const int64_t now_us = esp_timer_get_time();
    s_link_snapshot.state = state;
    s_link_snapshot.last_error = error;
    s_link_snapshot.changed_at_us = now_us;
    s_link_snapshot.last_attempt_at_us = now_us;
    s_link_snapshot.command_pending = s_pending != Command::None;
    s_link_snapshot.pairing_window_active = state == State::StartingPairing || state == State::Pairing;
    s_link_snapshot.retained_link_present = s_link_present;
    s_link_snapshot.pending_pairing_present = s_candidate_present;
    s_link_snapshot.pairing_repair_required = s_storage_error != ESP_OK;
    s_link_snapshot.data_valid = true;
    s_link_snapshot.data_stale = false;
    s_link_snapshot.health = error == ESP_OK
        ? LUNASHELL::DeviceHealth::Ready
        : LUNASHELL::DeviceHealth::Degraded;
    if (state != State::Connected || s_pending != Command::None) {
        LUNASHELL::codex_presence::invalidate(s_link_snapshot.app_presence,
            error != ESP_OK ? error : ESP_ERR_INVALID_STATE);
    }
    if (state != State::Connected && state != State::Discovering) {
        s_finds_since_ready = 0;
        s_link_snapshot.activity.data_valid = false;
        s_link_snapshot.activity.data_stale = s_link_snapshot.activity.last_success_at_us > 0;
        s_link_snapshot.activity.last_error = error != ESP_OK ? error : ESP_ERR_INVALID_STATE;
        s_link_snapshot.activity.health = LUNASHELL::DeviceHealth::Degraded;
    }
    if (error == ESP_OK) {
        s_link_snapshot.last_success_at_us = now_us;
    }
    // Runtime projection is retryable; this owner retains the real error and
    // pending publication rather than treating the failed update as completion.
    publishLinkObservationLocked();
}

// No parameters: erases the current display code and ephemeral pairing secrets.
void clearPairingSecretsLocked()
{
    wipe(s_pairing_code, sizeof(s_pairing_code));
    wipe(s_pairing_salt, sizeof(s_pairing_salt));
    wipe(s_pairing_verifier, sizeof(s_pairing_verifier));
    wipe(s_pairing_pc_id, sizeof(s_pairing_pc_id));
    wipe(s_pairing_nonce, sizeof(s_pairing_nonce));
    s_pairing_session_id = 0;
    s_link_snapshot.deadline_at_us = 0;
    s_link_snapshot.pairing_window_active = false;
}

// No parameters: clears the short non-secret context used only to replay ACTIVE.
void clearActivationReplayLocked()
{
    wipe(s_activation_session_id, sizeof(s_activation_session_id));
    wipe(s_activation_pc_id, sizeof(s_activation_pc_id));
    wipe(s_activation_nonce, sizeof(s_activation_nonce));
    s_activation_replay_until_us = 0;
}

// observation: Canonical connectivity projection, never a live driver read.
bool wifiOnline(const LUNASHELL::ConnectivityObservation &observation)
{
    const auto &wifi = observation.radios.wifi;
    // The display/power transition is not network readiness. Retained radios
    // can carry authenticated traffic while the UI is suspending or waking.
    return wifi.data_valid && !wifi.data_stale && wifi.started &&
        wifi.health == LUNASHELL::DeviceHealth::Ready &&
        wifi.last_error == ESP_OK && wifi.connected && wifi.ip_acquired &&
        wifi.ip_address[0] != '\0' && wifi.mac_address[0] != '\0';
}

// mac_address: Canonical colon-separated station MAC.
// device_id: Twelve-character lowercase protocol identity destination.
// Exception: Returns ESP_ERR_INVALID_ARG for a malformed canonical value.
esp_err_t formatDeviceId(const char *mac_address, char device_id[13])
{
    if (mac_address == nullptr || std::strlen(mac_address) != 17) {
        return ESP_ERR_INVALID_ARG;
    }
    size_t output_index = 0;
    for (size_t index = 0; index < 17; ++index) {
        if (index == 2 || index == 5 || index == 8 || index == 11 || index == 14) {
            if (mac_address[index] != ':') {
                return ESP_ERR_INVALID_ARG;
            }
            continue;
        }
        char value = mac_address[index];
        if (value >= 'A' && value <= 'F') {
            value = static_cast<char>(value - 'A' + 'a');
        }
        if (!((value >= '0' && value <= '9') || (value >= 'a' && value <= 'f'))) {
            return ESP_ERR_INVALID_ARG;
        }
        device_id[output_index++] = value;
    }
    device_id[output_index] = '\0';
    return output_index == 12 ? ESP_OK : ESP_ERR_INVALID_SIZE;
}

// key: Active or candidate record owned by the CCP service.
// record: Receives validated bytes only; never exposed through a snapshot or log.
// present: Receives false only for a genuinely absent key.
// Exception: Returns corrupt, partial, inaccessible or unsupported storage unchanged.
esp_err_t readLinkRecord(const char *key, PersistedLink &record, bool &present)
{
    auto &settings = LUNASHELL::UserSettingsService::instance();
    std::vector<uint8_t> data;
    esp_err_t error = settings.getBlob(key, &data);
    if (error == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGI(kTag, "CCP record '%s' absent; no identity is invented", key);
        present = false;
        wipe(&record, sizeof(record));
        return ESP_OK;
    }
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "CCP record '%s' read failed (%s)", key, esp_err_to_name(error));
        wipe(data.data(), data.size());
        return error;
    }
    if (data.size() != sizeof(PersistedLink)) {
        ESP_LOGE(kTag, "CCP pairing record size %u is invalid; explicit repair required",
                 static_cast<unsigned>(data.size()));
        wipe(data.data(), data.size());
        return ESP_ERR_INVALID_SIZE;
    }
    std::memcpy(&record, data.data(), sizeof(record));
    wipe(data.data(), data.size());
    if (record.version != kPersistedVersion) {
        ESP_LOGE(kTag, "CCP pairing record version %u is unsupported; explicit repair required",
                 static_cast<unsigned>(record.version));
        wipe(&record, sizeof(record));
        return ESP_ERR_NOT_SUPPORTED;
    }
    const uint32_t expected_crc = persistedLinkCrc32(record);
    if (record.crc32 != expected_crc) {
        ESP_LOGE(kTag, "CCP pairing record CRC mismatch; explicit repair required");
        wipe(&record, sizeof(record));
        return ESP_ERR_INVALID_CRC;
    }
    if (!allZero(record.reserved, sizeof(record.reserved)) ||
        allZero(record.pc_id, sizeof(record.pc_id)) ||
        allZero(record.link_key, sizeof(record.link_key))) {
        ESP_LOGE(kTag, "CCP pairing record identity is invalid; explicit repair required");
        wipe(&record, sizeof(record));
        return ESP_ERR_INVALID_RESPONSE;
    }
    present = true;
    return ESP_OK;
}

// No parameters: restores active identity and any incomplete candidate separately.
// Exception: Storage failures require explicit repair, never implicit overwrite or reset.
esp_err_t loadPersistedLink()
{
    auto &settings = LUNASHELL::UserSettingsService::instance();
    esp_err_t error = settings.isInitialized() ? ESP_OK : settings.initialize();
    if (error == ESP_OK) {
        error = readLinkRecord(kPairingSetting, s_persisted_link, s_link_present);
    }
    if (error == ESP_OK) {
        error = readLinkRecord(kPendingPairingSetting, s_candidate_link, s_candidate_present);
    }
    if (error == ESP_OK && s_link_present) {
        error = encodeHex(s_persisted_link.pc_id, sizeof(s_persisted_link.pc_id),
                          s_link_snapshot.paired_pc_id, sizeof(s_link_snapshot.paired_pc_id));
    }
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "CCP retained-state load failed; explicit repair required (%s)", esp_err_to_name(error));
    } else {
        ESP_LOGI(kTag, "CCP records restored: retained=%u pending_confirmation=%u; codes remain closed",
                 s_link_present, s_candidate_present);
    }
    return error;
}

// key: Active or pending CCP record; never an unrelated user setting.
// record: Fully formed versioned record whose CRC is already assigned.
// Exception: Latches the original write/readback error until an explicit successful Forget.
esp_err_t persistLink(const char *key, const PersistedLink &record)
{
    esp_err_t error = LUNASHELL::UserSettingsService::instance().setBlob(key, &record, sizeof(record));
    PersistedLink readback{};
    bool present = false;
    if (error == ESP_OK) {
        error = readLinkRecord(key, readback, present);
    }
    if (error == ESP_OK && (!present || std::memcmp(&record, &readback, sizeof(record)) != 0)) {
        error = ESP_ERR_INVALID_RESPONSE;
    }
    wipe(&readback, sizeof(readback));
    if (error != ESP_OK) {
        // A failed commit/readback leaves disk ownership ambiguous even when RAM
        // still contains the previous record. Only explicit repair can retire it.
        s_storage_error = error;
        ESP_LOGE(kTag, "CCP record '%s' persistence failed (%s)", key, esp_err_to_name(error));
    }
    return error;
}

// key: One CCP or saved-telemetry record removed by confirmation, cancellation or explicit Forget.
// Exception: Latches erase/commit/readback failures; absence must be independently verified.
esp_err_t eraseLinkRecord(const char *key)
{
    auto &settings = LUNASHELL::UserSettingsService::instance();
    esp_err_t error = settings.isInitialized() ? ESP_OK : settings.initialize();
    if (error == ESP_OK) {
        error = settings.eraseKey(key);
    }
    if (error == ESP_OK || error == ESP_ERR_NVS_NOT_FOUND) {
        // NVS NOT_FOUND is accepted only after readback independently confirms absence.
        std::vector<uint8_t> remaining;
        const esp_err_t read_error = settings.getBlob(key, &remaining);
        wipe(remaining.data(), remaining.size());
        error = read_error == ESP_ERR_NVS_NOT_FOUND ? ESP_OK :
            read_error == ESP_OK ? ESP_ERR_INVALID_RESPONSE : read_error;
    }
    if (error != ESP_OK) {
        s_storage_error = error;
        ESP_LOGE(kTag, "CCP record '%s' explicit removal failed (%s)", key, esp_err_to_name(error));
    }
    return error;
}

// clear: True only when the retained pairing identity was replaced or forgotten.
// Exception: Returns the original snapshot publication failure; historical rows never become current.
esp_err_t invalidateInboxLocked(bool clear)
{
    LUNASHELL::compact_chats::invalidate();
    if (clear) {
        s_inbox_observation = {};
        s_inbox_candidate = {};
        s_manual_event_id[0] = '\0';
        s_park_request_id[0] = '\0';
        s_find_park_request_id[0] = '\0';
        s_inbox_offset = 0;
        std::memset(s_inbox_dismiss, '0', 32);
    } else {
        s_inbox_observation.data_valid = false;
        s_inbox_observation.data_stale = s_inbox_observation.last_success_at_us > 0;
        s_inbox_observation.last_error = ESP_ERR_INVALID_STATE;
        s_inbox_observation.health = LUNASHELL::DeviceHealth::Degraded;
    }
    s_inbox_requested = false;
    return LUNASHELL::DeviceSnapshotService::instance().reportCodexInbox(s_inbox_observation);
}

// No parameters: commits the event owner's current state to canonical consumers under s_mutex.
// Exception: Returns the original publication error and retains pending publication for retry.
esp_err_t publishEventLocked();

// No parameters: caller holds s_mutex after an authenticated CONFIRM or candidate READY.
// Exception: Partial persistence stays an error and keeps recovery state available.
esp_err_t commitCandidateLocked()
{
    if (!s_candidate_present) {
        ESP_LOGE(kTag, "CCP candidate commit rejected: no candidate (%s)", esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    // PC possession is now proven. A reset between this write and pending-record
    // removal can safely repeat the same authenticated completion after reboot.
    esp_err_t error = ESP_OK;
    if (s_link_present) {
        // Retire the old pairing's saved telemetry before a replacement can be published.
        error = eraseLinkRecord(LUNASHELL::codex_saved::kPreviousCheckpointKey);
        if (error == ESP_OK) error = eraseLinkRecord(LUNASHELL::codex_saved::kCheckpointKey);
        if (error == ESP_OK) LUNASHELL::codex_saved::reset_after_erase();
    }
    if (error == ESP_OK) {
        error = LUNASHELL::codex_state_saved::erase();
        if (error == ESP_OK) error = LUNASHELL::codex_recovery::erase();
        if (error != ESP_OK) s_storage_error = error;
    }
    if (error == ESP_OK && s_event_snapshot.kind == LUNASHELL::CodexEventKind::ReplyReady) {
        // Retire the previous peer's ticket before publishing a replacement pairing.
        wipePrivateReply(s_event_snapshot);
        s_event_snapshot.state = LUNASHELL::CodexEventState::Cancelled;
        s_event_snapshot.last_error = ESP_ERR_INVALID_STATE;
        ++s_event_snapshot.revision;
        error = publishEventLocked();
    }
    if (error == ESP_OK) error = persistLink(kPairingSetting, s_candidate_link);
    if (error == ESP_OK) {
        error = invalidateInboxLocked(true);
    }
    if (error == ESP_OK) {
        // A persisted replacement must not inherit another association's generation.
        LUNASHELL::codex_state::disconnect(true);
        s_persisted_link = s_candidate_link;
        s_link_present = true;
        error = encodeHex(s_persisted_link.pc_id, sizeof(s_persisted_link.pc_id),
                          s_link_snapshot.paired_pc_id, sizeof(s_link_snapshot.paired_pc_id));
    }
    if (error == ESP_OK) {
        error = eraseLinkRecord(kPendingPairingSetting);
    }
    if (error == ESP_OK) {
        wipe(&s_candidate_link, sizeof(s_candidate_link));
        s_candidate_present = false;
        ESP_LOGI(kTag, "CCP candidate committed after authenticated PC confirmation");
    }
    return error;
}

// payload: Complete bounded printable-ASCII datagram.
// destination: Exact observed peer or IPv4 broadcast destination.
// port: Destination UDP port in host byte order.
// operation: Non-secret operation name for failure logs.
// socket_errno: Optional destination for errno only when sendto returns a negative result.
// Exception: Returns ESP_ERR_INVALID_SIZE or the actual socket admission failure.
esp_err_t sendDatagram(
    const char *payload,
    const in_addr &destination,
    uint16_t port,
    const char *operation,
    int *socket_errno = nullptr
)
{
    if (socket_errno != nullptr) *socket_errno = 0;
    const size_t size = payload == nullptr ? 0 : std::strlen(payload);
    if (size == 0 || size > kMaximumDatagramBytes) {
        return ESP_ERR_INVALID_SIZE;
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr = destination;
    const int sent = sendto(
        s_socket,
        payload,
        size,
        0,
        reinterpret_cast<const sockaddr *>(&address),
        sizeof(address)
    );
    if (sent != static_cast<int>(size)) {
        const int socket_error = errno;
        if (sent < 0 && socket_errno != nullptr) *socket_errno = socket_error;
        ESP_LOGE(kTag, "%s send failed: errno=%d", operation, socket_error);
        return ESP_FAIL;
    }
    return ESP_OK;
}

// request_id: Sixteen lowercase hexadecimal request characters.
// Exception: Rejects every non-canonical DISCOVER layout.
bool parseDiscover(const char *payload, char request_id[17])
{
    int consumed = 0;
    const int fields = std::sscanf(
        payload,
        "CCP1|DISCOVER|request=%16[0-9a-f]%n",
        request_id,
        &consumed
    );
    return fields == 1 && std::strlen(request_id) == 16 &&
        consumed == static_cast<int>(std::strlen(payload));
}

struct PairRequest {
    char device_id[13]{};
    char session_id[9]{};
    char pc_id[33]{};
    char nonce[33]{};
    char proof[65]{};
};

// payload: Candidate canonical PAIR datagram.
// request: Receives validated-width lowercase fields.
// Exception: Rejects missing, extra, duplicated, uppercase or reordered fields.
bool parsePair(const char *payload, PairRequest &request)
{
    int consumed = 0;
    const int fields = std::sscanf(
        payload,
        "CCP1|PAIR|device=%12[0-9a-f]|session=%8[0-9a-f]|pc=%32[0-9a-f]"
        "|port=42118|nonce=%32[0-9a-f]|proof=%64[0-9a-f]%n",
        request.device_id,
        request.session_id,
        request.pc_id,
        request.nonce,
        request.proof,
        &consumed
    );
    return fields == 5 && std::strlen(request.device_id) == 12 &&
        std::strlen(request.session_id) == 8 &&
        std::strlen(request.pc_id) == 32 &&
        std::strlen(request.nonce) == 32 &&
        std::strlen(request.proof) == 64 &&
        consumed == static_cast<int>(std::strlen(payload));
}

// payload: Candidate canonical CONFIRM datagram.
// request: Receives validated-width lowercase fields.
// Exception: Rejects missing, extra, duplicated, uppercase or reordered fields.
bool parseConfirm(const char *payload, PairRequest &request)
{
    int consumed = 0;
    const int fields = std::sscanf(
        payload,
        "CCP1|CONFIRM|device=%12[0-9a-f]|session=%8[0-9a-f]|pc=%32[0-9a-f]"
        "|nonce=%32[0-9a-f]|proof=%64[0-9a-f]%n",
        request.device_id,
        request.session_id,
        request.pc_id,
        request.nonce,
        request.proof,
        &consumed
    );
    return fields == 5 && std::strlen(request.device_id) == 12 &&
        std::strlen(request.session_id) == 8 &&
        std::strlen(request.pc_id) == 32 &&
        std::strlen(request.nonce) == 32 &&
        std::strlen(request.proof) == 64 &&
        consumed == static_cast<int>(std::strlen(payload));
}

struct ReadyResponse {
    char device_id[13]{};
    char pc_id[33]{};
    char nonce[33]{};
    char challenge[33]{};
    char address[16]{};
    char port[6]{};
    char proof[65]{};
};
static_assert(sizeof(ReadyResponse) <= 208, "CCP READY exceeded its bounded worker projection");
#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
// Retry only the idempotent optional capability for this authenticated READY.
ReadyResponse s_pc_alert_retry_ready{};
sockaddr_in s_pc_alert_retry_source{};
int64_t s_pc_alert_retry_due_us = 0;
uint8_t s_pc_alert_retries = 0;
bool s_pc_alert_retry_pending = false;
// Send exactly one inbox request after negotiation or the legacy fallback deadline.
bool s_pc_alert_inbox_deferred = false;
int64_t s_pc_alert_inbox_due_us = 0;
#endif

// payload: Candidate canonical READY datagram.
// response: Receives validated-width lowercase fields.
// Exception: Rejects missing, extra, duplicated, uppercase or reordered fields.
bool parseReady(const char *payload, ReadyResponse &response)
{
    int consumed = 0;
    const int fields = std::sscanf(
        payload,
        "CCP1|READY|device=%12[0-9a-f]|pc=%32[0-9a-f]|nonce=%32[0-9a-f]"
        "|challenge=%32[0-9a-f]|address=%15[0-9.]|port=%5[0-9]|proof=%64[0-9a-f]%n",
        response.device_id,
        response.pc_id,
        response.nonce,
        response.challenge,
        response.address,
        response.port,
        response.proof,
        &consumed
    );
    return fields == 7 && std::strlen(response.device_id) == 12 &&
        std::strlen(response.pc_id) == 32 &&
        std::strlen(response.nonce) == 32 &&
        std::strlen(response.challenge) == 32 &&
        std::strcmp(response.port, "42117") == 0 &&
        std::strlen(response.proof) == 64 &&
        consumed == static_cast<int>(std::strlen(payload));
}

struct ActivityResponse {
    char device_id[13]{};
    char pc_id[33]{};
    char nonce[33]{};
    char chat_id[65]{};
    char revision[17]{};
    char phase[12]{};
    char project[129]{};
    char description[385]{};
    char branch[129]{};
    char title[511]{};
    char title_state[12]{};
    char title_age[11]{};
    char proof[65]{};
};

// Serialized network-owner scratch; extended text never expands the worker's call stack.
ActivityResponse s_activity_response{};

// payload: Candidate fixed-order activity snapshot, with no unbounded strings.
// response: Receives exact-width identifiers and bounded ASCII metadata.
// Exception: Rejects missing, extra, duplicated, reordered or malformed fields.
bool parseActivity(const char *payload, ActivityResponse &response)
{
    int consumed = 0;
    // The no-selection sentinel is a literal hyphen. Keep it first: a trailing
    // hyphen can be interpreted as an unfinished range by the target scanf.
    const int fields = std::sscanf(payload,
        "CCP1|ACTIVITY|device=%12[0-9a-f]|pc=%32[0-9a-f]|nonce=%32[0-9a-f]"
        "|chat=%64[0-9a-f]|revision=%16[0-9a-f]|phase=%11[a-z]"
        "|project=%128[-0-9a-f]|description=%384[-0-9a-f]|branch=%128[-0-9a-f]"
        "|title=%510[-0-9a-f]|titlestate=%11[a-z]|titleage=%10[-0-9]|proof=%64[0-9a-f]%n",
        response.device_id, response.pc_id, response.nonce, response.chat_id,
        response.revision, response.phase, response.project, response.description, response.branch,
        response.title, response.title_state, response.title_age, response.proof, &consumed);
    const bool valid = fields == 13 && std::strlen(response.device_id) == 12 &&
        std::strlen(response.pc_id) == 32 && std::strlen(response.nonce) == 32 &&
        std::strlen(response.chat_id) == 64 && std::strlen(response.revision) == 16 &&
        std::strlen(response.proof) == 64 && consumed == static_cast<int>(std::strlen(payload));
    if (!valid) {
        ESP_LOGE(kTag, "CCP ACTIVITY field parsing failed: fields=%d/13 consumed=%d bytes=%u (%s)",
            fields, consumed, static_cast<unsigned>(std::strlen(payload)),
            esp_err_to_name(ESP_ERR_INVALID_ARG));
    }
    return valid;
}

// phase: Bounded protocol token, never interpreted as a storage index.
// state: Receives the canonical typed state on success.
// Exception: Returns INVALID_ARG for an unknown activity token.
esp_err_t decodeActivityState(const char *phase, LUNASHELL::CodexActivityState &state)
{
    using Activity = LUNASHELL::CodexActivityState;
    struct Entry { const char *name; Activity state; };
    constexpr Entry entries[] = {
        {"none", Activity::None}, {"active", Activity::Active}, {"working", Activity::Working},
        {"editing", Activity::Editing}, {"running", Activity::Running},
        {"ready", Activity::ResponseReady}, {"paused", Activity::Paused},
        {"interrupted", Activity::Interrupted},
        {"ended", Activity::Ended}, {"unavailable", Activity::Unavailable},
    };
    for (const auto &entry : entries) {
        if (std::strcmp(phase, entry.name) == 0) {
            state = entry.state;
            return ESP_OK;
        }
    }
    return ESP_ERR_INVALID_ARG;
}

// No parameters: starts a fresh five-minute display-code window from canonical Wi-Fi identity.
// Exception: Publishes original candidate-removal, snapshot, identity or crypto failures.
void startPairing()
{
    esp_err_t error = ESP_OK;
    {
        std::lock_guard<std::mutex> guard(s_mutex);
        if (s_candidate_present) {
            // Only an explicitly confirmed replacement can retire this candidate.
            error = eraseLinkRecord(kPendingPairingSetting);
            if (error == ESP_OK) {
                wipe(&s_candidate_link, sizeof(s_candidate_link));
                s_candidate_present = false;
            }
        }
    }
    auto &observation = s_ready_connectivity;
    if (error == ESP_OK) {
        error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(observation);
    }
    char device_id[13]{};
    if (error == ESP_OK && !wifiOnline(observation)) {
        error = ESP_ERR_INVALID_STATE;
        ESP_LOGE(kTag, "CCP pairing requires a valid canonical Wi-Fi connection (%s)",
                 esp_err_to_name(error));
    }
    if (error == ESP_OK) {
        error = formatDeviceId(observation.radios.wifi.mac_address, device_id);
    }
    if (error == ESP_OK) {
        ESP_LOGI(kTag, "CCP code preparation: canonical LAN and device identity admitted");
    }
    char code[7]{};
    uint8_t salt[16]{};
    uint8_t verifier[32]{};
    uint32_t session_id = 0;
    if (error == ESP_OK) {
        for (size_t index = 0; index < 6; ++index) {
            code[index] = kCodeAlphabet[esp_random() & 31U];
        }
        esp_fill_random(salt, sizeof(salt));
        session_id = esp_random();
        ESP_LOGI(kTag, "CCP code preparation: ephemeral code, salt and session generated; values withheld");
        const int64_t derivation_started_us = esp_timer_get_time();
        ESP_LOGI(kTag, "CCP verifier derivation started: core=%ld priority=%lu iterations=%lu",
            static_cast<long>(xPortGetCoreID()), static_cast<unsigned long>(kWorkerPriority),
            static_cast<unsigned long>(kPbkdf2Iterations));
        error = deriveVerifier(code, salt, verifier);
        ESP_LOGI(kTag, "CCP verifier derivation completed: elapsed_us=%lld result=%s",
            static_cast<long long>(esp_timer_get_time() - derivation_started_us), esp_err_to_name(error));
    }
    std::lock_guard<std::mutex> guard(s_mutex);
    s_pending = Command::None;
    clearPairingSecretsLocked();
    if (error != ESP_OK) {
        publishLocked(State::Failed, error);
        wipe(code, sizeof(code));
        wipe(salt, sizeof(salt));
        wipe(verifier, sizeof(verifier));
        return;
    }
    std::memcpy(s_pairing_code, code, sizeof(code));
    std::memcpy(s_pairing_salt, salt, sizeof(salt));
    std::memcpy(s_pairing_verifier, verifier, sizeof(verifier));
    s_pairing_session_id = session_id;
    std::memcpy(s_link_snapshot.device_id, device_id, sizeof(device_id));
    s_link_snapshot.deadline_at_us = esp_timer_get_time() + kPairingWindowUs;
    s_link_snapshot.ready_at_us = 0;
    s_link_snapshot.peer_ip_address[0] = '\0';
    publishLocked(State::Pairing, ESP_OK);
    ESP_LOGI(kTag, "CCP code preparation complete: display code ready, five-minute window active");
    wipe(code, sizeof(code));
    wipe(salt, sizeof(salt));
    wipe(verifier, sizeof(verifier));
}

// request_id: Exact discovery request received from one PC.
// source: Observed source address and ephemeral response port.
// Exception: Returns the HMAC, encoding or UDP send failure.
esp_err_t sendOffer(const char *request_id, const sockaddr_in &source)
{
    char device_id[13]{};
    char session_id[9]{};
    char salt_hex[33]{};
    uint8_t verifier[32]{};
    {
        std::lock_guard<std::mutex> guard(s_mutex);
        if (s_link_snapshot.state != State::Pairing ||
            esp_timer_get_time() >= s_link_snapshot.deadline_at_us) {
            return ESP_ERR_INVALID_STATE;
        }
        std::memcpy(device_id, s_link_snapshot.device_id, sizeof(device_id));
        std::snprintf(session_id, sizeof(session_id), "%08lx",
                      static_cast<unsigned long>(s_pairing_session_id));
        std::memcpy(verifier, s_pairing_verifier, sizeof(verifier));
        const esp_err_t salt_error = encodeHex(
            s_pairing_salt,
            sizeof(s_pairing_salt),
            salt_hex,
            sizeof(salt_hex)
        );
        if (salt_error != ESP_OK) {
            wipe(verifier, sizeof(verifier));
            return salt_error;
        }
    }
    char proof_input[128]{};
    const int input_length = std::snprintf(
        proof_input,
        sizeof(proof_input),
        "offer|%s|%s|%s|%s",
        request_id,
        device_id,
        session_id,
        salt_hex
    );
    uint8_t proof[32]{};
    esp_err_t error = input_length > 0 && static_cast<size_t>(input_length) < sizeof(proof_input)
        ? hmacSha256(verifier, sizeof(verifier), proof_input, proof)
        : ESP_ERR_INVALID_SIZE;
    char proof_hex[65]{};
    if (error == ESP_OK) {
        error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
    }
    char response[kMaximumDatagramBytes + 1]{};
    const int response_length = error == ESP_OK
        ? std::snprintf(
            response,
            sizeof(response),
            "%s|OFFER|request=%s|device=%s|session=%s|salt=%s|tag=%s",
            kProtocol,
            request_id,
            device_id,
            session_id,
            salt_hex,
            proof_hex
        )
        : -1;
    if (error == ESP_OK &&
        (response_length <= 0 || static_cast<size_t>(response_length) >= sizeof(response))) {
        error = ESP_ERR_INVALID_SIZE;
    }
    if (error == ESP_OK) {
        error = sendDatagram(response, source.sin_addr, ntohs(source.sin_port), "CCP OFFER");
    }
    wipe(verifier, sizeof(verifier));
    wipe(proof, sizeof(proof));
    wipe(proof_input, sizeof(proof_input));
    wipe(proof_hex, sizeof(proof_hex));
    return error;
}

// request: Canonical PAIR request matching the active device/session identity.
// source: Observed sender address and ephemeral reply port.
// Exception: Returns proof, persistence or confirmation-send failures without reporting success.
esp_err_t acceptPair(const PairRequest &request, const sockaddr_in &source)
{
    char expected_device_id[13]{};
    char expected_session_id[9]{};
    uint8_t verifier[32]{};
    PersistedLink existing_record{};
    bool already_persisted = false;
    {
        std::lock_guard<std::mutex> guard(s_mutex);
        if (s_pending != Command::None || s_link_snapshot.state != State::Pairing ||
            esp_timer_get_time() >= s_link_snapshot.deadline_at_us) {
            return ESP_ERR_INVALID_STATE;
        }
        if (s_candidate_present &&
            (std::strcmp(s_pairing_pc_id, request.pc_id) != 0 ||
             std::strcmp(s_pairing_nonce, request.nonce) != 0)) {
            return ESP_ERR_INVALID_STATE;
        }
        std::memcpy(expected_device_id, s_link_snapshot.device_id, sizeof(expected_device_id));
        std::snprintf(expected_session_id, sizeof(expected_session_id), "%08lx",
                      static_cast<unsigned long>(s_pairing_session_id));
        std::memcpy(verifier, s_pairing_verifier, sizeof(verifier));
        already_persisted = s_candidate_present &&
            std::strcmp(s_pairing_pc_id, request.pc_id) == 0 &&
            std::strcmp(s_pairing_nonce, request.nonce) == 0;
        if (already_persisted) {
            existing_record = s_candidate_link;
        }
    }
    if (std::strcmp(request.device_id, expected_device_id) != 0 ||
        std::strcmp(request.session_id, expected_session_id) != 0) {
        wipe(verifier, sizeof(verifier));
        wipe(&existing_record, sizeof(existing_record));
        return ESP_ERR_INVALID_STATE;
    }
    char pair_input[160]{};
    const int pair_length = std::snprintf(
        pair_input,
        sizeof(pair_input),
        "pair|%s|%s|%s|42118|%s",
        request.device_id,
        request.session_id,
        request.pc_id,
        request.nonce
    );
    uint8_t expected_proof[32]{};
    uint8_t received_proof[32]{};
    esp_err_t error = pair_length > 0 && static_cast<size_t>(pair_length) < sizeof(pair_input)
        ? hmacSha256(verifier, sizeof(verifier), pair_input, expected_proof)
        : ESP_ERR_INVALID_SIZE;
    if (error == ESP_OK) {
        error = decodeHex(request.proof, received_proof, sizeof(received_proof));
    }
    if (error == ESP_OK &&
        !constantTimeEqual(expected_proof, received_proof, sizeof(expected_proof))) {
        error = ESP_ERR_INVALID_CRC;
    }
    if (error != ESP_OK) {
        wipe(verifier, sizeof(verifier));
        wipe(expected_proof, sizeof(expected_proof));
        wipe(received_proof, sizeof(received_proof));
        wipe(pair_input, sizeof(pair_input));
        wipe(&existing_record, sizeof(existing_record));
        if (error != ESP_ERR_INVALID_CRC && error != ESP_ERR_INVALID_ARG) {
            std::lock_guard<std::mutex> guard(s_mutex);
            clearPairingSecretsLocked();
            publishLocked(State::Failed, error);
        }
        return error;
    }
    char link_input[160]{};
    const int link_length = !already_persisted
        ? std::snprintf(
            link_input,
            sizeof(link_input),
            "link|%s|%s|%s|%s",
            request.device_id,
            request.session_id,
            request.pc_id,
            request.nonce
        )
        : -1;
    uint8_t link_key[32]{};
    if (!already_persisted) {
        error = link_length > 0 && static_cast<size_t>(link_length) < sizeof(link_input)
            ? hmacSha256(verifier, sizeof(verifier), link_input, link_key)
            : ESP_ERR_INVALID_SIZE;
    } else {
        std::memcpy(link_key, existing_record.link_key, sizeof(link_key));
    }
    PersistedLink record{};
    bool record_persisted = already_persisted;
    if (already_persisted) {
        record = existing_record;
    } else if (error == ESP_OK) {
        error = decodeHex(request.pc_id, record.pc_id, sizeof(record.pc_id));
    }
    if (error == ESP_OK && !already_persisted) {
        std::memcpy(record.link_key, link_key, sizeof(link_key));
        record.crc32 = persistedLinkCrc32(record);
        std::lock_guard<std::mutex> guard(s_mutex);
        if (s_pending != Command::None || s_link_snapshot.state != State::Pairing) {
            error = ESP_ERR_INVALID_STATE;
        } else {
            // Keep the active association until the PC proves it saved this candidate.
            error = persistLink(kPendingPairingSetting, record);
            record_persisted = error == ESP_OK;
            if (record_persisted) {
                s_candidate_link = record;
                s_candidate_present = true;
                std::memcpy(s_pairing_pc_id, request.pc_id, sizeof(s_pairing_pc_id));
                std::memcpy(s_pairing_nonce, request.nonce, sizeof(s_pairing_nonce));
            }
        }
    }
    char confirmation_input[160]{};
    const int confirmation_length = error == ESP_OK
        ? std::snprintf(
            confirmation_input,
            sizeof(confirmation_input),
            "paired|%s|%s|%s|%s",
            request.device_id,
            request.session_id,
            request.pc_id,
            request.nonce
        )
        : -1;
    uint8_t confirmation_proof[32]{};
    if (error == ESP_OK) {
        error = confirmation_length > 0 &&
            static_cast<size_t>(confirmation_length) < sizeof(confirmation_input)
            ? hmacSha256(link_key, sizeof(link_key), confirmation_input, confirmation_proof)
            : ESP_ERR_INVALID_SIZE;
    }
    char confirmation_hex[65]{};
    if (error == ESP_OK) {
        error = encodeHex(
            confirmation_proof,
            sizeof(confirmation_proof),
            confirmation_hex,
            sizeof(confirmation_hex)
        );
    }
    char response[kMaximumDatagramBytes + 1]{};
    const int response_length = error == ESP_OK
        ? std::snprintf(
            response,
            sizeof(response),
            "%s|PAIRED|device=%s|session=%s|pc=%s|nonce=%s|proof=%s",
            kProtocol,
            request.device_id,
            request.session_id,
            request.pc_id,
            request.nonce,
            confirmation_hex
        )
        : -1;
    if (error == ESP_OK &&
        (response_length <= 0 || static_cast<size_t>(response_length) >= sizeof(response))) {
        error = ESP_ERR_INVALID_SIZE;
    }
    if (error == ESP_OK) {
        bool sent = false;
        for (uint8_t attempt = 0; attempt < 3; ++attempt) {
            sent = sendDatagram(
                response,
                source.sin_addr,
                ntohs(source.sin_port),
                "CCP PAIRED"
            ) == ESP_OK || sent;
        }
        error = sent ? ESP_OK : ESP_FAIL;
    }
    {
        std::lock_guard<std::mutex> guard(s_mutex);
        if (s_pending == Command::None && s_link_snapshot.state == State::Pairing) {
            if (record_persisted) {
                // PAIRED proves candidate durability, not an active association.
                publishLocked(State::Pairing, error);
            } else {
                clearPairingSecretsLocked();
                publishLocked(State::Failed, error);
            }
        }
    }
    wipe(verifier, sizeof(verifier));
    wipe(expected_proof, sizeof(expected_proof));
    wipe(received_proof, sizeof(received_proof));
    wipe(link_key, sizeof(link_key));
    wipe(confirmation_proof, sizeof(confirmation_proof));
    wipe(&record, sizeof(record));
    wipe(&existing_record, sizeof(existing_record));
    wipe(pair_input, sizeof(pair_input));
    wipe(link_input, sizeof(link_input));
    wipe(confirmation_input, sizeof(confirmation_input));
    wipe(confirmation_hex, sizeof(confirmation_hex));
    return error;
}

// request: CONFIRM proof sent only after CCP protected its local link record.
// source: Observed plugin address and UDP port.
// Exception: Returns identity, proof, persistence or ACTIVE-send failures without inventing completion.
esp_err_t acceptConfirm(const PairRequest &request, const sockaddr_in &source)
{
    char expected_device_id[13]{};
    char expected_session_id[9]{};
    char expected_pc_id[33]{};
    char expected_nonce[33]{};
    uint8_t link_key[32]{};
    State accepted_state = State::Idle;
    {
        std::lock_guard<std::mutex> guard(s_mutex);
        const int64_t now_us = esp_timer_get_time();
        accepted_state = s_link_snapshot.state;
        const bool current_pairing = accepted_state == State::Pairing &&
            now_us < s_link_snapshot.deadline_at_us;
        const bool activation_replay =
            (accepted_state == State::Paired || accepted_state == State::Discovering ||
             accepted_state == State::Connected) &&
            now_us < s_activation_replay_until_us;
        if (s_pending != Command::None || (!current_pairing && !activation_replay) ||
            (current_pairing && !s_candidate_present && !s_link_present) ||
            (activation_replay && !s_link_present)) {
            return ESP_ERR_INVALID_STATE;
        }
        std::memcpy(expected_device_id, s_link_snapshot.device_id, sizeof(expected_device_id));
        if (current_pairing) {
            std::snprintf(expected_session_id, sizeof(expected_session_id), "%08lx",
                          static_cast<unsigned long>(s_pairing_session_id));
            std::memcpy(expected_pc_id, s_pairing_pc_id, sizeof(expected_pc_id));
            std::memcpy(expected_nonce, s_pairing_nonce, sizeof(expected_nonce));
        } else {
            std::memcpy(
                expected_session_id,
                s_activation_session_id,
                sizeof(expected_session_id)
            );
            std::memcpy(expected_pc_id, s_activation_pc_id, sizeof(expected_pc_id));
            std::memcpy(expected_nonce, s_activation_nonce, sizeof(expected_nonce));
        }
        const auto &record = current_pairing && s_candidate_present ? s_candidate_link : s_persisted_link;
        std::memcpy(link_key, record.link_key, sizeof(link_key));
    }
    if (std::strcmp(request.device_id, expected_device_id) != 0 ||
        std::strcmp(request.session_id, expected_session_id) != 0 ||
        std::strcmp(request.pc_id, expected_pc_id) != 0 ||
        std::strcmp(request.nonce, expected_nonce) != 0) {
        wipe(link_key, sizeof(link_key));
        return ESP_ERR_INVALID_STATE;
    }
    char proof_input[160]{};
    const int input_length = std::snprintf(
        proof_input,
        sizeof(proof_input),
        "confirm|%s|%s|%s|%s",
        request.device_id,
        request.session_id,
        request.pc_id,
        request.nonce
    );
    uint8_t expected_proof[32]{};
    uint8_t received_proof[32]{};
    esp_err_t error = input_length > 0 && static_cast<size_t>(input_length) < sizeof(proof_input)
        ? hmacSha256(link_key, sizeof(link_key), proof_input, expected_proof)
        : ESP_ERR_INVALID_SIZE;
    if (error == ESP_OK) {
        error = decodeHex(request.proof, received_proof, sizeof(received_proof));
    }
    if (error == ESP_OK &&
        !constantTimeEqual(expected_proof, received_proof, sizeof(expected_proof))) {
        error = ESP_ERR_INVALID_CRC;
    }
    if (error == ESP_OK && accepted_state == State::Pairing) {
        std::lock_guard<std::mutex> guard(s_mutex);
        if (s_pending != Command::None || s_link_snapshot.state != State::Pairing ||
            std::strcmp(s_pairing_pc_id, request.pc_id) != 0 ||
            std::strcmp(s_pairing_nonce, request.nonce) != 0) {
            error = ESP_ERR_INVALID_STATE;
        } else if (s_candidate_present) {
            error = commitCandidateLocked();
        }
    }
    char active_input[160]{};
    const int active_length = error == ESP_OK
        ? std::snprintf(
            active_input,
            sizeof(active_input),
            "active|%s|%s|%s|%s",
            request.device_id,
            request.session_id,
            request.pc_id,
            request.nonce
        )
        : -1;
    uint8_t active_proof[32]{};
    if (error == ESP_OK) {
        error = active_length > 0 && static_cast<size_t>(active_length) < sizeof(active_input)
            ? hmacSha256(link_key, sizeof(link_key), active_input, active_proof)
            : ESP_ERR_INVALID_SIZE;
    }
    char active_hex[65]{};
    if (error == ESP_OK) {
        error = encodeHex(active_proof, sizeof(active_proof), active_hex, sizeof(active_hex));
    }
    char response[kMaximumDatagramBytes + 1]{};
    const int response_length = error == ESP_OK
        ? std::snprintf(
            response,
            sizeof(response),
            "%s|ACTIVE|device=%s|session=%s|pc=%s|nonce=%s|proof=%s",
            kProtocol,
            request.device_id,
            request.session_id,
            request.pc_id,
            request.nonce,
            active_hex
        )
        : -1;
    if (error == ESP_OK &&
        (response_length <= 0 || static_cast<size_t>(response_length) >= sizeof(response))) {
        error = ESP_ERR_INVALID_SIZE;
    }
    if (error == ESP_OK) {
        bool sent = false;
        for (uint8_t attempt = 0; attempt < 3; ++attempt) {
            sent = sendDatagram(
                response,
                source.sin_addr,
                ntohs(source.sin_port),
                "CCP ACTIVE"
            ) == ESP_OK || sent;
        }
        error = sent ? ESP_OK : ESP_FAIL;
    }
    {
        std::lock_guard<std::mutex> guard(s_mutex);
        if (error == ESP_OK && s_pending == Command::None && s_link_snapshot.state == accepted_state) {
            if (accepted_state == State::Pairing) {
                std::memcpy(
                    s_activation_session_id,
                    request.session_id,
                    sizeof(s_activation_session_id)
                );
                std::memcpy(
                    s_activation_pc_id,
                    request.pc_id,
                    sizeof(s_activation_pc_id)
                );
                std::memcpy(
                    s_activation_nonce,
                    request.nonce,
                    sizeof(s_activation_nonce)
                );
                s_activation_replay_until_us = esp_timer_get_time() + kActivationReplayUs;
                clearPairingSecretsLocked();
                publishLocked(State::Paired, ESP_OK);
            }
        } else if (error != ESP_OK && error != ESP_ERR_INVALID_CRC && error != ESP_ERR_INVALID_ARG &&
                   error != ESP_ERR_INVALID_STATE && s_pending == Command::None &&
                   s_link_snapshot.state == accepted_state) {
            if (s_storage_error != ESP_OK) {
                clearPairingSecretsLocked();
                clearActivationReplayLocked();
                publishLocked(State::Failed, error);
            } else {
                publishLocked(accepted_state, error);
            }
        }
    }
    wipe(link_key, sizeof(link_key));
    wipe(expected_proof, sizeof(expected_proof));
    wipe(received_proof, sizeof(received_proof));
    wipe(active_proof, sizeof(active_proof));
    wipe(proof_input, sizeof(proof_input));
    wipe(active_input, sizeof(active_input));
    wipe(active_hex, sizeof(active_hex));
    return error;
}

// No parameters: s_mutex protects the peer established by the authenticated READY.
in_addr findDestinationLocked()
{
    in_addr destination{};
    if (!s_candidate_present && s_link_snapshot.state == State::Connected &&
        inet_pton(AF_INET, s_link_snapshot.peer_ip_address, &destination) == 1) {
        return destination;
    }
    destination.s_addr = htonl(INADDR_BROADCAST);
    return destination;
}

// No parameters. Only the socket worker writes the signed retry packet and its lifetime.
void retireFind()
{
    s_find_exchange = {};
    wipe(&s_find_retry, sizeof(s_find_retry));
}

// now: Current monotonic worker time. Reading the radio is needed only once a retry is due.
void retryFind(int64_t now)
{
    if (!s_find_exchange.retry_due(now)) return;
    s_find_exchange.attempted = true;
    auto &connectivity = s_ready_connectivity;
    const auto observed = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(connectivity);
    std::lock_guard<std::mutex> guard(s_mutex);
    now = esp_timer_get_time();
    if (observed != ESP_OK) return; // A busy snapshot alone cannot retire a still-valid READY.
    if (!wifiOnline(connectivity) || !s_find_exchange.current(now) || now >= s_next_find_at_us ||
        s_pending != Command::None || (!s_link_present && !s_candidate_present) ||
        (s_link_snapshot.state != State::Connected && s_link_snapshot.state != State::Discovering) ||
        s_link_snapshot.attempt_id != s_find_retry.attempt || s_find_retry.candidate != s_candidate_present ||
        std::strcmp(connectivity.radios.wifi.ip_address, s_find_retry.station_ip) != 0 ||
        findDestinationLocked().s_addr != s_find_retry.destination.s_addr) {
        retireFind();
        return;
    }
    if (sendDatagram(s_find_retry.wire, s_find_retry.destination, kPluginPort, "CCP FIND retry") == ESP_OK) {
        s_find_exchange.retransmitted = true;
        if (s_find_retries_sent != UINT32_MAX) ++s_find_retries_sent;
    }
}

// wifi: Current canonical station identity admitted by the reconnect policy.
// Exception: Returns missing/retired-state, canonical publication, HMAC, formatting or UDP send failures.
esp_err_t sendFind(const LUNASHELL::WifiSnapshot &wifi)
{
    bool speech_requested = false;
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
    const esp_err_t options_error = LUNASHELL::DeviceSnapshotService::instance().readCodyOptionsObservation(s_find_speech_options);
    if (options_error == ESP_OK) {
        const auto &preferences = s_find_speech_options.preferences;
        speech_requested = preferences.synth_voice_valid && preferences.synth_voice_error == ESP_OK &&
            preferences.synth_voice_enabled && LUNASHELL_audio_user_sounds_enabled();
    } else {
        ESP_LOGW(kTag, "CCP speech preference unavailable (%s)", esp_err_to_name(options_error));
    }
#endif
    char device_id[13]{};
    esp_err_t error = formatDeviceId(wifi.mac_address, device_id);
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "CCP discovery station identity rejected (%s)", esp_err_to_name(error));
        return error;
    }
    char pc_id[33]{};
    char current_id[33] = "00000000000000000000000000000000";
    char selected_id[33] = "00000000000000000000000000000000";
    char speech_ack[40] = "-";
    const char *current_state = "none";
    in_addr destination{};
    bool profile = false;
    uint8_t link_key[32]{};
    uint8_t nonce[16]{};
    {
        std::lock_guard<std::mutex> guard(s_mutex);
        if ((!s_link_present && !s_candidate_present) || s_pending != Command::None ||
            (s_link_snapshot.state != State::Discovering && s_link_snapshot.state != State::Connected)) {
            ESP_LOGE(kTag, "CCP FIND rejected: retained discovery is no longer active (%s)",
                     esp_err_to_name(ESP_ERR_INVALID_STATE));
            return ESP_ERR_INVALID_STATE;
        }
        destination = findDestinationLocked();
        profile = LUNASHELL::codex_presence::find_profile(
            s_link_snapshot.state == State::Connected, s_find_profile, s_finds_since_ready);
        std::memcpy(s_link_snapshot.device_id, device_id, sizeof(device_id));
        const auto &record = s_candidate_present ? s_candidate_link : s_persisted_link;
        error = encodeHex(record.pc_id, sizeof(record.pc_id), pc_id, sizeof(pc_id));
        if (error != ESP_OK) {
            ESP_LOGE(kTag, "CCP discovery PC identity encoding failed (%s)", esp_err_to_name(error));
            return error;
        }
        std::memcpy(link_key, record.link_key, sizeof(link_key));
        if (s_event_publication_pending) {
            // A signed observation may release the next question only after
            // the canonical consumer has received the previous retirement.
            error = publishEventLocked();
            if (error != ESP_OK) {
                wipe(link_key, sizeof(link_key));
                return error;
            }
        }
        if (s_park_request_id[0] != '\0') {
            std::memcpy(current_id, s_park_request_id, sizeof(current_id));
            current_state = "parked";
        } else if (s_event_snapshot.kind == LUNASHELL::CodexEventKind::Question &&
            s_event_snapshot.state != LUNASHELL::CodexEventState::None) {
            std::memcpy(current_id, s_event_snapshot.request_id, sizeof(current_id));
            current_state = LUNASHELL::codexEventStateToken(s_event_snapshot.state);
            if (current_state == nullptr) {
                wipe(link_key, sizeof(link_key));
                ESP_LOGE(kTag, "CCP FIND rejected: question state has no wire token");
                return ESP_ERR_INVALID_STATE;
            }
        }
        if (s_event_snapshot.selection_request_id[0] != '\0') {
            std::memcpy(selected_id, s_event_snapshot.selection_request_id, sizeof(selected_id));
        }
        if (!speech_requested) {
            s_reply_speech_ack_valid = false;
            wipe(s_reply_speech_ack_id, sizeof(s_reply_speech_ack_id));
        } else if (s_reply_speech_ack_valid) {
            const int ack_length = std::snprintf(speech_ack, sizeof(speech_ack), "%s:%u",
                s_reply_speech_ack_id, static_cast<unsigned>(s_reply_speech_ack_segment));
            if (ack_length <= 0 || static_cast<size_t>(ack_length) >= sizeof(speech_ack)) {
                wipe(link_key, sizeof(link_key));
                return ESP_ERR_INVALID_SIZE;
            }
        }
    }
    esp_fill_random(nonce, sizeof(nonce));
    char nonce_hex[33]{};
    error = encodeHex(nonce, sizeof(nonce), nonce_hex, sizeof(nonce_hex));
    char proof_input[256]{};
    const int input_length = error == ESP_OK
        ? std::snprintf(
            proof_input,
            sizeof(proof_input),
            "%s|%s|%s|%s|%s|%s|%s|%u|%s%s",
            profile ? "find-profile-v2" : "find-events-activity-speech-v1",
            device_id,
            pc_id,
            nonce_hex,
            current_id,
            current_state,
            selected_id,
            static_cast<unsigned>(speech_requested),
            speech_ack,
            profile ? "|2" : ""
        )
        : -1;
    uint8_t proof[32]{};
    if (error == ESP_OK) {
        error = input_length > 0 && static_cast<size_t>(input_length) < sizeof(proof_input)
            ? hmacSha256(link_key, sizeof(link_key), proof_input, proof)
            : ESP_ERR_INVALID_SIZE;
    }
    char proof_hex[65]{};
    if (error == ESP_OK) {
        error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
    }
    char request[kMaximumDatagramBytes + 1]{};
    const int request_length = error == ESP_OK
        ? std::snprintf(
            request,
            sizeof(request),
            "%s|FIND|device=%s|pc=%s|nonce=%s|activity=5|events=3|current=%s|state=%s|event_select=%s|speech=%u|speech_ack=%s%s|proof=%s",
            kProtocol,
            device_id,
            pc_id,
            nonce_hex,
            current_id,
            current_state,
            selected_id,
            static_cast<unsigned>(speech_requested),
            speech_ack,
            profile ? "|profile=2" : "",
            proof_hex
        )
        : -1;
    if (error == ESP_OK &&
        (request_length <= 0 || static_cast<size_t>(request_length) >= sizeof(request))) {
        error = ESP_ERR_INVALID_SIZE;
    }
    if (error == ESP_OK) {
        error = sendDatagram(request, destination, kPluginPort, "CCP FIND");
    }
    if (error == ESP_OK) {
        std::lock_guard<std::mutex> guard(s_mutex);
        if (s_pending == Command::None &&
            (s_link_snapshot.state == State::Discovering || s_link_snapshot.state == State::Connected)) {
            std::memcpy(s_find_nonce, nonce, sizeof(nonce));
            s_find_profile = profile;
            std::memcpy(s_find_selected_request_id, selected_id, sizeof(s_find_selected_request_id));
            s_find_park_request_id[0] = '\0';
            if (std::strcmp(current_state, "parked") == 0)
                std::memcpy(s_find_park_request_id, current_id, sizeof(s_find_park_request_id));
            s_find_speech_requested = speech_requested;
            std::memcpy(s_find_speech_ack, speech_ack, sizeof(s_find_speech_ack));
            s_activity_received_for_nonce = false;
            s_technical_received_for_nonce = false;
            // An unanswered request descends through the two legacy capabilities.
            // After a fallback response, probe again so a live broker upgrade is discovered.
            if (s_weekly_limit_exchange != WeeklyLimitExchange::Idle) {
                if (s_weekly_limit_exchange == WeeklyLimitExchange::Received || s_account_received_for_nonce) {
                    s_allowance_capability = AllowanceCapability::Subscription;
                } else if (s_allowance_capability == AllowanceCapability::Subscription) {
                    s_allowance_capability = AllowanceCapability::ExtendedDays;
                } else if (s_allowance_capability == AllowanceCapability::ExtendedDays) {
                    s_allowance_capability = AllowanceCapability::Legacy;
                } else {
                    s_allowance_capability = AllowanceCapability::Subscription;
                }
            }
            s_weekly_limit_exchange = WeeklyLimitExchange::Idle;
            s_voucher_exchange = VoucherExchange::Idle;
            s_account_received_for_nonce = false;
            s_event_received_for_nonce = false;
#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
            s_pc_alert_retry_pending = false;
            s_pc_alert_inbox_deferred = false;
#endif
            s_inbox_requested = false;
            wipe(s_ready_nonce, sizeof(s_ready_nonce));
            const int64_t sent = esp_timer_get_time();
            s_next_find_at_us = sent + kFindIntervalUs;
            s_find_exchange = {sent + 700000, s_next_find_at_us};
            std::memcpy(s_find_retry.wire, request, static_cast<size_t>(request_length) + 1U);
            std::memcpy(s_find_retry.station_ip, wifi.ip_address, sizeof(s_find_retry.station_ip));
            s_find_retry.destination = destination;
            s_find_retry.attempt = s_link_snapshot.attempt_id;
            s_find_retry.candidate = s_candidate_present;
            if (s_finds_since_ready < UINT32_MAX) {
                ++s_finds_since_ready;
            }
            if (s_last_ready_at_us == 0 && s_finds_since_ready == kUnansweredFindReportCount) {
                ESP_LOGW(kTag, "CCP discovery awaiting authenticated READY: find_sent=%lu",
                         static_cast<unsigned long>(s_finds_since_ready));
            }
        } else {
            error = ESP_ERR_INVALID_STATE;
            ESP_LOGW(kTag, "CCP FIND completion retired by a newer command (%s)", esp_err_to_name(error));
        }
    }
    wipe(link_key, sizeof(link_key));
    wipe(nonce, sizeof(nonce));
    wipe(proof, sizeof(proof));
    wipe(proof_input, sizeof(proof_input));
    wipe(proof_hex, sizeof(proof_hex));
    return error;
}

// No parameters: admits retained-link recovery; the worker waits for canonical LAN readiness.
// Exception: Missing retained identity or the original storage error is published as failure.
void startDiscovery()
{
    std::lock_guard<std::mutex> guard(s_mutex);
    s_pending = Command::None;
    if ((!s_link_present && !s_candidate_present) || s_storage_error != ESP_OK) {
        const esp_err_t error = s_storage_error != ESP_OK ? s_storage_error : ESP_ERR_INVALID_STATE;
        ESP_LOGE(kTag, "CCP discovery rejected: retained=%u candidate=%u storage=%s (%s)",
                 s_link_present, s_candidate_present, esp_err_to_name(s_storage_error), esp_err_to_name(error));
        publishLocked(State::Failed, error);
        return;
    }
    s_last_ready_at_us = 0;
    s_finds_since_ready = 0;
    s_next_find_at_us = 0;
    s_link_snapshot.ready_at_us = 0;
    s_link_snapshot.peer_ip_address[0] = '\0';
    wipe(s_find_nonce, sizeof(s_find_nonce));
    s_activity_received_for_nonce = false;
    s_technical_received_for_nonce = false;
    s_weekly_limit_exchange = WeeklyLimitExchange::Idle;
    s_voucher_exchange = VoucherExchange::Idle;
    s_allowance_capability = AllowanceCapability::Subscription;
    s_account_received_for_nonce = false;
    const auto inbox_error = invalidateInboxLocked(false);
    if (inbox_error != ESP_OK) ESP_LOGW(kTag, "CCP inbox invalidation failed (%s)", esp_err_to_name(inbox_error));
    publishLocked(State::Discovering, ESP_OK);
    ESP_LOGI(kTag, "CCP reconnect admitted with retained pairing; code window stays closed");
}

// response: Authenticated READY whose nonce still owns the current discovery request.
// source: Observed PC endpoint receiving the durable-device commit acknowledgement.
// profile: True only for a READY bound to a signed profile=2 FIND.
// Exception: Returns the original encoding, HMAC or transport failure; requires s_mutex ownership.
esp_err_t sendCommittedLocked(const ReadyResponse &response, const sockaddr_in &source, bool profile)
{
    // A retained candidate is insufficient proof. Only the read-back active
    // record may acknowledge commit, including every retry after an ACK loss.
    if (!s_link_present || s_candidate_present) {
        return ESP_ERR_INVALID_STATE;
    }
    auto &proof_input = s_event_proof_input;
    auto &payload = s_event_ack_packet;
#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
    constexpr unsigned companion = 1;
#else
    constexpr unsigned companion = 0;
#endif
    constexpr unsigned clock = 1; // This transport compiles the authenticated CLOCK read/set handler.
    const unsigned name = s_name_executor != nullptr;
    const unsigned offset = s_inbox_offset;
    uint8_t proof[32]{};
    char proof_hex[65]{};
    const int input_length = profile
        ? std::snprintf(proof_input, sizeof(proof_input),
            "committed-profile-v2|%s|%s|%s|%s|%s|%s|2|%u|%u|%u|%u|%s", response.device_id, response.pc_id,
            response.nonce, response.challenge, response.address, response.port, companion, clock, name, offset, s_inbox_dismiss)
        : std::snprintf(proof_input, sizeof(proof_input), "committed-v2|%s|%s|%s|%s|%s|%s",
            response.device_id, response.pc_id, response.nonce, response.challenge, response.address, response.port);
    esp_err_t error = input_length > 0 && static_cast<size_t>(input_length) < sizeof(proof_input)
        ? hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), proof_input, proof)
        : ESP_ERR_INVALID_SIZE;
    if (error == ESP_OK) {
        error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
    }
    if (error == ESP_OK) {
        const int length = profile
            ? std::snprintf(payload, sizeof(payload),
                "CCP1|COMMITTED|device=%s|pc=%s|nonce=%s|challenge=%s|address=%s|port=%s"
                "|profile=2|companion=%u|clock=%u|name=%u|offset=%u|dismiss=%s|proof=%s",
                response.device_id, response.pc_id, response.nonce, response.challenge,
                response.address, response.port, companion, clock, name, offset, s_inbox_dismiss, proof_hex)
            : std::snprintf(payload, sizeof(payload),
                "CCP1|COMMITTED|device=%s|pc=%s|nonce=%s|challenge=%s|address=%s|port=%s|proof=%s",
                response.device_id, response.pc_id, response.nonce, response.challenge,
                response.address, response.port, proof_hex);
        error = length > 0 && static_cast<size_t>(length) < sizeof(payload)
            ? sendDatagram(payload, source.sin_addr, ntohs(source.sin_port), "CCP COMMITTED")
            : ESP_ERR_INVALID_SIZE;
    }
    wipe(proof_input, sizeof(proof_input));
    wipe(proof, sizeof(proof));
    wipe(proof_hex, sizeof(proof_hex));
    wipe(payload, sizeof(payload));
    return error;
}

#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
// response: Authenticated READY for the current durable association and nonce.
// source: Exact responder endpoint receiving this optional signed capability.
// Exception: Returns the original HMAC, encoding or network error.
esp_err_t sendPcAlertCapabilityLocked(const ReadyResponse &response, const sockaddr_in &source)
{
    char input[160]{};
    const int length = std::snprintf(input, sizeof(input), "pc-alert-cap-v1|%s|%s|%s|1",
        response.device_id, response.pc_id, response.nonce);
    uint8_t proof[32]{};
    esp_err_t error = length > 0 && static_cast<size_t>(length) < sizeof(input)
        ? hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), input, proof)
        : ESP_ERR_INVALID_SIZE;
    char proof_hex[65]{};
    if (error == ESP_OK) error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
    char packet[320]{};
    const int packet_length = std::snprintf(packet, sizeof(packet),
        "CCP1|PCALERTCAP|device=%s|pc=%s|nonce=%s|cap=1|proof=%s",
        response.device_id, response.pc_id, response.nonce, proof_hex);
    if (error == ESP_OK) {
        error = packet_length > 0 && static_cast<size_t>(packet_length) < sizeof(packet)
            ? sendDatagram(packet, source.sin_addr, ntohs(source.sin_port), "CCP PCALERTCAP")
            : ESP_ERR_INVALID_SIZE;
    }
    wipe(input, sizeof(input));
    wipe(proof, sizeof(proof));
    wipe(proof_hex, sizeof(proof_hex));
    wipe(packet, sizeof(packet));
    return error;
}

// response: Just-authenticated active READY, retaining the unchanged base FIND contract.
// source: Exact responder endpoint receiving the signed optional Debug capability.
// Exception: Returns real crypto/encoding/send errors; this optional failure is logged independently.
esp_err_t sendDebugCapabilityLocked(const ReadyResponse &response, const sockaddr_in &source)
{
    char input[160]{};
    const int length = std::snprintf(input, sizeof(input), "debug-cap|%s|%s|%s|1",
        response.device_id, response.pc_id, response.nonce);
    uint8_t proof[32]{};
    esp_err_t error = length > 0 && static_cast<size_t>(length) < sizeof(input)
        ? hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), input, proof)
        : ESP_ERR_INVALID_SIZE;
    char proof_hex[65]{};
    if (error == ESP_OK) {
        error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
    }
    char packet[320]{};
    const int packet_length = std::snprintf(packet, sizeof(packet),
        "CCP1|DEBUGCAP|device=%s|pc=%s|nonce=%s|debug=1|proof=%s",
        response.device_id, response.pc_id, response.nonce, proof_hex);
    if (error == ESP_OK) {
        error = packet_length > 0 && static_cast<size_t>(packet_length) < sizeof(packet)
            ? sendDatagram(packet, source.sin_addr, ntohs(source.sin_port), "CCP DEBUGCAP")
            : ESP_ERR_INVALID_SIZE;
    }
    wipe(proof, sizeof(proof));
    return error;
}

// response: Just-authenticated active READY, retaining the unchanged base FIND contract.
// source: Exact responder endpoint receiving the signed optional animation capability.
// Exception: Returns real crypto/encoding/send errors; this optional failure is logged independently.
esp_err_t sendAnimationCapabilityLocked(const ReadyResponse &response, const sockaddr_in &source)
{
    char input[160]{};
    const int length = std::snprintf(input, sizeof(input), "anim-cap|%s|%s|%s|1",
        response.device_id, response.pc_id, response.nonce);
    uint8_t proof[32]{};
    esp_err_t error = length > 0 && static_cast<size_t>(length) < sizeof(input)
        ? hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), input, proof)
        : ESP_ERR_INVALID_SIZE;
    char proof_hex[65]{};
    if (error == ESP_OK) {
        error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
    }
    char packet[320]{};
    const int packet_length = std::snprintf(packet, sizeof(packet),
        "CCP1|ANIMCAP|device=%s|pc=%s|nonce=%s|animation=1|proof=%s",
        response.device_id, response.pc_id, response.nonce, proof_hex);
    if (error == ESP_OK) {
        error = packet_length > 0 && static_cast<size_t>(packet_length) < sizeof(packet)
            ? sendDatagram(packet, source.sin_addr, ntohs(source.sin_port), "CCP ANIMCAP")
            : ESP_ERR_INVALID_SIZE;
    }
    wipe(proof, sizeof(proof));
    return error;
}
#endif

// response: Just-authenticated READY receiving the optional durable clock capability.
// source: Exact authenticated PC endpoint.
// Exception: Returns original settings/identity/crypto/transport failures without changing clock preferences.
esp_err_t sendClockCapability(const ReadyResponse &response, const sockaddr_in &source)
{
    LUNASHELL::ClockPreferences preferences;
    bool initialized = false;
    // Settings I/O may wait for its internal executor; the socket state mutex is not held.
    esp_err_t error = LUNASHELL::read_remote_clock_preferences(preferences, initialized);
    if (error != ESP_OK) {
        return error;
    }
    std::lock_guard<std::mutex> guard(s_mutex);
    if (!s_link_present || s_candidate_present || s_pending != Command::None ||
        s_link_snapshot.state != State::Connected ||
        std::strcmp(response.nonce, s_ready_nonce) != 0 ||
        std::strcmp(response.pc_id, s_link_snapshot.paired_pc_id) != 0) {
        return ESP_ERR_INVALID_STATE;
    }
    // Only the CCP worker uses these component-owned buffers, sequentially with
    // EVENT/ACK processing; capability replies cannot nest another packet owner.
    auto &input = s_event_proof_input;
    const int length = std::snprintf(input, sizeof(input), "clock-cap|%s|%s|%s|2|%u",
        response.device_id, response.pc_id, response.nonce, static_cast<unsigned>(initialized));
    uint8_t proof[32]{};
    error = length > 0 && static_cast<size_t>(length) < sizeof(input)
        ? hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), input, proof)
        : ESP_ERR_INVALID_SIZE;
    char proof_hex[65]{};
    if (error == ESP_OK) {
        error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
    }
    auto &packet = s_event_ack_packet;
    const int packet_length = std::snprintf(packet, sizeof(packet),
        "CCP1|CLOCKCAP|device=%s|pc=%s|nonce=%s|clock=2|initialized=%u|proof=%s",
        response.device_id, response.pc_id, response.nonce, static_cast<unsigned>(initialized), proof_hex);
    if (error == ESP_OK) {
        error = packet_length > 0 && static_cast<size_t>(packet_length) < sizeof(packet)
            ? sendDatagram(packet, source.sin_addr, ntohs(source.sin_port), "CCP CLOCKCAP")
            : ESP_ERR_INVALID_SIZE;
    }
    wipe(proof, sizeof(proof));
    wipe(input, sizeof(input));
    wipe(packet, sizeof(packet));
    return error;
}

// manual: Distinguishes an explicit action from connection-triggered synchronization.
// Exception: Returns the real link, busy, or publication failure. Caller holds s_mutex.
esp_err_t queuePcTimeLocked(bool manual)
{
    const auto now = esp_timer_get_time();
    if (s_pc_time.queued || s_pc_time.waiting || s_pc_time.applying || !s_link_present || s_candidate_present ||
        s_pending != Command::None || s_storage_error != ESP_OK ||
        !LUNASHELL::codex_presence::ready_current(s_link_snapshot, now)) return ESP_ERR_INVALID_STATE;
    s_pc_time.queued = true;
    s_pc_time.manual = manual;
    s_pc_time.transient_send_retries = 0;
    s_pc_time.retry_at_us = 0;
    s_link_snapshot.pc_time_state = LUNASHELL::PcTimeSyncState::Pending;
    s_link_snapshot.pc_time_error = ESP_OK;
    const auto error = publishLinkObservationLocked();
    if (error != ESP_OK) {
        s_pc_time.queued = false;
        s_link_snapshot.pc_time_state = LUNASHELL::PcTimeSyncState::Failed;
        s_link_snapshot.pc_time_error = error;
    }
    return error;
}

// No parameters: send a queued request, retry unadmitted resource failures, or expire its response.
void maintainPcTime()
{
    std::lock_guard<std::mutex> guard(s_mutex);
    const auto now = esp_timer_get_time();
    if (s_pc_time.waiting && (now < s_pc_time.issued_at_us || now >= s_pc_time.deadline_us ||
        s_link_snapshot.attempt_id != s_pc_time.attempt || !s_link_present ||
        s_link_snapshot.state != State::Connected || std::strcmp(s_pc_time.address, s_link_snapshot.peer_ip_address) != 0)) {
        s_pc_time.waiting = false;
        s_link_snapshot.pc_time_state = LUNASHELL::PcTimeSyncState::Failed;
        const auto reason = now >= s_pc_time.issued_at_us && now >= s_pc_time.deadline_us
            ? ESP_ERR_TIMEOUT : ESP_ERR_INVALID_STATE;
        s_link_snapshot.pc_time_error = reason;
        const auto publication_error = publishLinkObservationLocked();
        ESP_LOGW(kTag, "CCP PC time request ended (%s)", esp_err_to_name(reason));
        if (publication_error != ESP_OK) {
            ESP_LOGE(kTag, "CCP PC time failure publication failed (%s)", esp_err_to_name(publication_error));
        }
    }
    if (!s_pc_time.queued || now < s_pc_time.retry_at_us) return;
    s_pc_time.queued = false;
    esp_err_t error = ESP_OK;
    if (!s_link_present || s_candidate_present || s_pending != Command::None ||
        !LUNASHELL::codex_presence::ready_current(s_link_snapshot, now)) error = ESP_ERR_INVALID_STATE;
    uint8_t random_id[16]{};
    if (error == ESP_OK) {
        esp_fill_random(random_id, sizeof(random_id));
        error = encodeHex(random_id, sizeof(random_id), s_pc_time.id, sizeof(s_pc_time.id));
    }
    wipe(random_id, sizeof(random_id));
    const char *mode = s_pc_time.manual ? "manual" : "auto";
    std::memcpy(s_pc_time.nonce, s_ready_nonce, sizeof(s_pc_time.nonce));
    std::memcpy(s_pc_time.address, s_link_snapshot.peer_ip_address, sizeof(s_pc_time.address));
    s_pc_time.attempt = s_link_snapshot.attempt_id;
    auto &input = s_event_proof_input;
    const int input_length = std::snprintf(input, sizeof(input), "time-req|%s|%s|%s|%s|%s",
        s_link_snapshot.device_id, s_link_snapshot.paired_pc_id, s_pc_time.nonce, s_pc_time.id, mode);
    uint8_t proof[32]{};
    if (error == ESP_OK) error = input_length > 0 && static_cast<size_t>(input_length) < sizeof(input)
        ? hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), input, proof) : ESP_ERR_INVALID_SIZE;
    char proof_hex[65]{};
    if (error == ESP_OK) error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
    auto &packet = s_event_ack_packet;
    const int packet_length = std::snprintf(packet, sizeof(packet),
        "CCP1|TIMEREQ|device=%s|pc=%s|nonce=%s|id=%s|mode=%s|proof=%s",
        s_link_snapshot.device_id, s_link_snapshot.paired_pc_id, s_pc_time.nonce, s_pc_time.id, mode, proof_hex);
    in_addr address{};
    if (error == ESP_OK && (packet_length <= 0 || static_cast<size_t>(packet_length) >= sizeof(packet)))
        error = ESP_ERR_INVALID_SIZE;
    if (error == ESP_OK && inet_pton(AF_INET, s_pc_time.address, &address) != 1) error = ESP_ERR_INVALID_STATE;
    int socket_error = 0;
    if (error == ESP_OK) error = sendDatagram(packet, address, kPluginPort, "CCP TIMEREQ", &socket_error);
    wipe(proof, sizeof(proof));
    wipe(proof_hex, sizeof(proof_hex));
    wipe(input, sizeof(input));
    wipe(packet, sizeof(packet));
    if (error == ESP_OK) {
        s_pc_time.waiting = true;
        s_pc_time.issued_at_us = now;
        s_pc_time.deadline_us = now + 4000000;
    } else if ((socket_error == ENOMEM || socket_error == ENOBUFS || socket_error == EAGAIN) &&
               s_pc_time.transient_send_retries < 4U) {
        // A negative sendto result proves the datagram was not handed to UDP.
        // Retry bounded resource pressure without blocking the socket owner.
        ++s_pc_time.transient_send_retries;
        s_pc_time.retry_at_us = now + 250000;
        s_pc_time.queued = true;
        ESP_LOGW(kTag, "CCP PC time send deferred: errno=%d retry=%u/4", socket_error,
                 static_cast<unsigned>(s_pc_time.transient_send_retries));
    } else {
        s_link_snapshot.pc_time_state = LUNASHELL::PcTimeSyncState::Failed;
        s_link_snapshot.pc_time_error = error;
        (void)publishLinkObservationLocked();
        ESP_LOGE(kTag, "CCP PC time request failed (%s)", esp_err_to_name(error));
    }
}

// response: Authenticated READY challenge; name preferences require a registered settings owner.
// source: Exact current PC endpoint; no guessed return address is admitted.
// Exception: Returns real state, crypto or send failure; performs no profile reads or writes.
esp_err_t sendNameCapability(const ReadyResponse &response, const sockaddr_in &source)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (s_name_executor == nullptr || !s_link_present || s_candidate_present || s_pending != Command::None ||
        s_link_snapshot.state != State::Connected || std::strcmp(response.nonce, s_ready_nonce) != 0 ||
        std::strcmp(response.pc_id, s_link_snapshot.paired_pc_id) != 0) {
        return ESP_ERR_INVALID_STATE;
    }
    auto &input = s_event_proof_input;
    const int length = std::snprintf(input, sizeof(input), "name-cap|%s|%s|%s|1",
        response.device_id, response.pc_id, response.nonce);
    uint8_t proof[32]{};
    esp_err_t error = length > 0 && static_cast<size_t>(length) < sizeof(input)
        ? hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), input, proof) : ESP_ERR_INVALID_SIZE;
    char proof_hex[65]{};
    if (error == ESP_OK) {
        error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
    }
    auto &packet = s_event_ack_packet;
    const int packet_length = std::snprintf(packet, sizeof(packet),
        "CCP1|NAMECAP|device=%s|pc=%s|nonce=%s|name=1|proof=%s",
        response.device_id, response.pc_id, response.nonce, proof_hex);
    if (error == ESP_OK) {
        error = packet_length > 0 && static_cast<size_t>(packet_length) < sizeof(packet)
            ? sendDatagram(packet, source.sin_addr, ntohs(source.sin_port), "CCP NAMECAP") : ESP_ERR_INVALID_SIZE;
    }
    wipe(proof, sizeof(proof));
    wipe(input, sizeof(input));
    wipe(packet, sizeof(packet));
    return error;
}

// response: Current authenticated READY with a durable COMMITTED exchange.
// source: Observed endpoint of the active association.
// Exception: Returns the original encoding, HMAC or transport error under s_mutex.
esp_err_t sendInboxCapabilityLocked(const ReadyResponse &response, const sockaddr_in &source)
{
    if (s_inbox_requested) return ESP_OK;
    auto &input = s_event_proof_input;
    const int size = std::snprintf(input, sizeof(input), "inbox-cap-v1|%s|%s|%s|%u|%s",
        response.device_id, response.pc_id, response.nonce, unsigned(s_inbox_offset), s_inbox_dismiss);
    uint8_t proof[32]{};
    char proof_hex[65]{};
    esp_err_t error = size > 0 && static_cast<size_t>(size) < sizeof(input)
        ? hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), input, proof)
        : ESP_ERR_INVALID_SIZE;
    if (error == ESP_OK) error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
    auto &packet = s_event_ack_packet;
    if (error == ESP_OK) {
        const int packet_size = std::snprintf(packet, sizeof(packet),
            "CCP1|INBOXCAP|device=%s|pc=%s|nonce=%s|offset=%u|dismiss=%s|proof=%s",
            response.device_id, response.pc_id, response.nonce, unsigned(s_inbox_offset),
            s_inbox_dismiss, proof_hex);
        error = packet_size > 0 && static_cast<size_t>(packet_size) < sizeof(packet)
            ? sendDatagram(packet, source.sin_addr, ntohs(source.sin_port), "CCP INBOXCAP")
            : ESP_ERR_INVALID_SIZE;
    }
    if (error == ESP_OK) {
        s_inbox_requested = true;
        s_inbox_requested_offset = s_inbox_offset;
    }
    wipe(input, sizeof(input));
    wipe(packet, sizeof(packet));
    wipe(proof, sizeof(proof));
    wipe(proof_hex, sizeof(proof_hex));
    return error;
}

enum class ObservationCapability : uint8_t { AppPresence, WeeklyLimit, Vouchers };
char s_counter_retry_nonce[33]{};
sockaddr_in s_counter_retry_source{};
int64_t s_counter_retry_at_us = 0;
unsigned s_counter_retries = 0;

// source: Authenticated READY endpoint for this poll.
// part: "ready2" advertises all receipts; a packet's part confirms successful publication by its snapshot owner.
// packet_proof: Exact authenticated published packet tag, or "-" for the capability.
// Exception: Returns the original HMAC, encoding or UDP error. The CCP worker holds s_mutex.
esp_err_t sendProjectionReceiptLocked(const sockaddr_in &source, const char *part, const char *packet_proof)
{
    auto &input = s_event_proof_input;
    const int length = std::snprintf(input, sizeof(input), "projection-ack-v1|%s|%s|%s|%s|%s",
        s_link_snapshot.device_id, s_link_snapshot.paired_pc_id, s_ready_nonce, part, packet_proof);
    uint8_t tag[32]{};
    char tag_hex[65]{};
    esp_err_t error = length > 0 && static_cast<size_t>(length) < sizeof(input)
        ? hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), input, tag) : ESP_ERR_INVALID_SIZE;
    if (error == ESP_OK) error = encodeHex(tag, sizeof(tag), tag_hex, sizeof(tag_hex));
    if (error == ESP_OK) {
        auto &packet = s_event_ack_packet;
        const int size = std::snprintf(packet, sizeof(packet),
            "CCP1|PROJACK|device=%s|pc=%s|nonce=%s|part=%s|proof=%s", s_link_snapshot.device_id,
            s_link_snapshot.paired_pc_id, s_ready_nonce, part, tag_hex);
        error = size > 0 && static_cast<size_t>(size) < sizeof(packet)
            ? sendDatagram(packet, source.sin_addr, ntohs(source.sin_port), "CCP PROJACK") : ESP_ERR_INVALID_SIZE;
        wipe(packet, sizeof(packet));
    }
    wipe(input, sizeof(input));
    wipe(tag, sizeof(tag));
    wipe(tag_hex, sizeof(tag_hex));
    return error;
}

// nonce: Authenticated current READY nonce after the device sends COMMITTED.
// source: Observed PC endpoint; the fixed plugin port is checked during READY admission.
// capability: Selects the optional account or app-presence request and its HMAC domain.
// retry: Bounded retransmission of the same request. Keep the first send time and any accepted counters.
// Exception: Returns the original state, HMAC, encoding or send error; caller holds s_mutex.
esp_err_t sendObservationCapabilityLocked(const char *nonce, const sockaddr_in &source,
                                          ObservationCapability capability, bool retry = false)
{
    if (!s_link_present || s_candidate_present || s_pending != Command::None ||
        s_link_snapshot.state != State::Connected || std::strcmp(nonce, s_ready_nonce) != 0) {
        return ESP_ERR_INVALID_STATE;
    }
    const bool weekly = capability == ObservationCapability::WeeklyLimit;
    const bool vouchers = capability == ObservationCapability::Vouchers;
    const bool allowance = weekly || vouchers;
    if (!retry && ((weekly && s_weekly_limit_exchange != WeeklyLimitExchange::Idle) ||
                   (vouchers && s_voucher_exchange != VoucherExchange::Idle))) {
        return ESP_OK;
    }
    unsigned version = 1U;
    if (vouchers) {
        version = 4U;
    } else if (weekly) {
        version = static_cast<unsigned>(s_allowance_capability);
    }
    auto &input = s_event_proof_input;
    uint8_t proof[32]{};
    char proof_hex[65]{};
    const int length = std::snprintf(input, sizeof(input), "%s|%s|%s|%s|%u",
        allowance ? "allowance-cap-v1" : "app-cap-v1", s_link_snapshot.device_id, s_link_snapshot.paired_pc_id, nonce,
        version);
    esp_err_t error = length > 0 && static_cast<size_t>(length) < sizeof(input)
        ? hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), input, proof)
        : ESP_ERR_INVALID_SIZE;
    if (error == ESP_OK) {
        error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
    }
    auto &packet = s_event_ack_packet;
    const char *kind = vouchers ? "VOUCHERCAP" : "APPCAP";
    if (weekly) {
        switch (s_allowance_capability) {
        case AllowanceCapability::Legacy: kind = "ALLOWANCECAP"; break;
        case AllowanceCapability::ExtendedDays: kind = "ALLOWANCECAP2"; break;
        case AllowanceCapability::Subscription: kind = "ALLOWANCECAP3"; break;
        }
    }
    const int packet_length = std::snprintf(packet, sizeof(packet),
        "CCP1|%s|device=%s|pc=%s|nonce=%s|%s=%u|proof=%s",
        kind, s_link_snapshot.device_id, s_link_snapshot.paired_pc_id, nonce, allowance ? "allowance" : "app", version, proof_hex);
    if (error == ESP_OK) {
        error = packet_length > 0 && static_cast<size_t>(packet_length) < sizeof(packet)
            ? sendDatagram(packet, source.sin_addr, ntohs(source.sin_port),
                kind) : ESP_ERR_INVALID_SIZE;
    }
    if (error == ESP_OK && weekly && s_weekly_limit_exchange == WeeklyLimitExchange::Idle) {
        s_weekly_limit_exchange = WeeklyLimitExchange::Requested;
        s_allowance_requested_at_us = esp_timer_get_time();
    }
    if (error == ESP_OK && vouchers && s_voucher_exchange == VoucherExchange::Idle) {
        s_voucher_exchange = VoucherExchange::Requested;
        s_vouchers_requested_at_us = esp_timer_get_time();
    }
    wipe(input, sizeof(input));
    wipe(proof, sizeof(proof));
    wipe(proof_hex, sizeof(proof_hex));
    wipe(packet, sizeof(packet));
    return error;
}

// response: Canonical READY message candidate.
// source: Observed responder address.
// Exception: Returns identity, proof, crypto, superseded-command, persistence or acknowledgement errors.
esp_err_t acceptReady(const ReadyResponse &response, const sockaddr_in &source)
{
    const int64_t received_at = esp_timer_get_time();
    esp_err_t optional_app_error = ESP_OK;
    esp_err_t optional_weekly_limit_error = ESP_OK;
    esp_err_t optional_voucher_error = ESP_OK;
    bool profile = false;
    if (ntohs(source.sin_port) != kPluginPort) {
        return ESP_ERR_INVALID_ARG;
    }
    const esp_err_t connectivity_error =
        LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(s_ready_connectivity);
    if (connectivity_error != ESP_OK) {
        return connectivity_error;
    }
    // A relay must not turn Cody into a signing oracle for an attacker's socket endpoint.
    if (!wifiOnline(s_ready_connectivity) ||
        std::strcmp(response.address, s_ready_connectivity.radios.wifi.ip_address) != 0 ||
        std::strcmp(response.port, "42117") != 0) {
        return ESP_ERR_INVALID_STATE;
    }
    char device_id[13]{};
    char pc_id[33]{};
    char nonce_hex[33]{};
    uint8_t link_key[32]{};
    uint8_t nonce[16]{};
    {
        std::lock_guard<std::mutex> guard(s_mutex);
        if ((!s_link_present && !s_candidate_present) || s_pending != Command::None ||
            (s_link_snapshot.state != State::Discovering &&
             s_link_snapshot.state != State::Connected)) {
            return ESP_ERR_INVALID_STATE;
        }
        std::memcpy(device_id, s_link_snapshot.device_id, sizeof(device_id));
        const auto &record = s_candidate_present ? s_candidate_link : s_persisted_link;
        const esp_err_t identity_error = encodeHex(record.pc_id, sizeof(record.pc_id), pc_id, sizeof(pc_id));
        if (identity_error != ESP_OK) {
            ESP_LOGE(kTag, "CCP READY PC identity encoding failed (%s)", esp_err_to_name(identity_error));
            return identity_error;
        }
        std::memcpy(link_key, record.link_key, sizeof(link_key));
        std::memcpy(nonce, s_find_nonce, sizeof(nonce));
        profile = s_find_profile;
    }
    esp_err_t error = encodeHex(nonce, sizeof(nonce), nonce_hex, sizeof(nonce_hex));
    if (error == ESP_OK &&
        (std::strcmp(response.device_id, device_id) != 0 ||
         std::strcmp(response.pc_id, pc_id) != 0 ||
         std::strcmp(response.nonce, nonce_hex) != 0)) {
        error = ESP_ERR_INVALID_STATE;
    }
    char proof_input[192]{};
    const int input_length = error == ESP_OK
        ? std::snprintf(
            proof_input,
            sizeof(proof_input),
            "ready-v2|%s|%s|%s|%s|%s|%s",
            device_id,
            pc_id,
            nonce_hex,
            response.challenge,
            response.address,
            response.port
        )
        : -1;
    uint8_t expected_proof[32]{};
    uint8_t received_proof[32]{};
    if (error == ESP_OK) {
        error = input_length > 0 && static_cast<size_t>(input_length) < sizeof(proof_input)
            ? hmacSha256(link_key, sizeof(link_key), proof_input, expected_proof)
            : ESP_ERR_INVALID_SIZE;
    }
    if (error == ESP_OK) {
        error = decodeHex(response.proof, received_proof, sizeof(received_proof));
    }
    if (error == ESP_OK &&
        !constantTimeEqual(expected_proof, received_proof, sizeof(expected_proof))) {
        error = ESP_ERR_INVALID_CRC;
    }
    if (error == ESP_OK && !s_find_exchange.current(received_at)) error = ESP_ERR_TIMEOUT;
    // A repeated response can retry an explicitly failed COMMITTED. A completed exchange
    // must not renew liveness or publish capabilities twice, even with UDP duplication.
    const bool already_committed = error == ESP_OK && s_find_exchange.committed;
    if (!already_committed && error == ESP_OK) {
        char peer_address[16]{};
        if (inet_ntop(AF_INET, &source.sin_addr, peer_address, sizeof(peer_address)) == nullptr) {
            error = ESP_FAIL;
        } else {
            std::lock_guard<std::mutex> guard(s_mutex);
            // Proof computation releases the lock. A newer user command owns
            // the state even if this older READY was cryptographically valid.
            if (s_pending != Command::None ||
                (s_link_snapshot.state != State::Discovering && s_link_snapshot.state != State::Connected) ||
                !constantTimeEqual(nonce, s_find_nonce, sizeof(nonce)) ||
                (s_find_exchange.ready && std::strcmp(s_link_snapshot.peer_ip_address, peer_address) != 0)) {
                error = ESP_ERR_INVALID_STATE;
            } else {
                if (s_candidate_present) {
                    // A fresh candidate-key READY proves the PC retained its side
                    // even when a reboot interrupted the original CONFIRM exchange.
                    error = commitCandidateLocked();
                }
                if (error == ESP_OK) {
                    const bool newly_connected = s_link_snapshot.state != State::Connected;
                    const uint32_t find_count = s_finds_since_ready;
                    if (!s_find_exchange.ready) {
                        if (s_find_exchange.retransmitted && s_find_ready_after_retry != UINT32_MAX) ++s_find_ready_after_retry;
                        s_find_exchange.ready = true;
                        wipe(&s_find_retry, sizeof(s_find_retry));
                        s_finds_since_ready = 0;
                        s_last_ready_at_us = received_at;
                    }
                    if (std::strcmp(s_ready_nonce, response.nonce) != 0) {
                        s_app_sequence = 0;
                    }
                    std::memcpy(s_ready_nonce, response.nonce, sizeof(s_ready_nonce));
                    s_link_snapshot.ready_at_us = s_last_ready_at_us;
                    std::memcpy(s_link_snapshot.peer_ip_address, peer_address,
                                sizeof(s_link_snapshot.peer_ip_address));
                    error = sendCommittedLocked(response, source, profile);
                    s_find_exchange.committed = error == ESP_OK;
                    // READY still proves liveness if the outbound ACK fails;
                    // retain the real error and retry COMMITTED on the next READY.
                    publishLocked(State::Connected, error);
                    if (error == ESP_OK && profile) {
                        // The authenticated broker retries missing projections until their individual receipts.
                        // A duplicate READY cannot reset an already-applied observation within this nonce.
                        s_counter_retry_at_us = 0;
                        s_allowance_capability = AllowanceCapability::Subscription;
                        if (s_weekly_limit_exchange == WeeklyLimitExchange::Idle) {
                            s_weekly_limit_exchange = WeeklyLimitExchange::Requested;
                            s_allowance_requested_at_us = s_last_ready_at_us;
                        }
                        if (s_voucher_exchange == VoucherExchange::Idle) {
                            s_voucher_exchange = VoucherExchange::Requested;
                            s_vouchers_requested_at_us = s_last_ready_at_us;
                        }
                        s_inbox_requested = true;
                        s_inbox_requested_offset = s_inbox_offset;
                    } else if (error == ESP_OK) {
                        if (std::strcmp(s_counter_retry_nonce, response.nonce) != 0) {
                            std::memcpy(s_counter_retry_nonce, response.nonce, sizeof(s_counter_retry_nonce));
                            s_counter_retry_source = source;
                            s_counter_retry_at_us = s_last_ready_at_us + 350000;
                            s_counter_retries = 0;
                        }
                        const auto receipt_error = sendProjectionReceiptLocked(source, "ready2", "-");
                        if (receipt_error != ESP_OK) {
                            ESP_LOGW(kTag, "Projection receipt capability failed (%s)", esp_err_to_name(receipt_error));
                        }
#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
                        const auto alert_error = sendPcAlertCapabilityLocked(response, source);
                        if (alert_error != ESP_OK) {
                            ESP_LOGW(kTag, "Optional CCP PC alert capability failed (%s)", esp_err_to_name(alert_error));
                        }
                        s_pc_alert_retry_ready = response;
                        s_pc_alert_retry_source = source;
                        s_pc_alert_retries = 0;
                        s_pc_alert_retry_due_us = esp_timer_get_time() + 250000;
                        s_pc_alert_retry_pending = true;
                        s_pc_alert_inbox_deferred = true;
                        s_pc_alert_inbox_due_us = esp_timer_get_time() + 1600000;
#else
                        const auto inbox_error = sendInboxCapabilityLocked(response, source);
                        if (inbox_error != ESP_OK) {
                            ESP_LOGW(kTag, "Optional CCP inbox capability failed (%s)", esp_err_to_name(inbox_error));
                        }
#endif
                        const esp_err_t app_error = sendObservationCapabilityLocked(response.nonce, source,
                            ObservationCapability::AppPresence);
                        if (app_error != ESP_OK) {
                            // Optional app metadata cannot change LAN or chat truth.
                            LUNASHELL::codex_presence::invalidate(s_link_snapshot.app_presence, app_error);
                            const esp_err_t publication_error = publishLinkObservationLocked();
                            ESP_LOGE(kTag, "Optional CCP app capability failed (%s)", esp_err_to_name(app_error));
                            optional_app_error = publication_error != ESP_OK ? publication_error : app_error;
                        }
                        const esp_err_t allowance_error = sendObservationCapabilityLocked(response.nonce, source,
                            ObservationCapability::WeeklyLimit);
                        if (allowance_error != ESP_OK) {
                            LUNASHELL::CodexWeeklyLimitSnapshot unavailable;
                            unavailable.last_attempt_at_us = esp_timer_get_time();
                            unavailable.last_error = allowance_error;
                            unavailable.health = LUNASHELL::DeviceHealth::Degraded;
                            const esp_err_t publication_error =
                                LUNASHELL::DeviceSnapshotService::instance().reportCodexWeeklyLimit(unavailable);
                            s_account_candidate = {};
                            static_cast<LUNASHELL::ComponentSnapshot &>(s_account_candidate) = unavailable;
                            const esp_err_t account_error =
                                LUNASHELL::DeviceSnapshotService::instance().reportCodexAccount(s_account_candidate, {});
                            ESP_LOGE(kTag, "Optional CCP allowance capability failed (%s)",
                                esp_err_to_name(allowance_error));
                            optional_weekly_limit_error = publication_error != ESP_OK ? publication_error :
                                account_error != ESP_OK ? account_error : allowance_error;
                        }
                        const esp_err_t voucher_error = sendObservationCapabilityLocked(response.nonce, source,
                            ObservationCapability::Vouchers);
                        if (voucher_error != ESP_OK) {
                            s_voucher_candidate = {};
                            s_voucher_candidate.last_attempt_at_us = esp_timer_get_time();
                            s_voucher_candidate.last_error = voucher_error;
                            s_voucher_candidate.health = LUNASHELL::DeviceHealth::Degraded;
                            const esp_err_t publication_error =
                                LUNASHELL::DeviceSnapshotService::instance().reportCodexVouchers(s_voucher_candidate);
                            ESP_LOGE(kTag, "Optional CCP voucher capability failed (%s)",
                                esp_err_to_name(voucher_error));
                            optional_voucher_error = publication_error != ESP_OK ? publication_error : voucher_error;
                        }
                    }
                    if (newly_connected) {
                        ESP_LOGI(kTag, "CCP peer authenticated: find_sent=%lu profile=%u retries_sent=%lu ready_after_retry=%lu",
                                 static_cast<unsigned long>(find_count), profile ? 2U : 0U,
                                 static_cast<unsigned long>(s_find_retries_sent), static_cast<unsigned long>(s_find_ready_after_retry));
                    }
#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
                    if (!profile && error == ESP_OK) {
                        const esp_err_t animation_error = sendAnimationCapabilityLocked(response, source);
                        if (animation_error != ESP_OK) {
                            ESP_LOGE(kTag, "Optional CCP animation capability failed (%s)", esp_err_to_name(animation_error));
                        }
                        const esp_err_t debug_error = sendDebugCapabilityLocked(response, source);
                        if (debug_error != ESP_OK) {
                            s_debug_screen.result = debug_error;
                            publishLocked(State::Connected, debug_error);
                            ESP_LOGE(kTag, "Optional CCP Debug capability failed (%s)", esp_err_to_name(debug_error));
                        }
                    }
#endif
                } else {
                    publishLocked(State::Failed, error);
                }
            }
        }
    }
    wipe(link_key, sizeof(link_key));
    wipe(nonce, sizeof(nonce));
    wipe(expected_proof, sizeof(expected_proof));
    wipe(received_proof, sizeof(received_proof));
    wipe(proof_input, sizeof(proof_input));
    if (!already_committed && error == ESP_OK && !profile) {
        const esp_err_t clock_error = sendClockCapability(response, source);
        if (clock_error != ESP_OK) {
            ESP_LOGE(kTag, "Optional CCP clock capability failed (%s)", esp_err_to_name(clock_error));
        }
        const esp_err_t name_error = sendNameCapability(response, source);
        if (name_error != ESP_OK) {
            ESP_LOGE(kTag, "Optional CCP name capability failed (%s)", esp_err_to_name(name_error));
        }
        error = optional_app_error;
        if (error == ESP_OK) {
            error = optional_weekly_limit_error;
        }
        if (error == ESP_OK) {
            error = optional_voucher_error;
        }
        if (error == ESP_OK) {
            error = clock_error != ESP_OK ? clock_error : name_error;
        }
    }
    return error;
}

// response: Authenticated bounded title, source state and original source age.
// activity: Owner-held candidate; no consumer or stack copy is introduced.
// Exception: Returns malformed content, contradictory state or unsigned age overflow.
esp_err_t decodeActivityTitle(const ActivityResponse &response, LUNASHELL::CodexActivitySnapshot &activity)
{
    if (std::strcmp(response.title_state, "current") == 0) {
        const size_t count = std::strlen(response.title);
        const size_t age_size = std::strlen(response.title_age);
        if (activity.state == LUNASHELL::CodexActivityState::None || count == 0 ||
            count % 2 != 0 || count / 2 >= sizeof(activity.title) || age_size == 0 ||
            (age_size > 1 && response.title_age[0] == '0') ||
            std::strspn(response.title_age, "0123456789") != age_size) {
            return ESP_ERR_INVALID_ARG;
        }
        uint64_t age_ms = 0;
        for (const char *digit = response.title_age; *digit != '\0'; ++digit) {
            age_ms = age_ms * 10 + static_cast<uint64_t>(*digit - '0');
        }
        if (age_ms > UINT32_MAX) {
            return ESP_ERR_INVALID_SIZE;
        }
        const esp_err_t error = decodeHex(response.title, reinterpret_cast<uint8_t *>(activity.title), count / 2);
        if (error != ESP_OK) {
            return error;
        }
        bool has_content = false;
        for (size_t index = 0; index < count / 2; ++index) {
            if (activity.title[index] < 32 || activity.title[index] > 126) {
                return ESP_ERR_INVALID_ARG;
            }
            has_content = has_content || activity.title[index] != ' ';
        }
        if (!has_content) {
            return ESP_ERR_INVALID_ARG;
        }
        activity.title_state = LUNASHELL::CodexChatTitleState::Current;
        activity.title_age_at_receive_us = age_ms * 1000;
        activity.title_error = ESP_OK;
        return ESP_OK;
    }
    if (std::strcmp(response.title, "-") != 0 || std::strcmp(response.title_age, "-") != 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (std::strcmp(response.title_state, "unavailable") == 0) {
        activity.title_state = LUNASHELL::CodexChatTitleState::Unavailable;
        activity.title_error = ESP_ERR_NOT_FOUND;
    } else if (std::strcmp(response.title_state, "unsupported") == 0) {
        activity.title_state = LUNASHELL::CodexChatTitleState::Unsupported;
        activity.title_error = ESP_ERR_NOT_SUPPORTED;
    } else if (std::strcmp(response.title_state, "error") == 0) {
        activity.title_state = LUNASHELL::CodexChatTitleState::Error;
        activity.title_error = ESP_FAIL;
    } else {
        return ESP_ERR_INVALID_ARG;
    }
    return ESP_OK;
}

enum class InboundCommand : uint8_t { Event, ReplyAck, Maintenance };
esp_err_t admitEventEnvelopeLocked(const sockaddr_in &source, const char *device, const char *pc,
                                  const char *nonce, InboundCommand command);

// response: Bounded, parsed candidate activity from the paired PC.
// source: Endpoint which completed READY for this nonce.
// Exception: Returns the original identity, replay, HMAC, encoding or state error.
esp_err_t acceptActivity(const ActivityResponse &response, const sockaddr_in &source)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    esp_err_t error = admitEventEnvelopeLocked(source, response.device_id, response.pc_id, response.nonce,
        InboundCommand::Maintenance);
    if (error != ESP_OK) return error;
    // s_mutex protects these reusable buffers; neither large schema nor HMAC text is copied onto the worker stack.
    auto &proof_input = s_event_proof_input;
    const int length = std::snprintf(proof_input, sizeof(proof_input),
        "activity-v3|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s", response.device_id, response.pc_id,
        response.nonce, response.chat_id, response.revision, response.phase, response.project, response.description,
        response.branch, response.title, response.title_state, response.title_age);
    uint8_t expected[32]{};
    uint8_t received[32]{};
    if (error == ESP_OK) {
        error = length > 0 && static_cast<size_t>(length) < sizeof(proof_input)
            ? hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), proof_input, expected)
            : ESP_ERR_INVALID_SIZE;
    }
    if (error == ESP_OK) {
        error = decodeHex(response.proof, received, sizeof(received));
    }
    if (error == ESP_OK && !constantTimeEqual(expected, received, sizeof(expected))) {
        error = ESP_ERR_INVALID_CRC;
    }
    if (s_activity_received_for_nonce) {
        if (error == ESP_OK) {
            error = std::strcmp(s_published_activity_proof, response.proof) == 0
                ? sendProjectionReceiptLocked(source, "activity", response.proof) : ESP_ERR_INVALID_STATE;
        }
        wipe(expected, sizeof(expected));
        wipe(received, sizeof(received));
        wipe(proof_input, sizeof(proof_input));
        return error;
    }
    static LUNASHELL::CodexActivitySnapshot activity{};
    activity = {};
    if (error == ESP_OK) {
        error = decodeActivityState(response.phase, activity.state);
    }
    uint8_t revision[8]{};
    if (error == ESP_OK) {
        error = decodeHex(response.revision, revision, sizeof(revision));
    }
    if (error == ESP_OK) {
        const bool no_chat = activity.state == LUNASHELL::CodexActivityState::None;
        const bool zero_chat = std::strspn(response.chat_id, "0") == 64;
        const size_t project_size = std::strlen(response.project);
        if (no_chat) {
            if (!zero_chat || std::strcmp(response.project, "-") != 0) {
                error = ESP_ERR_INVALID_ARG;
            }
        } else if (zero_chat || project_size < 2 || project_size % 2 != 0 || project_size / 2 >= sizeof(activity.project)) {
            error = ESP_ERR_INVALID_ARG;
        } else {
            error = decodeHex(response.project, reinterpret_cast<uint8_t *>(activity.project), project_size / 2);
            for (size_t index = 0; error == ESP_OK && index < project_size / 2; ++index) {
                if (activity.project[index] < 32 || activity.project[index] > 126) {
                    error = ESP_ERR_INVALID_ARG;
                }
            }
        }
    }
    if (error == ESP_OK) {
        const size_t branch_size = std::strlen(response.branch);
        if (std::strcmp(response.branch, "-") != 0) {
            if (activity.state == LUNASHELL::CodexActivityState::None || branch_size < 2 ||
                branch_size % 2 != 0 || branch_size / 2 >= sizeof(activity.branch)) {
                error = ESP_ERR_INVALID_ARG;
            } else {
                error = decodeHex(response.branch, reinterpret_cast<uint8_t *>(activity.branch), branch_size / 2);
                for (size_t index = 0; error == ESP_OK && index < branch_size / 2; ++index) {
                    if (activity.branch[index] < 32 || activity.branch[index] > 126) {
                        error = ESP_ERR_INVALID_ARG;
                    }
                }
            }
        }
    }
    if (error == ESP_OK) {
        const size_t description_size = std::strlen(response.description);
        const bool has_description = std::strcmp(response.description, "-") != 0;
        const bool working = activity.state == LUNASHELL::CodexActivityState::Working ||
            activity.state == LUNASHELL::CodexActivityState::Editing ||
            activity.state == LUNASHELL::CodexActivityState::Running;
        if (has_description && (!working || description_size < 2 || description_size % 2 != 0 ||
            description_size / 2 >= sizeof(activity.description))) {
            error = ESP_ERR_INVALID_ARG;
        } else if (has_description) {
            error = decodeHex(response.description, reinterpret_cast<uint8_t *>(activity.description), description_size / 2);
            for (size_t index = 0; error == ESP_OK && index < description_size / 2; ++index) {
                if (activity.description[index] < 32 || activity.description[index] > 126) {
                    error = ESP_ERR_INVALID_ARG;
                }
            }
        }
    }
    if (error == ESP_OK) {
        for (const uint8_t value : revision) {
            activity.revision = (activity.revision << 8U) | value;
        }
        error = decodeActivityTitle(response, activity);
    }
    if (error == ESP_OK) {
        std::memcpy(activity.chat_id, response.chat_id, sizeof(activity.chat_id));
        activity.data_valid = activity.state != LUNASHELL::CodexActivityState::Unavailable;
        activity.data_stale = !activity.data_valid;
        activity.last_error = activity.data_valid ? ESP_OK : ESP_ERR_TIMEOUT;
        activity.health = activity.data_valid ? LUNASHELL::DeviceHealth::Ready : LUNASHELL::DeviceHealth::Degraded;
        activity.last_attempt_at_us = esp_timer_get_time();
        activity.last_success_at_us = activity.data_valid ? activity.last_attempt_at_us :
            (std::strcmp(activity.chat_id, s_link_snapshot.activity.chat_id) == 0
                ? s_link_snapshot.activity.last_success_at_us : 0);
        const bool transition = s_link_snapshot.activity.last_attempt_at_us == 0 ||
            s_link_snapshot.activity.state != activity.state ||
            std::strcmp(s_link_snapshot.activity.chat_id, activity.chat_id) != 0;
        s_link_snapshot.activity = activity;
        error = publishLinkObservationLocked();
        s_activity_received_for_nonce = error == ESP_OK;
        if (s_activity_received_for_nonce) {
            std::memcpy(s_published_activity_proof, response.proof, sizeof(s_published_activity_proof));
            error = sendProjectionReceiptLocked(source, "activity", response.proof);
        }
        if (transition && error == ESP_OK) {
            ESP_LOGI(kTag, "CCP ACTIVITY authenticated: state=%u selected=%s",
                static_cast<unsigned>(activity.state),
                activity.state == LUNASHELL::CodexActivityState::None ? "no" : "yes");
        }
    }
    wipe(expected, sizeof(expected));
    wipe(received, sizeof(received));
    wipe(proof_input, sizeof(proof_input));
    return error;
}

// No parameters: caller owns s_mutex; failed publication remains queued for the owner.
// Exception: Returns the real snapshot update failure without claiming delivery.
esp_err_t publishEventLocked()
{
    const esp_err_t error = LUNASHELL::DeviceSnapshotService::instance().reportCodexEvent(s_event_snapshot);
    s_event_publication_pending = error != ESP_OK;
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "CCP event publication failed (%s)", esp_err_to_name(error));
    }
    return error;
}

// value: Complete canonical unsigned decimal value from a signed packet.
// seconds: Receives the bounded remaining lifetime; no UTC clock is assumed.
bool parseEventTtl(const char *value, uint16_t &seconds)
{
    const size_t length = std::strlen(value);
    if (length == 0 || length > 3 || (length > 1 && value[0] == '0')) {
        return false;
    }
    seconds = 0;
    for (size_t index = 0; index < length; ++index) {
        if (value[index] < '0' || value[index] > '9') {
            return false;
        }
        seconds = static_cast<uint16_t>(seconds * 10U + static_cast<unsigned>(value[index] - '0'));
    }
    return seconds <= 180;
}

// payload: Worker-owned datagram copied into shared worker scratch for tokenization.
// prefix: Exact packet verb and trailing separator.
// names: Canonical field names in wire order; duplicate/unknown fields cannot be skipped.
// count: Exact required number of fields.
// values: Receives pointers valid only until the worker parses its next event packet.
bool parseEventFields(const char *payload, const char *prefix, const char *const *names,
                      size_t count, char **values)
{
    const size_t size = std::strlen(payload);
    const size_t prefix_size = std::strlen(prefix);
    if (size > kMaximumEventDatagramBytes || std::strncmp(payload, prefix, prefix_size) != 0) {
        return false;
    }
    std::memcpy(s_event_parse_buffer, payload, size + 1);
    char *cursor = s_event_parse_buffer + prefix_size;
    for (size_t index = 0; index < count; ++index) {
        const size_t name_size = std::strlen(names[index]);
        if (std::strncmp(cursor, names[index], name_size) != 0 || cursor[name_size] != '=') {
            return false;
        }
        values[index] = cursor + name_size + 1;
        char *separator = std::strchr(values[index], '|');
        if ((index + 1 < count) != (separator != nullptr)) {
            return false;
        }
        if (separator != nullptr) {
            *separator = '\0';
            cursor = separator + 1;
        }
        if (values[index][0] == '\0') {
            return false;
        }
    }
    return true;
}

// source: Datagram endpoint; only the authenticated current READY address is admitted.
// device: Exact device identity in the envelope.
// pc: Exact retained PC identity in the envelope.
// nonce: Current poll nonce for EVENT, or last response nonce for REPLYACK.
// command: Selects the nonce owner and one-snapshot-per-poll rule by message purpose.
// Exception: Returns state/identity/endpoint errors; caller owns s_mutex.
esp_err_t admitEventEnvelopeLocked(const sockaddr_in &source, const char *device, const char *pc,
                                  const char *nonce, InboundCommand command)
{
    if (!s_link_present || s_candidate_present || s_pending != Command::None ||
        s_link_snapshot.state != State::Connected || ntohs(source.sin_port) != kPluginPort ||
        std::strcmp(device, s_link_snapshot.device_id) != 0 ||
        std::strcmp(pc, s_link_snapshot.paired_pc_id) != 0) {
        return ESP_ERR_INVALID_STATE;
    }
    char address[16]{};
    if (inet_ntop(AF_INET, &source.sin_addr, address, sizeof(address)) == nullptr) {
        return ESP_FAIL;
    }
    if (std::strcmp(address, s_link_snapshot.peer_ip_address) != 0 ||
        std::strlen(nonce) != 32 ||
        std::strcmp(nonce, command == InboundCommand::ReplyAck ? s_reply_nonce : s_ready_nonce) != 0 ||
        (command == InboundCommand::Event && s_event_received_for_nonce)) {
        return ESP_ERR_INVALID_STATE;
    }
    return ESP_OK;
}

// proof: Lowercase authentication tag; the canonical signed input is in worker scratch.
// Exception: Returns the original crypto error or INVALID_CRC for a mismatched proof.
esp_err_t verifyEventProofLocked(const char *proof)
{
    uint8_t expected[32]{};
    uint8_t received[32]{};
    esp_err_t error = decodeHex(proof, received, sizeof(received));
    if (error == ESP_OK) {
        error = hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key),
                          s_event_proof_input, expected);
    }
    if (error == ESP_OK && !constantTimeEqual(expected, received, sizeof(expected))) {
        error = ESP_ERR_INVALID_CRC;
    }
    wipe(expected, sizeof(expected));
    wipe(received, sizeof(received));
    wipe(s_event_proof_input, sizeof(s_event_proof_input));
    return error;
}

// purpose: Fixed protocol domain for either display excerpts or speech.
// device: Authenticated device identity from the current EVENT envelope.
// request_id: Authenticated immutable event identity.
// encrypted: Bounded ciphertext, random IV and GCM tag decoded from the envelope.
// segment: Optional authenticated speech segment metadata, absent for display excerpts.
// destination: Worker scratch receiving authenticated bytes and a trailing NUL.
// capacity: Exact scratch size, including space for the trailing NUL.
// Exception: Returns original key, authentication or bounds errors without exposing plaintext.
template <size_t Limit>
esp_err_t decryptReplyTextLocked(const char *purpose, const char *device, const char *request_id,
    const LUNASHELL::CodexSealedText<Limit> &encrypted, const LUNASHELL::CodexEncryptedReply *segment,
    char *destination, size_t capacity)
{
    if (encrypted.length == 0 || encrypted.length > Limit || capacity <= encrypted.length) return ESP_ERR_INVALID_SIZE;
    char key_domain[64]{};
    char aad[112]{};
    const int key_length = std::snprintf(key_domain, sizeof(key_domain), "%s|%s", purpose, device);
    const int aad_length = segment
        ? std::snprintf(aad, sizeof(aad), "%s|%s|%u|%u", key_domain, request_id,
            static_cast<unsigned>(segment->segment_index), static_cast<unsigned>(segment->segment_count))
        : std::snprintf(aad, sizeof(aad), "%s|%s", key_domain, request_id);
    if (key_length <= 0 || static_cast<size_t>(key_length) >= sizeof(key_domain) ||
        aad_length <= 0 || static_cast<size_t>(aad_length) >= sizeof(aad)) return ESP_ERR_INVALID_SIZE;
    uint8_t derived[32]{};
    esp_err_t error = hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), key_domain, derived);
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attributes, PSA_KEY_TYPE_AES);
    psa_set_key_bits(&attributes, 256);
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_DECRYPT);
    psa_set_key_algorithm(&attributes, PSA_ALG_GCM);
    mbedtls_svc_key_id_t key = MBEDTLS_SVC_KEY_ID_INIT;
    psa_status_t status = error == ESP_OK ? psa_import_key(&attributes, derived, sizeof(derived), &key) : PSA_ERROR_GENERIC_ERROR;
    psa_reset_key_attributes(&attributes);
    const bool imported = status == PSA_SUCCESS;
    size_t length = 0;
    if (imported) status = psa_aead_decrypt(key, PSA_ALG_GCM, encrypted.nonce, sizeof(encrypted.nonce),
        reinterpret_cast<const uint8_t *>(aad), static_cast<size_t>(aad_length), encrypted.ciphertext,
        static_cast<size_t>(encrypted.length) + 16U, reinterpret_cast<uint8_t *>(destination), capacity - 1U, &length);
    const psa_status_t cleanup = imported ? psa_destroy_key(key) : PSA_SUCCESS;
    wipe(derived, sizeof(derived));
    if (error != ESP_OK || status != PSA_SUCCESS || cleanup != PSA_SUCCESS || length != encrypted.length) {
        wipe(destination, capacity);
        if (error != ESP_OK) return error;
        if (status != PSA_SUCCESS) return logCryptoFailure("CCP reply text decrypt", status);
        if (cleanup != PSA_SUCCESS) return logCryptoFailure("CCP reply text key destroy", cleanup);
        return ESP_ERR_INVALID_SIZE;
    }
    destination[length] = '\0';
    return ESP_OK;
}

// value: Exact sixteen-character lowercase hexadecimal sequence.
// output: Receives the complete unsigned sequence without signed conversions.
// Exception: Rejects noncanonical or overflowing field representations.
bool parseTechnicalSequence(const char *value, uint64_t &output)
{
    uint8_t bytes[8]{};
    if (decodeHex(value, bytes, sizeof(bytes)) != ESP_OK) {
        return false;
    }
    output = 0;
    for (const uint8_t byte : bytes) {
        output = (output << 8U) | byte;
    }
    return true;
}

// value: Missing sentinel or canonical unsigned decimal milliseconds, bounded to uint32.
// present: Receives true only for a genuine duration supplied by the host source.
// microseconds: Receives the converted duration, never a host monotonic timestamp.
// Exception: Rejects signs, leading zeroes, overflow and malformed values.
bool parseTechnicalDuration(const char *value, bool &present, uint64_t &microseconds)
{
    present = std::strcmp(value, "-") != 0;
    microseconds = 0;
    if (!present) {
        return true;
    }
    const size_t length = std::strlen(value);
    if (length == 0 || length > 10 || (length > 1 && value[0] == '0')) {
        return false;
    }
    uint64_t milliseconds = 0;
    for (size_t index = 0; index < length; ++index) {
        if (value[index] < '0' || value[index] > '9') {
            return false;
        }
        milliseconds = milliseconds * 10U + static_cast<unsigned>(value[index] - '0');
        if (milliseconds > UINT32_MAX) {
            return false;
        }
    }
    microseconds = milliseconds * 1000U;
    return true;
}

// payload: Exact bounded APPSTATE envelope; all fields are authenticated before publication.
// source: Current READY endpoint, never an address taken from the packet body.
// Exception: Returns original parse, source, replay, HMAC or canonical publication errors.
esp_err_t acceptAppPresence(const char *payload, const sockaddr_in &source)
{
    const char *names[] = {"device", "pc", "nonce", "sequence", "state", "reason", "age", "proof"};
    char *values[8]{};
    if (std::strlen(payload) > kMaximumDatagramBytes ||
        !parseEventFields(payload, "CCP1|APPSTATE|", names, 8, values)) {
        return ESP_ERR_INVALID_ARG;
    }
    uint64_t sequence = 0;
    uint64_t age_us = 0;
    bool age_present = false;
    if (!parseTechnicalSequence(values[3], sequence) ||
        !parseTechnicalDuration(values[6], age_present, age_us)) {
        return ESP_ERR_INVALID_ARG;
    }
    using AppState = LUNASHELL::CodexAppPresenceState;
    AppState state = AppState::Unavailable;
    esp_err_t source_error = ESP_OK;
    if (std::strcmp(values[4], "open") == 0 || std::strcmp(values[4], "closed") == 0) {
        if (!age_present || std::strcmp(values[5], "none") != 0) {
            return ESP_ERR_INVALID_ARG;
        }
        state = std::strcmp(values[4], "open") == 0 ? AppState::Open : AppState::Closed;
    } else if (std::strcmp(values[4], "unavailable") == 0 && !age_present) {
        if (std::strcmp(values[5], "expired") == 0) {
            source_error = ESP_ERR_TIMEOUT;
        } else if (std::strcmp(values[5], "transport") == 0) {
            source_error = ESP_FAIL;
        } else if (std::strcmp(values[5], "unobserved") == 0) {
            source_error = ESP_ERR_NOT_FOUND;
        } else {
            return ESP_ERR_INVALID_ARG;
        }
    } else {
        return ESP_ERR_INVALID_ARG;
    }
    std::lock_guard<std::mutex> guard(s_mutex);
    esp_err_t error = admitEventEnvelopeLocked(source, values[0], values[1], values[2],
        InboundCommand::Maintenance);
    if (error != ESP_OK) {
        return error;
    }
    const int64_t received_at_us = esp_timer_get_time();
    if (s_last_ready_at_us <= 0 || received_at_us < s_last_ready_at_us ||
        received_at_us - s_last_ready_at_us >= kReadyExpiryUs) {
        return ESP_ERR_TIMEOUT;
    }
    const int length = std::snprintf(s_event_proof_input, sizeof(s_event_proof_input),
        "app-state-v1|%s|%s|%s|%s|%s|%s|%s", values[0], values[1], values[2],
        values[3], values[4], values[5], values[6]);
    if (length <= 0 || static_cast<size_t>(length) >= sizeof(s_event_proof_input)) {
        return ESP_ERR_INVALID_SIZE;
    }
    error = verifyEventProofLocked(values[7]);
    if (error == ESP_OK) {
        error = LUNASHELL::codex_presence::accept(s_link_snapshot.app_presence, state, source_error,
            sequence, age_us, received_at_us, s_app_sequence);
    }
    if (error != ESP_OK) {
        return error;
    }
    // App-state packets never refresh READY, activity timestamps or the followed chat.
    return publishLinkObservationLocked();
}

// value: Missing sentinel or canonical unsigned decimal native usage count.
// present: Receives presence independently from the numeric value, including zero.
// output: Receives the uint64 count only after every digit passes overflow checks.
// Exception: Rejects signs, padding, leading zeroes and overflow without accepting a partial count.
bool parseTechnicalCount(const char *value, bool &present, uint64_t &output)
{
    present = std::strcmp(value, "-") != 0;
    output = 0;
    if (!present) { return true; }
    const size_t length = std::strlen(value);
    if (length == 0 || length > 20 || (length > 1 && value[0] == '0')) { return false; }
    uint64_t count = 0;
    for (size_t index = 0; index < length; ++index) {
        if (value[index] < '0' || value[index] > '9') { return false; }
        const auto digit = static_cast<unsigned>(value[index] - '0');
        if (count > (UINT64_MAX - digit) / 10U) { return false; }
        count = count * 10U + digit;
    }
    output = count;
    return true;
}

enum class AccountPacket : uint8_t { WeeklyLimit, Summary, Subscription, Vouchers };
constexpr uint64_t kLastAccountEpoch = 253402300799; // 9999-12-31 23:59:59 UTC

// source: Exact UDP source, checked against the current authenticated READY endpoint.
// values: Ordered fields, including the final HMAC at values[signed_fields].
// signed_fields: Count of complete values covered by the HMAC.
// kind: Selects the reply's HMAC domain and independent replay barrier.
// received_at_us: Original local receipt time in the current READY lease.
// duplicate: True only for a successfully published identical signed packet in this READY exchange.
// Exception: Rejects unsolicited, conflicting, expired or unauthenticated observations under s_mutex.
esp_err_t admitAccountPacketLocked(const sockaddr_in &source, char *const *values, size_t signed_fields,
                                   AccountPacket kind, int64_t received_at_us, bool &duplicate)
{
    duplicate = false;
    const esp_err_t error = admitEventEnvelopeLocked(source, values[0], values[1], values[2],
        InboundCommand::Maintenance);
    if (error != ESP_OK) {
        return error;
    }
    const bool weekly = kind == AccountPacket::WeeklyLimit;
    const bool vouchers = kind == AccountPacket::Vouchers;
    if (vouchers ? s_voucher_exchange == VoucherExchange::Idle : s_weekly_limit_exchange == WeeklyLimitExchange::Idle) {
        return ESP_ERR_INVALID_STATE;
    }
    const bool subscription = kind == AccountPacket::Subscription;
    if (!weekly && !vouchers && subscription != (s_allowance_capability == AllowanceCapability::Subscription)) {
        return ESP_ERR_INVALID_STATE;
    }
    const auto requested_at_us = vouchers ? s_vouchers_requested_at_us : s_allowance_requested_at_us;
    if (requested_at_us <= 0 || received_at_us < requested_at_us || s_last_ready_at_us <= 0 ||
        received_at_us < s_last_ready_at_us || received_at_us - s_last_ready_at_us >= kReadyExpiryUs) {
        return ESP_ERR_TIMEOUT;
    }
    const char *domain = "account-v1";
    if (vouchers) {
        domain = "vouchers-v1";
    } else if (weekly) {
        domain = "allowance-v1";
    } else if (subscription) {
        domain = "account-v2";
    }
    size_t used = std::strlen(domain);
    std::memcpy(s_event_proof_input, domain, used + 1);
    for (size_t index = 0; index < signed_fields; ++index) {
        const size_t space = sizeof(s_event_proof_input) - used;
        const int count = std::snprintf(s_event_proof_input + used, space, "|%s", values[index]);
        if (count <= 0 || static_cast<size_t>(count) >= space) {
            wipe(s_event_proof_input, sizeof(s_event_proof_input));
            return ESP_ERR_INVALID_SIZE;
        }
        used += static_cast<size_t>(count);
    }
    const esp_err_t proof_error = verifyEventProofLocked(values[signed_fields]);
    if (proof_error != ESP_OK) return proof_error;
    const bool published = vouchers ? s_voucher_exchange == VoucherExchange::Received :
        weekly ? s_weekly_limit_exchange == WeeklyLimitExchange::Received : s_account_received_for_nonce;
    if (published) {
        const char *original = vouchers ? s_published_voucher_proof :
            weekly ? s_published_allowance_proof : s_published_account_proof;
        if (std::strcmp(original, values[signed_fields]) != 0) return ESP_ERR_INVALID_STATE;
        duplicate = true;
    }
    return ESP_OK;
}

// age_us: Source age supplied by the broker when it froze the immutable packet.
// requested_at_us: Local send time of the capability that requested this packet.
// received_at_us: First authenticated publication time in the same lease.
// Exception: None. Saturate an out-of-range age; a late retry cannot make old data fresh.
uint32_t accountSourceAgeMs(uint64_t age_us, int64_t requested_at_us, int64_t received_at_us)
{
    const uint64_t elapsed_ms = static_cast<uint64_t>(received_at_us - requested_at_us) / 1000U;
    return static_cast<uint32_t>(std::min<uint64_t>(UINT32_MAX, age_us / 1000U + elapsed_ms));
}

#if CONFIG_LUNASHELL_BUILD_MODE_DEBUG
struct CounterTrace {
    int64_t last_packet_us = 0;
    int64_t last_logged_us = 0;
    uint8_t state = 0;
};

// trace: Per-field diagnostic timestamps, serialized by the CCP owner.
// name: Constant name of the field published by the snapshot owner.
// available: Whether this exact field was present, including a measured zero.
// stale: Whether the snapshot owner classified this observation as stale.
// age_ms: Original source age at publication; meaningful only for a present field.
// now_us: Monotonic publication time. A gap restarts the diagnostic cadence.
// Exception: None. Emits only health and age, never balances or identities.
void traceCounterReceipt(CounterTrace &trace, const char *name, bool available, bool stale,
                         uint32_t age_ms, int64_t now_us)
{
    const uint8_t state = !available ? 0 : (stale ? 1 : 2);
    if (!trace.last_packet_us || now_us - trace.last_packet_us >= kReadyExpiryUs ||
        state != trace.state || now_us - trace.last_logged_us >= 60000000) {
        if (available) {
            ESP_LOGI(kTag, "Counter received: field=%s state=%s age_ms=%lu", name,
                stale ? "stale" : "current", static_cast<unsigned long>(age_ms));
        } else {
            ESP_LOGI(kTag, "Counter received: field=%s state=unavailable", name);
        }
        trace.last_logged_us = now_us;
    }
    trace.last_packet_us = now_us;
    trace.state = state;
}
#endif

// payload: Canonical weekly limit observation with reset instant, remaining value and source age.
// source: Current authenticated READY endpoint, never an address supplied by the payload.
// Exception: Returns the original parse, authentication or publication error.
esp_err_t acceptWeeklyLimit(const char *payload, const sockaddr_in &source)
{
    constexpr const char *names[] = {"device", "pc", "nonce", "reset", "remaining", "age", "proof"};
    char *values[7]{};
    if (!parseEventFields(payload, "CCP1|ALLOWANCE|", names, 7, values)) {
        return ESP_ERR_INVALID_ARG;
    }
    const int64_t received_at_us = esp_timer_get_time();
    std::lock_guard<std::mutex> guard(s_mutex);
    bool duplicate = false;
    esp_err_t error = admitAccountPacketLocked(source, values, 6, AccountPacket::WeeklyLimit, received_at_us, duplicate);
    if (error != ESP_OK) return error;
    if (duplicate) return sendProjectionReceiptLocked(source, "allowance", values[6]);

    bool reset_present = false;
    bool remaining_present = false;
    bool age_present = false;
    uint64_t reset = 0;
    uint64_t remaining = 0;
    uint64_t age_us = 0;
    if (!parseTechnicalCount(values[3], reset_present, reset) ||
        !parseTechnicalCount(values[4], remaining_present, remaining) ||
        !parseTechnicalDuration(values[5], age_present, age_us) ||
        reset_present != remaining_present || reset_present != age_present ||
        (reset_present && (reset == 0 || reset > kLastAccountEpoch || remaining > 10000))) {
        return ESP_ERR_INVALID_ARG;
    }

    LUNASHELL::CodexWeeklyLimitSnapshot limit;
    limit.last_attempt_at_us = received_at_us;
    limit.last_error = ESP_ERR_NOT_FOUND;
    if (reset_present) {
        limit.reset_unix_seconds = static_cast<int64_t>(reset);
        limit.remaining_basis_points = static_cast<uint16_t>(remaining);
        limit.source_age_at_receive_ms = accountSourceAgeMs(age_us, s_allowance_requested_at_us, received_at_us);
        limit.last_success_at_us = received_at_us;
        limit.last_error = ESP_OK;
        limit.health = LUNASHELL::DeviceHealth::Ready;
        limit.data_valid = true;
        LUNASHELL::age_codex_account_sample(limit, limit.source_age_at_receive_ms, true, received_at_us);
    }
    error = LUNASHELL::DeviceSnapshotService::instance().reportCodexWeeklyLimit(limit);
    if (error == ESP_OK) {
        s_weekly_limit_exchange = WeeklyLimitExchange::Received;
#if CONFIG_LUNASHELL_BUILD_MODE_DEBUG
        static CounterTrace trace;
        traceCounterReceipt(trace, "weekly", limit.data_valid, limit.data_stale,
            limit.source_age_at_receive_ms, received_at_us);
#endif
        LUNASHELL::codex_saved::remember_weekly(s_link_snapshot.paired_pc_id, limit);
        std::memcpy(s_published_allowance_proof, values[6], sizeof(s_published_allowance_proof));
        error = sendProjectionReceiptLocked(source, "allowance", s_published_allowance_proof);
    }
    return error;
}

// reset_text: Optional UTC reset Unix seconds.
// remaining_text: Optional remaining basis points.
// minutes_text: Optional short-window length in minutes.
// account: Scratch projection updated only for a coherent triple.
bool parseAccountShortWindow(const char *reset_text, const char *remaining_text,
                             const char *minutes_text, LUNASHELL::CodexAccountSnapshot &account)
{
    bool reset_present = false;
    bool remaining_present = false;
    bool minutes_present = false;
    uint64_t reset = 0;
    uint64_t remaining = 0;
    uint64_t minutes = 0;
    if (!parseTechnicalCount(reset_text, reset_present, reset) ||
        !parseTechnicalCount(remaining_text, remaining_present, remaining) ||
        !parseTechnicalCount(minutes_text, minutes_present, minutes) ||
        reset_present != remaining_present || reset_present != minutes_present ||
        (reset_present && (reset == 0 || reset > kLastAccountEpoch ||
            remaining > 10000 || minutes == 0 || minutes >= 10080))) {
        return false;
    }
    account.short_reset_unix_seconds = static_cast<int64_t>(reset);
    account.short_remaining_basis_points = static_cast<uint16_t>(remaining);
    account.short_window_minutes = static_cast<uint16_t>(minutes);
    return true;
}

// anchor_text: Unix day of the newest projected slot, or the missing sentinel.
// days_text: Eight optional native token counts or seven from a legacy bridge, oldest first.
// account: Scratch projection whose mask records actual data independently of zero.
bool parseAccountDaily(const char *anchor_text, const char *days_text, LUNASHELL::CodexAccountSnapshot &account)
{
    bool anchor_present = false;
    uint64_t anchor = 0;
    if (!parseTechnicalCount(anchor_text, anchor_present, anchor)) {
        return false;
    }
    if (!anchor_present) {
        return std::strcmp(days_text, "-") == 0;
    }
    constexpr size_t bucket_count = LUNASHELL::CodexAccountSnapshot::kDailyBucketCount;
    constexpr size_t legacy_bucket_count = 7;
    const size_t count = 1U + std::count(days_text, days_text + std::strlen(days_text), ',');
    if ((count != bucket_count && count != legacy_bucket_count) ||
        anchor < count - 1U || anchor > kLastAccountEpoch / 86400) {
        return false;
    }

    // The final slot always matches the anchor, even when an older bridge sends seven.
    const char *cursor = days_text;
    for (size_t index = bucket_count - count; index < bucket_count; ++index) {
        const char *separator = std::strchr(cursor, ',');
        const bool last = index + 1U == bucket_count;
        if (last == (separator != nullptr)) {
            return false;
        }
        const size_t length = last ? std::strlen(cursor) : static_cast<size_t>(separator - cursor);
        char field[21]{};
        if (length == 0 || length >= sizeof(field)) {
            return false;
        }
        std::memcpy(field, cursor, length);
        bool present = false;
        if (!parseTechnicalCount(field, present, account.daily_tokens[index])) {
            return false;
        }
        if (present) {
            account.daily_valid_mask |= static_cast<uint8_t>(1U << index);
        }
        if (!last) {
            cursor = separator + 1;
        }
    }
    account.anchor_unix_day = static_cast<uint32_t>(anchor);
    return account.daily_valid_mask != 0;
}

// text: Canonical optional account counter.
// present: Receives native availability separately from the number.
// value: Receives the bounded count, preserving zero when measured.
bool parseAccountCount(const char *text, bool &present, uint32_t &value)
{
    uint64_t parsed = 0;
    if (!parseTechnicalCount(text, present, parsed) || parsed > UINT32_MAX) {
        return false;
    }
    value = static_cast<uint32_t>(parsed);
    return true;
}

// text: Up to eight canonical uint32 UTC values, known-empty "none", or unavailable "-".
// vouchers: Worker-owned candidate; zero dates explicitly mean no expiry.
// Exception: Rejects partial, overflowing or oversized lists without publishing the candidate.
bool parseVoucherExpiries(const char *text, LUNASHELL::CodexVoucherSnapshot &vouchers)
{
    if (std::strcmp(text, "-") == 0) {
        return true;
    }
    vouchers.expiries_valid = true;
    if (std::strcmp(text, "none") == 0) {
        return true;
    }
    const char *cursor = text;
    while (vouchers.expiry_count < LUNASHELL::CodexVoucherSnapshot::kMaximumExpiries) {
        const char *separator = std::strchr(cursor, ',');
        const size_t length = separator == nullptr ? std::strlen(cursor) :
            static_cast<size_t>(separator - cursor);
        char field[11]{};
        if (length == 0 || length >= sizeof(field)) {
            return false;
        }
        std::memcpy(field, cursor, length);
        bool present = false;
        uint32_t expiry = 0;
        if (!parseAccountCount(field, present, expiry) || !present) {
            return false;
        }
        vouchers.expiries_unix_seconds[vouchers.expiry_count++] = expiry;
        if (separator == nullptr) {
            return true;
        }
        cursor = separator + 1;
    }
    return false;
}

// text: A native balance as milli-credits, unlimited or the unavailable sentinel.
// account: Scratch projection retaining independent credit availability.
bool parseAccountCredits(const char *text, LUNASHELL::CodexAccountSnapshot &account)
{
    using CreditKind = LUNASHELL::CodexCreditKind;
    if (std::strcmp(text, "unlimited") == 0) {
        account.credits_kind = CreditKind::Unlimited;
        return true;
    }
    bool present = false;
    if (!parseTechnicalCount(text, present, account.credit_milliunits)) {
        return false;
    }
    account.credits_kind = present ? CreditKind::Finite : CreditKind::Unavailable;
    return true;
}

// text: Bounded ASCII plan identity or unavailable sentinel.
// plan: Receives the canonical plan string only after validation.
bool parseAccountPlan(const char *text, char (&plan)[25])
{
    if (std::strcmp(text, "-") == 0) {
        return true;
    }
    const size_t length = std::strlen(text);
    if (length == 0 || length >= sizeof(plan) ||
        std::strspn(text, "abcdefghijklmnopqrstuvwxyz0123456789_-") != length) {
        return false;
    }
    std::memcpy(plan, text, length + 1);
    return true;
}

// text: Printable subscription caption with no CCP delimiters, or the unavailable sentinel.
// caption: Bounded display string receiving the complete validated value.
bool parsePlanCaption(const char *text, char (&caption)[25])
{
    if (std::strcmp(text, "-") == 0) {
        return true;
    }
    constexpr char allowed[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789 ._+/-";
    const size_t length = std::strlen(text);
    if (length == 0 || length >= sizeof(caption) || text[0] == ' ' || text[length - 1] == ' ' ||
        std::strspn(text, allowed) != length) {
        return false;
    }
    std::memcpy(caption, text, length + 1);
    return true;
}

// label: Display name for the active plan, or the unavailable sentinel.
// icon: Exact 16 by 16 1-bit glyph as lowercase hexadecimal, or the unavailable sentinel.
// price: Optional public monthly list price, or the unavailable sentinel.
// account: Worker-owned account candidate containing the validated plan identity.
bool parseAccountSubscription(const char *label, const char *icon, const char *price,
                              LUNASHELL::CodexAccountSnapshot &account)
{
    account.plan_projection_supported = true;
    if (std::strcmp(label, "-") == 0) {
        return std::strcmp(icon, "-") == 0 && std::strcmp(price, "-") == 0;
    }
    if (account.plan[0] == '\0' || std::strcmp(account.plan, "unknown") == 0 ||
        !parsePlanCaption(label, account.plan_label) || !parsePlanCaption(price, account.plan_price) ||
        decodeHex(icon, account.plan_icon, sizeof(account.plan_icon)) != ESP_OK) {
        return false;
    }
    account.plan_icon_valid = std::any_of(account.plan_icon, account.plan_icon + sizeof(account.plan_icon),
        [](uint8_t bits) { return bits != 0; });
    return account.plan_icon_valid;
}

// series_text: Nonzero, sixteen-digit lowercase hexadecimal account generation.
// quarter_text: Completed interval start as Unix seconds divided by 900.
// tokens_text: Immutable delta for that quarter or the missing sentinel.
// interval: Receives the candidate only after its presence and range are coherent.
bool parseAccountTokenInterval(const char *series_text, const char *quarter_text, const char *tokens_text,
                               LUNASHELL::CodexTokenIntervalObservation &interval)
{
    if (std::strcmp(series_text, "-") == 0) {
        return std::strcmp(quarter_text, "-") == 0 && std::strcmp(tokens_text, "-") == 0;
    }
    bool quarter_present = false;
    return parseTechnicalSequence(series_text, interval.series) && interval.series != 0 &&
        parseAccountCount(quarter_text, quarter_present, interval.quarter) && quarter_present &&
        interval.quarter <= kLastAccountEpoch / 900 &&
        parseTechnicalCount(tokens_text, interval.tokens_valid, interval.tokens);
}

// payload: Exact signed account summary with source age and explicit unavailable fields.
// source: Current authenticated READY endpoint.
// kind: Selects the legacy or subscription summary requested for this nonce.
// Exception: Returns original schema, replay, authentication or publication errors.
esp_err_t acceptAccount(const char *payload, const sockaddr_in &source, AccountPacket kind)
{
    static constexpr const char *legacy_names[] = {"device", "pc", "nonce", "short_reset", "short_remaining",
        "short_minutes", "anchor", "days", "streak", "best", "credits", "vouchers", "plan", "messages",
        "series", "quarter", "tokens15", "age", "proof"};
    static constexpr const char *subscription_names[] = {"device", "pc", "nonce", "short_reset",
        "short_remaining", "short_minutes",
        "anchor", "days", "streak", "best", "credits", "vouchers", "plan", "messages",
        "series", "quarter", "tokens15", "age", "plan_label", "plan_icon", "plan_price", "proof"};
    constexpr size_t legacy_count = sizeof(legacy_names) / sizeof(legacy_names[0]);
    constexpr size_t subscription_count = sizeof(subscription_names) / sizeof(subscription_names[0]);
    const bool subscription = kind == AccountPacket::Subscription;
    const size_t field_count = subscription ? subscription_count : legacy_count;
    const char *prefix = subscription ? kAccountSubscriptionPrefix : kAccountPrefix;
    const char *const *names = subscription ? subscription_names : legacy_names;
    char *values[subscription_count]{};
    if (!parseEventFields(payload, prefix, names, field_count, values)) {
        return ESP_ERR_INVALID_ARG;
    }
    const int64_t received_at_us = esp_timer_get_time();
    std::lock_guard<std::mutex> guard(s_mutex);
    bool duplicate = false;
    esp_err_t error = admitAccountPacketLocked(source, values, field_count - 1, kind, received_at_us, duplicate);
    if (error != ESP_OK) return error;
    const char *part = subscription ? "account2" : "account";
    if (duplicate) return sendProjectionReceiptLocked(source, part, values[field_count - 1]);

    s_account_candidate = {};
    auto &account = s_account_candidate;
    LUNASHELL::CodexTokenIntervalObservation interval;
    uint64_t age_us = 0;
    bool age_present = false;
    if (!parseAccountShortWindow(values[3], values[4], values[5], account) ||
        !parseAccountDaily(values[6], values[7], account) ||
        !parseAccountCount(values[8], account.current_streak_valid, account.current_streak_days) ||
        !parseAccountCount(values[9], account.longest_streak_valid, account.longest_streak_days) ||
        !parseAccountCredits(values[10], account) ||
        !parseAccountCount(values[11], account.reset_vouchers_valid, account.reset_vouchers) ||
        !parseAccountPlan(values[12], account.plan) ||
        !parseAccountCount(values[13], account.workspace_messages_valid, account.workspace_messages) ||
        !parseAccountTokenInterval(values[14], values[15], values[16], interval) ||
        !parseTechnicalDuration(values[17], age_present, age_us) ||
        (subscription && !parseAccountSubscription(values[18], values[19], values[20], account))) {
        return ESP_ERR_INVALID_ARG;
    }
    const bool has_data = account.short_window_minutes != 0 || account.daily_valid_mask != 0 ||
        account.current_streak_valid || account.longest_streak_valid || account.reset_vouchers_valid ||
        account.workspace_messages_valid || account.credits_kind != LUNASHELL::CodexCreditKind::Unavailable ||
        account.plan[0] != '\0' || interval.series != 0;
    if (has_data != age_present) {
        return ESP_ERR_INVALID_ARG;
    }
    account.last_attempt_at_us = received_at_us;
    account.last_error = ESP_ERR_NOT_FOUND;
    if (has_data) {
        account.source_age_at_receive_ms = accountSourceAgeMs(age_us, s_allowance_requested_at_us, received_at_us);
        account.last_success_at_us = received_at_us;
        account.last_error = ESP_OK;
        account.health = LUNASHELL::DeviceHealth::Ready;
        account.data_valid = true;
        LUNASHELL::age_codex_account_sample(account, account.source_age_at_receive_ms, true, received_at_us);
    }
    error = LUNASHELL::DeviceSnapshotService::instance().reportCodexAccount(account, interval);
    if (error == ESP_OK) {
        s_account_received_for_nonce = true;
#if CONFIG_LUNASHELL_BUILD_MODE_DEBUG
        static CounterTrace trace;
        traceCounterReceipt(trace, "credits", account.credits_kind != LUNASHELL::CodexCreditKind::Unavailable, account.data_stale,
            account.source_age_at_receive_ms, received_at_us);
#endif
        LUNASHELL::codex_saved::observe_account_series(s_link_snapshot.paired_pc_id, interval.series, received_at_us);
        LUNASHELL::codex_saved::remember_account(s_link_snapshot.paired_pc_id, account);
        std::memcpy(s_published_account_proof, values[field_count - 1], sizeof(s_published_account_proof));
        error = sendProjectionReceiptLocked(source, part, s_published_account_proof);
    }
    return error;
}

// payload: Self-contained signed voucher generation, count, expiry list and original source age.
// source: Current authenticated physical READY endpoint; never a payload-supplied address.
// Exception: Returns original schema, replay, authentication or canonical publication errors.
esp_err_t acceptVouchers(const char *payload, const sockaddr_in &source)
{
    constexpr const char *names[] = {
        "device", "pc", "nonce", "series", "available", "expiries", "age", "proof",
    };
    char *values[8]{};
    if (std::strlen(payload) > kMaximumDatagramBytes) {
        return ESP_ERR_INVALID_SIZE;
    }
    if (!parseEventFields(payload, kVoucherPrefix, names, 8, values)) {
        return ESP_ERR_INVALID_ARG;
    }
    const int64_t received_at_us = esp_timer_get_time();
    std::lock_guard<std::mutex> guard(s_mutex);
    bool duplicate = false;
    esp_err_t error = admitAccountPacketLocked(source, values, 7, AccountPacket::Vouchers, received_at_us, duplicate);
    if (error != ESP_OK) return error;
    if (duplicate) return sendProjectionReceiptLocked(source, "vouchers", values[7]);

    // The serialized owner replaces all fields together; old-account details never fill gaps.
    s_voucher_candidate = {};
    auto &vouchers = s_voucher_candidate;
    const bool series_present = std::strcmp(values[3], "-") != 0;
    bool age_present = false;
    uint64_t age_us = 0;
    if ((series_present && (!parseTechnicalSequence(values[3], vouchers.series) || vouchers.series == 0)) ||
        !parseAccountCount(values[4], vouchers.available_valid, vouchers.available) ||
        !parseVoucherExpiries(values[5], vouchers) ||
        !parseTechnicalDuration(values[6], age_present, age_us)) {
        return ESP_ERR_INVALID_ARG;
    }
    const bool has_data = vouchers.available_valid || vouchers.expiries_valid;
    if (has_data != age_present || has_data != series_present ||
        (vouchers.available_valid && vouchers.expiry_count > vouchers.available)) {
        return ESP_ERR_INVALID_ARG;
    }
    vouchers.last_attempt_at_us = received_at_us;
    vouchers.last_error = ESP_ERR_NOT_FOUND;
    if (has_data) {
        vouchers.source_age_at_receive_ms = accountSourceAgeMs(age_us, s_vouchers_requested_at_us, received_at_us);
        vouchers.last_success_at_us = received_at_us;
        vouchers.last_error = ESP_OK;
        vouchers.health = LUNASHELL::DeviceHealth::Ready;
        vouchers.data_valid = true;
        LUNASHELL::age_codex_account_sample(vouchers, vouchers.source_age_at_receive_ms, true, received_at_us);
    }
    error = LUNASHELL::DeviceSnapshotService::instance().reportCodexVouchers(vouchers);
    if (error == ESP_OK) {
        s_voucher_exchange = VoucherExchange::Received;
        LUNASHELL::codex_saved::remember_vouchers(s_link_snapshot.paired_pc_id, vouchers);
#if CONFIG_LUNASHELL_BUILD_MODE_DEBUG
        static CounterTrace trace;
        traceCounterReceipt(trace, "vouchers", vouchers.available_valid, vouchers.data_stale,
            vouchers.source_age_at_receive_ms, received_at_us);
#endif
        std::memcpy(s_published_voucher_proof, values[7], sizeof(s_published_voucher_proof));
        error = sendProjectionReceiptLocked(source, "vouchers", s_published_voucher_proof);
    }
    return error;
}

// value: Complete bounded hex-encoded printable ASCII, or unavailable sentinel.
// output: Caller-owned destination; no silent truncation is permitted.
// capacity: Exact destination capacity including the terminator.
// Exception: Returns the original decode error or invalid size/ASCII error.
esp_err_t decodeTechnicalText(const char *value, char *output, size_t capacity)
{
    output[0] = '\0';
    if (std::strcmp(value, "-") == 0) {
        return ESP_OK;
    }
    const size_t size = std::strlen(value);
    if (size == 0 || size % 2 != 0 || size / 2 >= capacity) {
        return ESP_ERR_INVALID_SIZE;
    }
    esp_err_t error = decodeHex(value, reinterpret_cast<uint8_t *>(output), size / 2);
    if (error != ESP_OK) {
        return error;
    }
    for (size_t index = 0; index < size / 2; ++index) {
        if (output[index] < 33 || output[index] > 126) {
            return ESP_ERR_INVALID_ARG;
        }
    }
    output[size / 2] = '\0';
    return ESP_OK;
}

// payload: Fixed-order, bounded technical projection signed by the paired broker.
// source: Current authenticated READY endpoint; background chats cannot replace ownership.
// Exception: Returns original envelope, authentication, encoding or publication errors.
esp_err_t acceptTechnical(const char *payload, const sockaddr_in &source)
{
    constexpr const char *names[] = {"device", "pc", "nonce", "chat", "turn", "revision",
        "model", "effort", "modelage", "compaction", "compactseq", "compactage",
        "activityage", "turnelapsed", "used", "capacity", "cumulative", "input",
        "output", "threshold", "usageage", "cost", "costage", "costttl", "proof"};
    char *values[25]{};
    if (std::strlen(payload) > kMaximumActivityDatagramBytes ||
        !parseEventFields(payload, "CCP1|TECH|", names, 25, values)) {
        return ESP_ERR_INVALID_ARG;
    }
    std::lock_guard<std::mutex> guard(s_mutex);
    esp_err_t error = admitEventEnvelopeLocked(source, values[0], values[1], values[2],
        InboundCommand::Maintenance);
    if (error != ESP_OK || !s_activity_received_for_nonce ||
        std::strlen(values[3]) != 64 || std::strlen(values[4]) != 64 ||
        std::strcmp(values[3], s_link_snapshot.activity.chat_id) != 0) {
        return error != ESP_OK ? error : ESP_ERR_INVALID_STATE;
    }
    // Reuse owner scratch and preserve every signed field, including unavailable sentinels.
    size_t used = static_cast<size_t>(std::snprintf(s_event_proof_input,
        sizeof(s_event_proof_input), "technical-v2"));
    for (size_t index = 0; index < 24; ++index) {
        const int count = std::snprintf(s_event_proof_input + used,
            sizeof(s_event_proof_input) - used, "|%s", values[index]);
        if (count <= 0 || static_cast<size_t>(count) >= sizeof(s_event_proof_input) - used) {
            return ESP_ERR_INVALID_SIZE;
        }
        used += static_cast<size_t>(count);
    }
    error = verifyEventProofLocked(values[24]);
    if (error != ESP_OK) {
        return error;
    }
    if (s_technical_received_for_nonce) {
        return std::strcmp(s_published_technical_proof, values[24]) == 0
            ? sendProjectionReceiptLocked(source, "tech", values[24]) : ESP_ERR_INVALID_STATE;
    }
    uint8_t identity[32]{};
    if (decodeHex(values[3], identity, sizeof(identity)) != ESP_OK ||
        decodeHex(values[4], identity, sizeof(identity)) != ESP_OK) {
        return ESP_ERR_INVALID_ARG;
    }
    s_technical_snapshot = {};
    auto &technical = s_technical_snapshot;
    bool usage_age_present = false;
    if (!parseTechnicalCount(values[14], technical.used_valid, technical.used) ||
        !parseTechnicalCount(values[15], technical.capacity_valid, technical.capacity) ||
        !parseTechnicalCount(values[16], technical.cumulative_valid, technical.cumulative) ||
        !parseTechnicalCount(values[17], technical.input_valid, technical.input) ||
        !parseTechnicalCount(values[18], technical.output_valid, technical.output) ||
        !parseTechnicalCount(values[19], technical.threshold_valid, technical.threshold) ||
        !parseTechnicalDuration(values[20], usage_age_present, technical.usage_age_at_receive_us)) {
        return ESP_ERR_INVALID_ARG;
    }
    const bool has_usage = technical.used_valid || technical.capacity_valid || technical.cumulative_valid ||
        technical.input_valid || technical.output_valid || technical.threshold_valid;
    if (has_usage != usage_age_present || (technical.capacity_valid && technical.capacity == 0)) {
        return ESP_ERR_INVALID_ARG;
    }
    technical.context_valid = technical.used_valid && technical.capacity_valid;
    if (!parseTechnicalSequence(values[5], technical.revision) ||
        technical.revision != s_link_snapshot.activity.revision ||
        !parseTechnicalSequence(values[10], technical.compaction_sequence)) {
        return ESP_ERR_INVALID_STATE;
    }
    error = decodeTechnicalText(values[6], technical.model, sizeof(technical.model));
    if (error != ESP_OK) {
        return error;
    }
    error = decodeTechnicalText(values[7], technical.effort, sizeof(technical.effort));
    if (error != ESP_OK) { return error; }
    technical.effort_valid = technical.effort[0] != '\0';
    bool model_age_present = false;
    if (!parseTechnicalDuration(values[8], model_age_present, technical.model_age_at_receive_us) ||
        !parseTechnicalDuration(values[11], technical.compaction_age_valid,
            technical.compaction_age_at_receive_us) ||
        !parseTechnicalDuration(values[12], technical.activity_age_valid,
            technical.activity_age_at_receive_us) ||
        !parseTechnicalDuration(values[13], technical.turn_elapsed_valid,
            technical.turn_elapsed_at_receive_us) ||
        model_age_present != (technical.model[0] != '\0') ||
        (technical.effort_valid && !model_age_present)) {
        return ESP_ERR_INVALID_ARG;
    }
    using Band = LUNASHELL::CodexCostBand;
    struct CostEntry { const char *token; Band band; };
    constexpr CostEntry bands[] = {{"unknown", Band::Unknown}, {"economy", Band::Economy},
        {"balanced", Band::Balanced}, {"expensive", Band::Expensive}};
    bool cost_found = false;
    for (const auto &entry : bands) {
        if (std::strcmp(values[21], entry.token) == 0) {
            technical.cost_band = entry.band;
            cost_found = true;
            break;
        }
    }
    bool cost_age_present = false;
    bool cost_ttl_present = false;
    constexpr uint64_t maximum_day_us = 26ULL * 60 * 60 * 1000000;
    if (!cost_found ||
        !parseTechnicalDuration(values[22], cost_age_present, technical.cost_age_at_receive_us) ||
        !parseTechnicalDuration(values[23], cost_ttl_present, technical.cost_valid_for_us)) {
        return ESP_ERR_INVALID_ARG;
    }
    const bool known_cost = technical.cost_band != Band::Unknown;
    if ((!known_cost && (cost_age_present || cost_ttl_present)) ||
        (known_cost && (!model_age_present || technical.model_age_at_receive_us >= 120000000 ||
            !cost_age_present || !cost_ttl_present || technical.cost_age_at_receive_us > maximum_day_us ||
            technical.cost_valid_for_us == 0 || technical.cost_valid_for_us > maximum_day_us))) {
        return ESP_ERR_INVALID_ARG;
    }
    technical.cost_source = known_cost ? LUNASHELL::CodexCostSource::CodexStandardCatalog :
        LUNASHELL::CodexCostSource::Unavailable;
    using Compact = LUNASHELL::CodexCompactionState;
    struct Entry { const char *token; Compact state; };
    constexpr Entry states[] = {{"none", Compact::None}, {"active", Compact::Active},
        {"refreshed", Compact::Refreshed}, {"orphaned", Compact::Orphaned},
        {"interrupted", Compact::Interrupted}, {"stale", Compact::Stale}};
    bool found = false;
    for (const auto &entry : states) {
        if (std::strcmp(values[9], entry.token) == 0) {
            technical.compaction = entry.state;
            found = true;
            break;
        }
    }
    const bool no_chat = s_link_snapshot.activity.state == LUNASHELL::CodexActivityState::None;
    const bool no_turn = allZero(identity, sizeof(identity));
    if (!found || (technical.compaction == Compact::None &&
        (technical.compaction_sequence != 0 || technical.compaction_age_valid)) ||
        (technical.compaction != Compact::None && (technical.compaction_sequence == 0 || no_turn)) ||
        (no_turn && (technical.turn_elapsed_valid || model_age_present || has_usage ||
            technical.compaction != Compact::None)) ||
        (no_chat && (!no_turn || model_age_present || technical.activity_age_valid ||
            technical.compaction != Compact::None))) {
        return ESP_ERR_INVALID_ARG;
    }
    std::memcpy(technical.chat_id, values[3], sizeof(technical.chat_id));
    std::memcpy(technical.turn_id, values[4], sizeof(technical.turn_id));
    technical.received_at_us = esp_timer_get_time();
    technical.last_attempt_at_us = technical.received_at_us;
    technical.last_success_at_us = technical.received_at_us;
    technical.data_valid = !no_chat;
    technical.health = no_chat ? LUNASHELL::DeviceHealth::Unknown : LUNASHELL::DeviceHealth::Ready;
    technical.last_error = ESP_OK;
    technical.model_valid = model_age_present;
    technical.model_source = model_age_present ? LUNASHELL::CodexModelSource::HookMetadata :
        LUNASHELL::CodexModelSource::Unavailable;
    technical.compaction_valid = !no_chat;
    error = LUNASHELL::DeviceSnapshotService::instance().reportCodexTechnical(technical);
    if (error == ESP_OK) {
        s_technical_received_for_nonce = true;
        std::memcpy(s_published_technical_proof, values[24], sizeof(s_published_technical_proof));
        error = sendProjectionReceiptLocked(source, "tech", values[24]);
    }
    return error;
}

// value: Canonical -1 preservation token or unsigned decimal with no leading zeroes.
// output: Receives at most four decimal digits, with semantic bounds checked by the time owner.
// Exception: Returns false for malformed, signed, overlong or ambiguous numeric fields.
bool parseClockSetting(const char *value, int &output)
{
    if (std::strcmp(value, "-1") == 0) {
        output = -1;
        return true;
    }
    const size_t length = std::strlen(value);
    if (length == 0 || length > 4 || (length > 1 && value[0] == '0')) {
        return false;
    }
    output = 0;
    for (size_t index = 0; index < length; ++index) {
        if (value[index] < '0' || value[index] > '9') {
            return false;
        }
        output = output * 10 + value[index] - '0';
    }
    return true;
}

// Signed canonical minutes; +0 is distinct from the CLOCK keep sentinel.
bool parseClockOffset(const char *value, int &output)
{
    const size_t length = std::strlen(value);
    if (length < 2 || length > 4 || (value[0] != '+' && value[0] != '-') ||
        (length > 2 && value[1] == '0')) return false;
    int magnitude = 0;
    for (size_t index = 1; index < length; ++index) {
        if (value[index] < '0' || value[index] > '9') return false;
        magnitude = magnitude * 10 + value[index] - '0';
    }
    if (magnitude > 840 || (value[0] == '-' && magnitude == 0)) return false;
    output = value[0] == '-' ? -magnitude : magnitude;
    return true;
}

// payload: Exact signed NAME read/set command; printable names use hex to avoid delimiter ambiguity.
// source: Current authenticated PC address and fixed plugin port.
// Exception: Rejects identity/proof/replay before invoking the settings owner; returns genuine owner/ACK errors.
esp_err_t acceptName(const char *payload, const sockaddr_in &source)
{
    const char *names[] = {"device", "pc", "nonce", "id", "op", "name", "proof"};
    char *values[7]{};
    if (!parseEventFields(payload, "CCP1|NAME|", names, 7, values)) {
        return ESP_ERR_INVALID_ARG;
    }
    const bool read = std::strcmp(values[4], "read") == 0;
    if (!read && std::strcmp(values[4], "set") != 0) {
        return ESP_ERR_INVALID_ARG;
    }
    char requested[LUNASHELL::kPreferredNameMaximum + 1U]{};
    if (std::strcmp(values[5], "-") != 0) {
        const size_t length = std::strlen(values[5]);
        if (read || length == 0 || length > LUNASHELL::kPreferredNameMaximum * 2U || length % 2U != 0 ||
            decodeHex(values[5], reinterpret_cast<uint8_t *>(requested), length / 2U) != ESP_OK) {
            return ESP_ERR_INVALID_ARG;
        }
        for (size_t index = 0; index < length / 2U; ++index) {
            if (requested[index] < 32 || requested[index] > 126) {
                return ESP_ERR_INVALID_ARG;
            }
        }
    }
    uint8_t identity[16]{};
    if (decodeHex(values[3], identity, sizeof(identity)) != ESP_OK) {
        return ESP_ERR_INVALID_ARG;
    }
    std::unique_lock<std::mutex> guard(s_mutex);
    if (s_name_executor == nullptr || !s_link_present || s_candidate_present || s_pending != Command::None ||
        s_link_snapshot.state != State::Connected || ntohs(source.sin_port) != kPluginPort ||
        std::strcmp(values[0], s_link_snapshot.device_id) != 0 ||
        std::strcmp(values[1], s_link_snapshot.paired_pc_id) != 0 || std::strcmp(values[2], s_ready_nonce) != 0 ||
        std::strcmp(values[2], s_name_consumed_nonce) == 0 || std::strcmp(values[3], s_name_consumed_id) == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    char address[16]{};
    if (inet_ntop(AF_INET, &source.sin_addr, address, sizeof(address)) == nullptr) {
        return ESP_FAIL;
    }
    if (std::strcmp(address, s_link_snapshot.peer_ip_address) != 0) {
        return ESP_ERR_INVALID_STATE;
    }
    auto &input = s_event_proof_input;
    const int proof_length = std::snprintf(input, sizeof(input), "name|%s|%s|%s|%s|%s|%s",
        values[0], values[1], values[2], values[3], values[4], values[5]);
    if (proof_length <= 0 || static_cast<size_t>(proof_length) >= sizeof(input)) {
        return ESP_ERR_INVALID_SIZE;
    }
    esp_err_t error = verifyEventProofLocked(values[6]);
    if (error != ESP_OK) {
        return error;
    }
    std::memcpy(s_name_consumed_nonce, values[2], sizeof(s_name_consumed_nonce));
    std::memcpy(s_name_consumed_id, values[3], sizeof(s_name_consumed_id));
    const uint32_t attempt = s_link_snapshot.attempt_id;
    const auto executor = s_name_executor;
    uint8_t admitted_key[32]{};
    std::memcpy(admitted_key, s_persisted_link.link_key, sizeof(admitted_key));
    guard.unlock();
    LUNASHELL::CodyUserNameSnapshot result;
    // The settings owner serializes strict persistence/readback and canonical
    // publication through its existing internal NVS executor, outside this lock.
    error = executor(read ? LUNASHELL::CodexNameOperation::Read : LUNASHELL::CodexNameOperation::Configure,
        requested, result);
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "CCP NAME %s rejected (%s)", values[4], esp_err_to_name(error));
    }
    const bool available = result.data_valid && !result.data_stale && result.last_error == ESP_OK;
    char actual[LUNASHELL::kPreferredNameMaximum * 2U + 1U] = "-";
    if (available && result.name[0] != '\0') {
        const esp_err_t encoding_error = encodeHex(reinterpret_cast<const uint8_t *>(result.name),
            strnlen(result.name, sizeof(result.name)), actual, sizeof(actual));
        if (encoding_error != ESP_OK) {
            error = error != ESP_OK ? error : encoding_error;
        }
    }
    if (error == ESP_OK && !available) {
        error = ESP_ERR_INVALID_STATE;
    }
    guard.lock();
    if (!s_link_present || s_candidate_present || s_pending != Command::None ||
        s_link_snapshot.state != State::Connected || attempt != s_link_snapshot.attempt_id ||
        !constantTimeEqual(admitted_key, s_persisted_link.link_key, sizeof(admitted_key))) {
        wipe(admitted_key, sizeof(admitted_key));
        return error != ESP_OK ? error : ESP_ERR_INVALID_STATE;
    }
    const char *status = error == ESP_OK ? "applied" : "rejected";
    const int length = std::snprintf(input, sizeof(input), "name-ack|%s|%s|%s|%s|%s|%s|%ld|%u|%s",
        values[0], values[1], values[2], values[3], values[4], status, static_cast<long>(error),
        static_cast<unsigned>(available), actual);
    uint8_t proof[32]{};
    esp_err_t ack_error = length > 0 && static_cast<size_t>(length) < sizeof(input)
        ? hmacSha256(admitted_key, sizeof(admitted_key), input, proof) : ESP_ERR_INVALID_SIZE;
    char proof_hex[65]{};
    if (ack_error == ESP_OK) {
        ack_error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
    }
    auto &packet = s_event_ack_packet;
    const int packet_length = std::snprintf(packet, sizeof(packet),
        "CCP1|NAMEACK|device=%s|pc=%s|nonce=%s|id=%s|op=%s|status=%s|error=%ld|available=%u|name=%s|proof=%s",
        values[0], values[1], values[2], values[3], values[4], status, static_cast<long>(error),
        static_cast<unsigned>(available), actual, proof_hex);
    if (ack_error == ESP_OK) {
        ack_error = packet_length > 0 && static_cast<size_t>(packet_length) < sizeof(packet)
            ? sendDatagram(packet, source.sin_addr, ntohs(source.sin_port), "CCP NAMEACK") : ESP_ERR_INVALID_SIZE;
    }
    wipe(admitted_key, sizeof(admitted_key));
    wipe(proof, sizeof(proof));
    wipe(input, sizeof(input));
    wipe(packet, sizeof(packet));
    if (ack_error != ESP_OK) {
        ESP_LOGE(kTag, "CCP NAME acknowledgement failed (%s)", esp_err_to_name(ack_error));
    }
    return error != ESP_OK ? error : ack_error;
}

// payload: Authenticated PC time response bound to a single device-originated request.
// source: Socket-observed endpoint of the connected PC.
// Exception: Rejects malformed, stale, replayed, or unauthenticated responses before clock I/O.
esp_err_t acceptPcTime(const char *payload, const sockaddr_in &source)
{
    const char *names[] = {"device", "pc", "nonce", "id", "mode", "status", "epoch", "offset", "proof"};
    char *values[9]{};
    if (!parseEventFields(payload, "CCP1|TIME|", names, 9, values)) return ESP_ERR_INVALID_ARG;
    const bool manual = std::strcmp(values[4], "manual") == 0;
    if (!manual && std::strcmp(values[4], "auto") != 0) return ESP_ERR_INVALID_ARG;
    const bool ok = std::strcmp(values[5], "ok") == 0;
    const bool unavailable = std::strcmp(values[5], "unavailable") == 0;
    if (!ok && !unavailable) return ESP_ERR_INVALID_ARG;
    int64_t epoch = 0;
    int offset = 0;
    if (ok) {
        if (std::strlen(values[6]) != 10 || std::strspn(values[6], "0123456789") != 10)
            return ESP_ERR_INVALID_ARG;
        for (size_t i = 0; i < 10; ++i) epoch = epoch * 10 + (values[6][i] - '0');
        if (epoch < 1704067200LL || epoch > 4102444799LL) return ESP_ERR_INVALID_ARG;
        const auto size = std::strlen(values[7]);
        if (size < 2 || size > 4 || (values[7][0] != '+' && values[7][0] != '-') ||
            std::strspn(values[7] + 1, "0123456789") != size - 1 ||
            (size > 2 && values[7][1] == '0')) return ESP_ERR_INVALID_ARG;
        for (size_t i = 1; i < size; ++i) offset = offset * 10 + (values[7][i] - '0');
        if (offset > 840 || (offset == 0 && values[7][0] != '+')) return ESP_ERR_INVALID_ARG;
        if (values[7][0] == '-') offset = -offset;
    } else if (std::strcmp(values[6], "0") != 0 || std::strcmp(values[7], "na") != 0) return ESP_ERR_INVALID_ARG;
    std::unique_lock<std::mutex> guard(s_mutex);
    const auto now = esp_timer_get_time();
    char address[16]{};
    if (!s_pc_time.waiting || s_pc_time.applying || now < s_pc_time.issued_at_us || now >= s_pc_time.deadline_us ||
        s_pc_time.attempt != s_link_snapshot.attempt_id || !s_link_present || s_candidate_present ||
        s_pending != Command::None || !LUNASHELL::codex_presence::ready_current(s_link_snapshot, now) ||
        std::strcmp(s_pc_time.address, s_link_snapshot.peer_ip_address) != 0 ||
        ntohs(source.sin_port) != kPluginPort || inet_ntop(AF_INET, &source.sin_addr, address, sizeof(address)) == nullptr ||
        std::strcmp(address, s_pc_time.address) != 0 || std::strcmp(values[0], s_link_snapshot.device_id) != 0 ||
        std::strcmp(values[1], s_link_snapshot.paired_pc_id) != 0 || std::strcmp(values[2], s_pc_time.nonce) != 0 ||
        std::strcmp(values[3], s_pc_time.id) != 0 || manual != s_pc_time.manual) return ESP_ERR_INVALID_STATE;
    const int input_length = std::snprintf(s_event_proof_input, sizeof(s_event_proof_input),
        "time|%s|%s|%s|%s|%s|%s|%s|%s", values[0], values[1], values[2], values[3],
        values[4], values[5], values[6], values[7]);
    if (input_length <= 0 || static_cast<size_t>(input_length) >= sizeof(s_event_proof_input)) return ESP_ERR_INVALID_SIZE;
    const auto proof_error = verifyEventProofLocked(values[8]);
    wipe(s_event_proof_input, sizeof(s_event_proof_input));
    if (proof_error != ESP_OK) return proof_error;
    // Consume before leaving the owner lock; a duplicate can never apply a second correction.
    s_pc_time.waiting = false;
    s_pc_time.applying = true;
    guard.unlock();
    const esp_err_t outcome = unavailable ? ESP_ERR_NOT_FOUND : LUNASHELL_time_sync_from_pc(epoch, offset);
    guard.lock();
    s_pc_time.applying = false;
    s_link_snapshot.pc_time_state = outcome == ESP_OK ? LUNASHELL::PcTimeSyncState::Applied : LUNASHELL::PcTimeSyncState::Failed;
    s_link_snapshot.pc_time_error = outcome;
    const auto publication_error = publishLinkObservationLocked();
    if (outcome != ESP_OK) ESP_LOGW(kTag, "CCP PC time synchronization failed (%s)", esp_err_to_name(outcome));
    return outcome != ESP_OK ? outcome : publication_error;
}

// payload: Bounded signed CLOCK request received by the sole CCP socket owner.
// source: Exact active READY address and fixed plugin port.
// Exception: Rejects identity/proof/replay errors before I/O; returns original settings or ACK errors.
esp_err_t acceptClock(const char *payload, const sockaddr_in &source)
{
    const char *names[] = {"device", "pc", "nonce", "id", "op", "offset", "enabled", "start", "end", "proof"};
    char *values[10]{};
    if (!parseEventFields(payload, "CCP1|CLOCK|", names, 10, values)) {
        return ESP_ERR_INVALID_ARG;
    }
    LUNASHELL::ClockRemoteOperation operation;
    if (std::strcmp(values[4], "read") == 0) {
        operation = LUNASHELL::ClockRemoteOperation::Read;
    } else if (std::strcmp(values[4], "set") == 0) {
        operation = LUNASHELL::ClockRemoteOperation::Configure;
    } else {
        return ESP_ERR_INVALID_ARG;
    }
    int requested[4]{};
    if (std::strcmp(values[5], "keep") == 0) {
        requested[0] = LUNASHELL::kClockOffsetUnchanged;
    } else if (!parseClockOffset(values[5], requested[0])) {
        return ESP_ERR_INVALID_ARG;
    }
    for (size_t index = 1; index < 4; ++index) {
        if (!parseClockSetting(values[index + 5], requested[index])) {
            return ESP_ERR_INVALID_ARG;
        }
    }
    uint8_t identity[16]{};
    if (decodeHex(values[3], identity, sizeof(identity)) != ESP_OK) {
        return ESP_ERR_INVALID_ARG;
    }
    std::unique_lock<std::mutex> guard(s_mutex);
    if (!s_link_present || s_candidate_present || s_pending != Command::None ||
        s_link_snapshot.state != State::Connected || ntohs(source.sin_port) != kPluginPort ||
        std::strcmp(values[0], s_link_snapshot.device_id) != 0 ||
        std::strcmp(values[1], s_link_snapshot.paired_pc_id) != 0 ||
        std::strcmp(values[2], s_ready_nonce) != 0 ||
        std::strcmp(values[2], s_clock_consumed_nonce) == 0 ||
        std::strcmp(values[3], s_clock_consumed_id) == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    char address[16]{};
    if (inet_ntop(AF_INET, &source.sin_addr, address, sizeof(address)) == nullptr) {
        return ESP_FAIL;
    }
    if (std::strcmp(address, s_link_snapshot.peer_ip_address) != 0) {
        return ESP_ERR_INVALID_STATE;
    }
    const int proof_length = std::snprintf(s_event_proof_input, sizeof(s_event_proof_input),
        "clock|%s|%s|%s|%s|%s|%s|%s|%s|%s", values[0], values[1], values[2], values[3],
        values[4], values[5], values[6], values[7], values[8]);
    if (proof_length <= 0 || static_cast<size_t>(proof_length) >= sizeof(s_event_proof_input)) {
        return ESP_ERR_INVALID_SIZE;
    }
    esp_err_t error = verifyEventProofLocked(values[9]);
    if (error != ESP_OK) {
        return error;
    }
    // Bound the operation to this association before any executor wait. Replaying
    // a write is never a retry policy, even if its durable acknowledgement is lost.
    std::memcpy(s_clock_consumed_nonce, values[2], sizeof(s_clock_consumed_nonce));
    std::memcpy(s_clock_consumed_id, values[3], sizeof(s_clock_consumed_id));
    const uint32_t attempt = s_link_snapshot.attempt_id;
    uint8_t admitted_key[32]{};
    std::memcpy(admitted_key, s_persisted_link.link_key, sizeof(admitted_key));
    guard.unlock();

    LUNASHELL::ClockPreferences preferences;
    bool initialized = false;
    error = LUNASHELL::apply_remote_clock_preferences(operation, requested[0], requested[1],
        requested[2], requested[3], preferences, initialized);
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "CCP CLOCK operation=%s rejected (%s)", values[4], esp_err_to_name(error));
    }
    esp_err_t readback_error = LUNASHELL::read_remote_clock_preferences(preferences, initialized);
    int16_t observed_offset = 0;
    if (readback_error == ESP_OK && !LUNASHELL::configured_clock_offset(preferences, observed_offset)) {
        readback_error = ESP_ERR_INVALID_STATE;
    }
    if (readback_error != ESP_OK) {
        ESP_LOGE(kTag, "CCP CLOCK result unavailable (%s)", esp_err_to_name(readback_error));
        if (error == ESP_OK) {
            error = readback_error;
        }
    }
    const int actual_initialized = readback_error == ESP_OK ? static_cast<int>(initialized) : -1;
    char actual_offset[8] = "na";
    if (readback_error == ESP_OK) std::snprintf(actual_offset, sizeof(actual_offset), "%+d", observed_offset);
    const int actual_enabled = readback_error == ESP_OK ? static_cast<int>(preferences.quiet_hours_enabled) : -1;
    const int actual_start = readback_error == ESP_OK ? preferences.quiet_start_minute : -1;
    const int actual_end = readback_error == ESP_OK ? preferences.quiet_end_minute : -1;
    const char *status = error == ESP_OK ? "applied" : "rejected";
    guard.lock();
    if (!s_link_present || s_candidate_present || s_pending != Command::None ||
        s_link_snapshot.state != State::Connected || attempt != s_link_snapshot.attempt_id ||
        !constantTimeEqual(admitted_key, s_persisted_link.link_key, sizeof(admitted_key))) {
        wipe(admitted_key, sizeof(admitted_key));
        return error != ESP_OK ? error : ESP_ERR_INVALID_STATE;
    }
    // Reuse worker-owned scratch instead of adding a 900-byte packet/proof
    // frame above nested clock publication, settings and crypto calls.
    auto &input = s_event_proof_input;
    const int length = std::snprintf(input, sizeof(input), "clock-ack|%s|%s|%s|%s|%s|%s|%ld|%d|%s|%d|%d|%d",
        values[0], values[1], values[2], values[3], values[4], status, static_cast<long>(error),
        actual_initialized, actual_offset, actual_enabled, actual_start, actual_end);
    uint8_t proof[32]{};
    esp_err_t ack_error = length > 0 && static_cast<size_t>(length) < sizeof(input)
        ? hmacSha256(admitted_key, sizeof(admitted_key), input, proof) : ESP_ERR_INVALID_SIZE;
    char proof_hex[65]{};
    if (ack_error == ESP_OK) {
        ack_error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
    }
    auto &packet = s_event_ack_packet;
    const int packet_length = std::snprintf(packet, sizeof(packet),
        "CCP1|CLOCKACK|device=%s|pc=%s|nonce=%s|id=%s|op=%s|status=%s|error=%ld|initialized=%d|offset=%s|enabled=%d|start=%d|end=%d|proof=%s",
        values[0], values[1], values[2], values[3], values[4], status, static_cast<long>(error),
        actual_initialized, actual_offset, actual_enabled, actual_start, actual_end, proof_hex);
    if (ack_error == ESP_OK) {
        ack_error = packet_length > 0 && static_cast<size_t>(packet_length) < sizeof(packet)
            ? sendDatagram(packet, source.sin_addr, ntohs(source.sin_port), "CCP CLOCKACK")
            : ESP_ERR_INVALID_SIZE;
    }
    wipe(admitted_key, sizeof(admitted_key));
    wipe(proof, sizeof(proof));
    wipe(input, sizeof(input));
    wipe(packet, sizeof(packet));
    if (ack_error != ESP_OK) {
        ESP_LOGE(kTag, "CCP CLOCK acknowledgement failed (%s)", esp_err_to_name(ack_error));
    }
    return error != ESP_OK ? error : ack_error;
}

#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
// payload: Bounded DEBUG envelope received by the existing CCP socket owner.
// source: Exact authenticated current READY endpoint.
// Exception: Rejects malformed, replayed, stale, unauthenticated or busy requests.
esp_err_t acceptDebugScreen(const char *payload, const sockaddr_in &source)
{
    const char *names[] = {"device", "pc", "nonce", "id", "mode", "scroll", "proof"};
    char *values[7]{};
    if (!parseEventFields(payload, "CCP1|DEBUG|", names, 7, values)) {
        return ESP_ERR_INVALID_ARG;
    }
    std::lock_guard<std::mutex> guard(s_mutex);
    if (!s_link_present || s_candidate_present || s_pending != Command::None ||
        s_link_snapshot.state != State::Connected || ntohs(source.sin_port) != kPluginPort ||
        std::strcmp(values[0], s_link_snapshot.device_id) != 0 ||
        std::strcmp(values[1], s_link_snapshot.paired_pc_id) != 0 ||
        std::strcmp(values[2], s_ready_nonce) != 0 ||
        std::strcmp(values[2], s_debug_consumed_nonce) == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    char address[16]{};
    if (inet_ntop(AF_INET, &source.sin_addr, address, sizeof(address)) == nullptr) {
        return ESP_FAIL;
    }
    if (std::strcmp(address, s_link_snapshot.peer_ip_address) != 0) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t identity[16]{};
    if (decodeHex(values[3], identity, sizeof(identity)) != ESP_OK) {
        return ESP_ERR_INVALID_ARG;
    }
    LUNASHELL::CodexDebugScreen screen;
    if (std::strcmp(values[4], "character") == 0) {
        screen = LUNASHELL::CodexDebugScreen::Character;
    } else if (std::strcmp(values[4], "normal") == 0) {
        screen = LUNASHELL::CodexDebugScreen::Normal;
    } else {
        ESP_LOGE(kTag, "Diagnostic mode rejected: mode=%s cause=%s", values[4],
            esp_err_to_name(ESP_ERR_INVALID_ARG));
        return ESP_ERR_INVALID_ARG;
    }
    if (std::strcmp(values[5], "0") != 0) {
        ESP_LOGE(kTag, "Diagnostic scroll rejected: value=%s cause=%s", values[5],
            esp_err_to_name(ESP_ERR_INVALID_ARG));
        return ESP_ERR_INVALID_ARG;
    }
    const int length = std::snprintf(s_event_proof_input, sizeof(s_event_proof_input),
        "debug|%s|%s|%s|%s|%s|%s", values[0], values[1], values[2], values[3], values[4], values[5]);
    if (length <= 0 || static_cast<size_t>(length) >= sizeof(s_event_proof_input)) {
        return ESP_ERR_INVALID_SIZE;
    }
    const esp_err_t error = verifyEventProofLocked(values[6]);
    if (error != ESP_OK) {
        return error;
    }
    const int64_t now_us = esp_timer_get_time();
    if (s_debug_screen.pending && now_us < s_debug_screen.deadline_us) {
        return ESP_ERR_INVALID_STATE;
    }
    s_debug_screen = {};
    s_debug_screen.request.screen = screen;
    std::memcpy(s_debug_screen.request.request_id, values[3], 33);
    std::memcpy(s_debug_screen.nonce, values[2], 33);
    std::memcpy(s_debug_consumed_nonce, values[2], 33);
    std::memcpy(s_debug_screen.mode, values[4], std::strlen(values[4]) + 1);
    s_debug_screen.source = source;
    s_debug_screen.deadline_us = now_us + 4000000;
    s_debug_screen.pairing_attempt_id = s_link_snapshot.attempt_id;
    s_debug_screen.pending = true;
    return ESP_OK;
}

// payload: Bounded authenticated animation request.
// source: Current authenticated READY endpoint.
// Exception: Rejects malformed, stale, replayed and busy requests.
esp_err_t acceptAnimation(const char *payload, const sockaddr_in &source)
{
    const char *names[] = {"device", "pc", "nonce", "id", "scene", "op", "proof"};
    char *values[7]{};
    if (!parseEventFields(payload, "CCP1|ANIM|", names, 7, values)) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> guard(s_mutex);
    if (!s_link_present || s_candidate_present || s_pending != Command::None ||
        s_link_snapshot.state != State::Connected || ntohs(source.sin_port) != kPluginPort ||
        std::strcmp(values[0], s_link_snapshot.device_id) != 0 ||
        std::strcmp(values[1], s_link_snapshot.paired_pc_id) != 0 ||
        std::strcmp(values[2], s_ready_nonce) != 0 ||
        std::strcmp(values[2], s_animation_consumed_nonce) == 0) return ESP_ERR_INVALID_STATE;
    const int64_t received_at_us = esp_timer_get_time();
    if (s_last_ready_at_us <= 0 || received_at_us < s_last_ready_at_us ||
        received_at_us - s_last_ready_at_us >= kReadyExpiryUs) return ESP_ERR_TIMEOUT;
    char address[16]{};
    if (inet_ntop(AF_INET, &source.sin_addr, address, sizeof(address)) == nullptr) return ESP_FAIL;
    if (std::strcmp(address, s_link_snapshot.peer_ip_address) != 0) return ESP_ERR_INVALID_STATE;
    uint8_t identity[16]{};
    if (decodeHex(values[3], identity, sizeof(identity)) != ESP_OK) return ESP_ERR_INVALID_ARG;
    static constexpr const char *scenes[] = {"idle", "listening_question", "thinking", "working",
        "reply_idea", "error_exclamation", "sleep", "waking", "idle_heart", "idle_sweat",
        "error_tension", "thinking_question", "listening_exclamation"};
    static constexpr const char *operations[] = {"select", "play", "pause", "restart", "normal"};
    size_t scene = 0;
    while (scene < std::size(scenes) && std::strcmp(values[4], scenes[scene]) != 0) ++scene;
    size_t op = 0;
    while (op < std::size(operations) && std::strcmp(values[5], operations[op]) != 0) ++op;
    if (scene == std::size(scenes) || op == std::size(operations)) return ESP_ERR_INVALID_ARG;
    const int length = std::snprintf(s_event_proof_input, sizeof(s_event_proof_input),
        "anim|%s|%s|%s|%s|%s|%s", values[0], values[1], values[2], values[3], values[4], values[5]);
    if (length <= 0 || static_cast<size_t>(length) >= sizeof(s_event_proof_input)) return ESP_ERR_INVALID_SIZE;
    const esp_err_t error = verifyEventProofLocked(values[6]);
    if (error != ESP_OK) return error;
    const int64_t now_us = esp_timer_get_time();
    if (s_animation.pending && now_us < s_animation.deadline_us) return ESP_ERR_INVALID_STATE;
    s_animation = {};
    s_animation.request.scene = static_cast<LUNASHELL::CodexAnimationScene>(scene);
    s_animation.request.operation = static_cast<LUNASHELL::CodexAnimationOperation>(op);
    std::memcpy(s_animation.request.request_id, values[3], 33);
    std::memcpy(s_animation.nonce, values[2], 33);
    std::memcpy(s_animation_consumed_nonce, values[2], 33);
    std::strcpy(s_animation.scene, values[4]);
    std::strcpy(s_animation.op, values[5]);
    s_animation.source = source;
    s_animation.deadline_us = now_us + 4000000;
    s_animation.pairing_attempt_id = s_link_snapshot.attempt_id;
    s_animation.pending = true;
    return ESP_OK;
}

// No parameters: the socket worker signs completed animation acknowledgements.
void maintainAnimation()
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (!s_animation.pending) return;
    if (esp_timer_get_time() >= s_animation.deadline_us || !s_link_present ||
        s_link_snapshot.state != State::Connected || s_pending != Command::None || s_candidate_present ||
        s_animation.pairing_attempt_id != s_link_snapshot.attempt_id) {
        s_animation = {};
        return;
    }
    if (!s_animation.complete) return;
    const char *status = s_animation.result == ESP_OK ? "applied" : "rejected";
    char input[384]{};
    const int length = std::snprintf(input, sizeof(input), "anim-ack|%s|%s|%s|%s|%s|%s|%s|%ld",
        s_link_snapshot.device_id, s_link_snapshot.paired_pc_id, s_animation.nonce,
        s_animation.request.request_id, s_animation.scene, s_animation.op, status, static_cast<long>(s_animation.result));
    uint8_t proof[32]{};
    esp_err_t error = length > 0 && static_cast<size_t>(length) < sizeof(input)
        ? hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), input, proof) : ESP_ERR_INVALID_SIZE;
    char proof_hex[65]{};
    if (error == ESP_OK) error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
    char packet[kMaximumDatagramBytes + 1]{};
    const int size = std::snprintf(packet, sizeof(packet),
        "CCP1|ANIMACK|device=%s|pc=%s|nonce=%s|id=%s|scene=%s|op=%s|status=%s|error=%ld|proof=%s",
        s_link_snapshot.device_id, s_link_snapshot.paired_pc_id, s_animation.nonce,
        s_animation.request.request_id, s_animation.scene, s_animation.op, status,
        static_cast<long>(s_animation.result), proof_hex);
    if (error == ESP_OK) error = size > 0 && static_cast<size_t>(size) < sizeof(packet)
        ? sendDatagram(packet, s_animation.source.sin_addr, ntohs(s_animation.source.sin_port), "CCP ANIMACK")
        : ESP_ERR_INVALID_SIZE;
    wipe(proof, sizeof(proof));
    if (error != ESP_OK) ESP_LOGE(kTag, "CCP animation acknowledgement failed (%s)", esp_err_to_name(error));
    s_animation = {};
}

// No parameters: only the CCP worker signs and sends completed Debug acknowledgements.
// Exception: Logs actual ACK send/crypto failures and never fabricates delivery.
void maintainDebugScreen()
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (!s_debug_screen.pending) {
        return;
    }
    if (esp_timer_get_time() >= s_debug_screen.deadline_us || !s_link_present ||
        s_link_snapshot.state != State::Connected || s_pending != Command::None || s_candidate_present ||
        s_debug_screen.pairing_attempt_id != s_link_snapshot.attempt_id) {
        ESP_LOGW(kTag, "CCP Debug request retired before acknowledgement");
        s_debug_screen = {};
        return;
    }
    if (!s_debug_screen.complete) {
        return;
    }
    char input[384]{};
    const char *status = s_debug_screen.result == ESP_OK ? "applied" : "rejected";
    const int length = std::snprintf(input, sizeof(input), "debug-ack|%s|%s|%s|%s|%s|%u|%s|%ld|%u",
        s_link_snapshot.device_id, s_link_snapshot.paired_pc_id, s_debug_screen.nonce,
        s_debug_screen.request.request_id, s_debug_screen.mode, s_debug_screen.request.scroll,
        status, static_cast<long>(s_debug_screen.result), s_debug_screen.channel_count);
    uint8_t proof[32]{};
    esp_err_t error = length > 0 && static_cast<size_t>(length) < sizeof(input)
        ? hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), input, proof)
        : ESP_ERR_INVALID_SIZE;
    char proof_hex[65]{};
    if (error == ESP_OK) {
        error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
    }
    char packet[kMaximumDatagramBytes + 1]{};
    const int packet_length = std::snprintf(packet, sizeof(packet),
        "CCP1|DEBUGACK|device=%s|pc=%s|nonce=%s|id=%s|mode=%s|scroll=%u|status=%s|error=%ld|count=%u|proof=%s",
        s_link_snapshot.device_id, s_link_snapshot.paired_pc_id, s_debug_screen.nonce,
        s_debug_screen.request.request_id, s_debug_screen.mode, s_debug_screen.request.scroll,
        status, static_cast<long>(s_debug_screen.result), s_debug_screen.channel_count, proof_hex);
    if (error == ESP_OK) {
        error = packet_length > 0 && static_cast<size_t>(packet_length) < sizeof(packet)
            ? sendDatagram(packet, s_debug_screen.source.sin_addr, ntohs(s_debug_screen.source.sin_port), "CCP DEBUGACK")
            : ESP_ERR_INVALID_SIZE;
    }
    wipe(proof, sizeof(proof));
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "CCP Debug acknowledgement failed (%s)", esp_err_to_name(error));
        publishLocked(State::Connected, error);
    }
    s_debug_screen = {}; // No automatic replay of a view mutation or its ambiguous ACK.
}
#endif

// request_id: Exact retired question or explicitly dismissed informational ticket.
// state: Actual terminal question state; None is informational only for the retained dismissed identity.
// Exception: Returns original crypto/transport errors; caller holds s_mutex on the CCP worker.
esp_err_t sendTerminalEventAckLocked(const char *request_id, LUNASHELL::CodexEventState state)
{
    const char *token = LUNASHELL::codexEventTerminalToken(state);
    if (token == nullptr && state == LUNASHELL::CodexEventState::None &&
        s_dismissed_event_id[0] != '\0' && std::strcmp(request_id, s_dismissed_event_id) == 0) {
        token = "dismissed";
    }
    if (token == nullptr) {
        return ESP_OK; // No closed question is available to acknowledge.
    }
    // The CCP worker owns both shared scratch buffers while holding s_mutex.
    // Keep the bounded packet off the nested receive stack; proof storage is 97 bytes.
    const int length = std::snprintf(s_event_proof_input, sizeof(s_event_proof_input),
        "event-ack|%s|%s|%s|%s|%s", s_link_snapshot.device_id,
        s_link_snapshot.paired_pc_id, s_ready_nonce, request_id, token);
    uint8_t proof[32]{};
    char proof_hex[65]{};
    esp_err_t error = length > 0 && static_cast<size_t>(length) < sizeof(s_event_proof_input)
        ? hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), s_event_proof_input, proof)
        : ESP_ERR_INVALID_SIZE;
    if (error == ESP_OK) {
        error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
    }
    if (error == ESP_OK) {
        const int size = std::snprintf(s_event_ack_packet, sizeof(s_event_ack_packet),
            "CCP1|EVENTACK|device=%s|pc=%s|nonce=%s|id=%s|state=%s|proof=%s",
            s_link_snapshot.device_id, s_link_snapshot.paired_pc_id, s_ready_nonce, request_id, token, proof_hex);
        in_addr address{};
        if (size <= 0 || static_cast<size_t>(size) >= sizeof(s_event_ack_packet)) {
            error = ESP_ERR_INVALID_SIZE;
        } else if (inet_pton(AF_INET, s_link_snapshot.peer_ip_address, &address) != 1) {
            error = ESP_ERR_INVALID_STATE;
        } else {
            error = sendDatagram(s_event_ack_packet, address, kPluginPort, "CCP EVENTACK");
        }
    }
    wipe(proof, sizeof(proof));
    wipe(proof_hex, sizeof(proof_hex));
    wipe(s_event_ack_packet, sizeof(s_event_ack_packet));
    wipe(s_event_proof_input, sizeof(s_event_proof_input));
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "CCP terminal observation ACK failed; next EVENT retries (%s)", esp_err_to_name(error));
    }
    return error;
}

// request: One scoped compact page requested by the display.
// Exception: Called with s_mutex held by the network worker; no request is acknowledged on send.
esp_err_t sendChatPageRequestLocked(const LUNASHELL::compact_chats::Request &request)
{
    const char *view = request.view == LUNASHELL::compact_chats::View::Chats ? "chats" : "events";
    const auto seq = static_cast<unsigned long long>(request.seq);
    const auto chat = static_cast<unsigned long long>(request.chat);
    const auto anchor = static_cast<unsigned long long>(request.anchor);
    const auto offset = static_cast<unsigned>(request.offset);
    const char *device = s_link_snapshot.device_id;
    const char *pc = s_link_snapshot.paired_pc_id;
    auto &input = s_event_proof_input;
    const int n = std::snprintf(input, sizeof(input), "chat-cap-v1|%s|%s|%s|%016llx|%s|%016llx|%u|%016llx",
        device, pc, s_ready_nonce, seq, view, chat, offset, anchor);
    uint8_t digest[32]{};
    char hex[65]{};
    esp_err_t error = n > 0 && static_cast<size_t>(n) < sizeof(input) ?
        hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), input, digest) : ESP_ERR_INVALID_SIZE;
    if (error == ESP_OK) error = encodeHex(digest, sizeof(digest), hex, sizeof(hex));
    if (error == ESP_OK) {
        auto &packet = s_event_ack_packet;
        const auto bytes = std::snprintf(packet, sizeof(packet),
            "CCP1|CHATCAP|device=%s|pc=%s|nonce=%s|seq=%016llx|view=%s|chat=%016llx|offset=%u|anchor=%016llx|proof=%s",
            device, pc, s_ready_nonce, seq, view, chat, offset, anchor, hex);
        in_addr address{};
        if (bytes <= 0 || static_cast<size_t>(bytes) >= sizeof(packet)) error = ESP_ERR_INVALID_SIZE;
        else if (inet_pton(AF_INET, s_link_snapshot.peer_ip_address, &address) != 1) error = ESP_ERR_INVALID_STATE;
        else error = sendDatagram(packet, address, kPluginPort, "CCP CHATCAP");
        wipe(packet, sizeof(packet));
    }
    wipe(input, sizeof(input));
    wipe(digest, sizeof(digest));
    wipe(hex, sizeof(hex));
    return error;
}

// text: Exactly sixteen canonical lowercase hexadecimal digits from the wire.
// value: Decoded identifier; zero fields are constrained by the authenticated pending request.
bool chatToken(const char *text, uint64_t &value)
{
    if (std::strlen(text) != 16) return false;
    value = 0;
    for (size_t i = 0; i < 16; ++i) {
        const char c = text[i];
        unsigned digit;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
        else return false;
        value = (value << 4) | digit;
    }
    return true;
}

// payload: One compact, authenticated PC page. source: Endpoint of the established association.
// Exception: Rejects unsolicited, expired or malformed packets without changing the visible page.
esp_err_t acceptChatPage(const char *payload, const sockaddr_in &source)
{
    static constexpr const char *names[] = {"device","pc","nonce","seq","view","chat","offset","anchor","data","proof"};
    char *values[10]{};
    if (!parseEventFields(payload, "CCP1|CHATPAGE|", names, 10, values)) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> guard(s_mutex);
    auto error = admitEventEnvelopeLocked(source, values[0], values[1], values[2], InboundCommand::Maintenance);
    if (error != ESP_OK) return error;
    const int64_t now = esp_timer_get_time();
    if (!LUNASHELL::codex_presence::ready_current(s_link_snapshot, now)) return ESP_ERR_TIMEOUT;
    const int n = std::snprintf(s_event_proof_input, sizeof(s_event_proof_input),
        "chat-page-v1|%s|%s|%s|%s|%s|%s|%s|%s|%s", values[0], values[1], values[2], values[3],
        values[4], values[5], values[6], values[7], values[8]);
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(s_event_proof_input)) return ESP_ERR_INVALID_SIZE;
    error = verifyEventProofLocked(values[9]);
    if (error != ESP_OK) return error;
    LUNASHELL::compact_chats::Request requested{};
    if (std::strcmp(values[4], "events") == 0) requested.view = LUNASHELL::compact_chats::View::Events;
    else if (std::strcmp(values[4], "chats") != 0) return ESP_ERR_INVALID_ARG;
    if (std::strcmp(values[6], "1") == 0) requested.offset = 1;
    else if (std::strcmp(values[6], "0") != 0) return ESP_ERR_INVALID_ARG;
    if (!chatToken(values[3], requested.seq) || !chatToken(values[5], requested.chat) ||
        !chatToken(values[7], requested.anchor)) return ESP_ERR_INVALID_ARG;
    return LUNASHELL::compact_chats::receive(requested, values[8], now);
}

// payload: Complete bounded INBOX envelope, never logged with chat text.
// source: Observed UDP endpoint matched against the current authenticated READY.
// Exception: Returns envelope, authentication, schema or publication errors.
esp_err_t acceptInbox(const char *payload, const sockaddr_in &source)
{
    static constexpr const char *names[] = {"device", "pc", "nonce", "requested", "dismiss", "data", "proof"};
    char *values[7]{};
    if (!parseEventFields(payload, "CCP1|INBOX|", names, 7, values)) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> guard(s_mutex);
    auto error = admitEventEnvelopeLocked(source, values[0], values[1], values[2], InboundCommand::Maintenance);
    if (error != ESP_OK) return error;
    char expected_offset[4]{};
    std::snprintf(expected_offset, sizeof(expected_offset), "%u", unsigned(s_inbox_requested_offset));
    if (!s_inbox_requested || std::strcmp(values[3], expected_offset) != 0 ||
        std::strcmp(values[4], s_inbox_dismiss) != 0) return ESP_ERR_INVALID_STATE;
    const int size = std::snprintf(s_event_proof_input, sizeof(s_event_proof_input),
        "inbox-v1|%s|%s|%s|%s|%s|%s", values[0], values[1], values[2], values[3], values[4], values[5]);
    if (size <= 0 || static_cast<size_t>(size) >= sizeof(s_event_proof_input)) return ESP_ERR_INVALID_SIZE;
    error = verifyEventProofLocked(values[6]);
    if (error != ESP_OK) return error;
    auto &observation = s_inbox_candidate;
    error = LUNASHELL::decodeCodexInboxPage(values[5], std::strlen(values[5]), observation);
    if (error != ESP_OK || observation.offset > s_inbox_requested_offset) {
        return error != ESP_OK ? error : ESP_ERR_INVALID_ARG;
    }
    if (s_inbox_offset != s_inbox_requested_offset) return ESP_ERR_INVALID_STATE;
    const int64_t now = esp_timer_get_time();
    observation.last_attempt_at_us = observation.last_success_at_us = now;
    observation.data_valid = true;
    observation.data_stale = false;
    observation.last_error = ESP_OK;
    observation.health = LUNASHELL::DeviceHealth::Ready;
    const char *acknowledged = std::strcmp(s_inbox_dismiss, "00000000000000000000000000000000") == 0
        ? s_inbox_observation.acknowledged_reply : s_inbox_dismiss;
    std::memcpy(observation.acknowledged_reply, acknowledged, sizeof(observation.acknowledged_reply));
    error = LUNASHELL::DeviceSnapshotService::instance().reportCodexInbox(observation);
    if (error == ESP_OK) {
        s_inbox_observation = observation;
        s_inbox_offset = observation.offset;
        s_inbox_requested = false;
        std::memset(s_inbox_dismiss, '0', 32);
    }
    return error;
}

// payload: Authenticated capability reply for this READY nonce.
// source: Exact PC endpoint bound to the active association.
// Exception: Returns envelope, proof or canonical snapshot publication errors.
esp_err_t acceptPcAlertAcknowledgement(const char *payload, const sockaddr_in &source)
{
    static constexpr const char *names[] = {"device", "pc", "nonce", "status", "proof"};
    char *values[5]{};
    if (!parseEventFields(payload, "CCP1|PCALERTACK|", names, 5, values)) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> guard(s_mutex);
    auto error = admitEventEnvelopeLocked(source, values[0], values[1], values[2], InboundCommand::Maintenance);
    if (error != ESP_OK) return error;
    if (std::strcmp(values[3], "none") != 0 && std::strcmp(values[3], "ordinary") != 0 &&
        std::strcmp(values[3], "sent") != 0) return ESP_ERR_INVALID_ARG;
    const int length = std::snprintf(s_event_proof_input, sizeof(s_event_proof_input),
        "pc-alert-ack-v1|%s|%s|%s|%s", values[0], values[1], values[2], values[3]);
    if (length <= 0 || static_cast<size_t>(length) >= sizeof(s_event_proof_input)) return ESP_ERR_INVALID_SIZE;
    error = verifyEventProofLocked(values[4]);
    if (error != ESP_OK) return error;
#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
    s_pc_alert_retry_pending = false;
    if (s_pc_alert_inbox_deferred) {
        // One signed request per nonce: never replay a possibly admitted dismiss.
        s_pc_alert_inbox_deferred = false;
        const auto inbox_error = sendInboxCapabilityLocked(s_pc_alert_retry_ready, s_pc_alert_retry_source);
        if (inbox_error != ESP_OK) ESP_LOGW(kTag, "Optional CCP inbox capability failed (%s)", esp_err_to_name(inbox_error));
    }
#endif
    // Capability ACK confirms negotiation only, never event admission or display.
    return ESP_OK;
}

// device: Current authenticated device identity.
// request_id: Immutable ticket identity bound to this optional speech segment.
// Exception: Returns speech admission, content or sequence errors. A local opt-out drops
// the voice trailer independently when the ticket also carries an authenticated preview.
esp_err_t admitReplySpeechLocked(const char *device, const char *request_id)
{
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
    const auto options_error = LUNASHELL::DeviceSnapshotService::instance().readCodyOptionsObservation(s_find_speech_options);
    const auto &preferences = s_find_speech_options.preferences;
    if (!s_find_speech_requested || options_error != ESP_OK || !preferences.synth_voice_valid ||
        preferences.synth_voice_error != ESP_OK || !preferences.synth_voice_enabled || !LUNASHELL_audio_user_sounds_enabled()) {
        if (options_error != ESP_OK)
            ESP_LOGW(kTag, "CCP optional reply voice preference read failed (%s)", esp_err_to_name(options_error));
        return s_event_candidate.has_reply_preview ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    const auto error = decryptReplyTextLocked("cody-reply-speech-v1", device, request_id, s_event_encrypted_reply,
        &s_event_encrypted_reply, s_event_candidate.reply_speech, sizeof(s_event_candidate.reply_speech));
    if (error != ESP_OK) return error;
    if (!LUNASHELL::validCodexReplySpeech(s_event_candidate.reply_speech, s_event_encrypted_reply.length))
        return ESP_ERR_INVALID_RESPONSE;
    const uint16_t index = s_event_encrypted_reply.segment_index;
    if (index > 0) {
        char expected_ack[40]{};
        const int size = std::snprintf(expected_ack, sizeof(expected_ack), "%s:%u", request_id,
            static_cast<unsigned>(index - 1U));
        if (size <= 0 || static_cast<size_t>(size) >= sizeof(expected_ack) ||
            std::strcmp(s_find_speech_ack, expected_ack) != 0) return ESP_ERR_INVALID_RESPONSE;
    }
    s_event_candidate.reply_segment_index = index;
    s_event_candidate.reply_segment_count = s_event_encrypted_reply.segment_count;
    return ESP_OK;
#else
    (void)device;
    (void)request_id;
    return s_event_candidate.has_reply_preview ? ESP_OK : ESP_ERR_NOT_SUPPORTED;
#endif
}

// Clears private temporary copies when the serialized EVENT handler returns.
struct ReplyTextScratchGuard {
    ~ReplyTextScratchGuard()
    {
        wipePrivateReply(s_event_candidate);
        wipe(&s_event_encrypted_reply, sizeof(s_event_encrypted_reply));
        wipe(&s_event_encrypted_preview, sizeof(s_event_encrypted_preview));
    }
};

// payload: Complete bounded EVENT envelope, never logged as raw user content.
// source: Observed UDP endpoint matched against authenticated READY.
// Exception: Returns precise envelope/schema/replay/publication/wake errors.
esp_err_t acceptEvent(const char *payload, const sockaddr_in &source)
{
    static constexpr const char *names[] = {"device", "pc", "nonce", "id", "state", "ttl", "data", "proof"};
    char *values[8]{};
    if (!parseEventFields(payload, "CCP1|EVENT|", names, 8, values)) {
        return ESP_ERR_INVALID_ARG;
    }
    std::lock_guard<std::mutex> guard(s_mutex);
    ReplyTextScratchGuard scratch_guard;
    esp_err_t error = admitEventEnvelopeLocked(source, values[0], values[1], values[2], InboundCommand::Event);
    if (error != ESP_OK) {
        return error;
    }
    const int length = std::snprintf(s_event_proof_input, sizeof(s_event_proof_input),
        "event|%s|%s|%s|%s|%s|%s|%s", values[0], values[1], values[2], values[3], values[4], values[5], values[6]);
    if (length <= 0 || static_cast<size_t>(length) >= sizeof(s_event_proof_input)) {
        return ESP_ERR_INVALID_SIZE;
    }
    error = verifyEventProofLocked(values[7]);
    if (error != ESP_OK) {
        return error;
    }
    uint8_t request_bytes[16]{};
    uint16_t ttl = 0;
    LUNASHELL::CodexEventState state{};
    if (decodeHex(values[3], request_bytes, sizeof(request_bytes)) != ESP_OK ||
        !parseEventTtl(values[5], ttl) || !LUNASHELL::decodeCodexEventState(values[4], state)) {
        return ESP_ERR_INVALID_ARG;
    }
    using EventState = LUNASHELL::CodexEventState;
    const int64_t now = esp_timer_get_time();
    const bool absent = state == EventState::None || state == EventState::Rejected;
    if (absent && std::strcmp(values[6], "-") != 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!absent) {
        error = LUNASHELL::decodeCodexEventPayload(values[6], std::strlen(values[6]),
            s_event_candidate, &s_event_encrypted_reply,
            s_find_profile && s_find_exchange.committed ? &s_event_encrypted_preview : nullptr);
        if (error != ESP_OK) return error;
        if (s_event_encrypted_preview.length != 0) {
            // Reuse speech scratch until display text has validated and moved to its own storage.
            auto &scratch = s_event_candidate.reply_speech;
            error = decryptReplyTextLocked("cody-reply-preview-v1", values[0], values[3], s_event_encrypted_preview,
                nullptr, scratch, sizeof(scratch));
            if (error == ESP_OK) error = LUNASHELL::decodeCodexReplyPreview(
                reinterpret_cast<const uint8_t *>(scratch), s_event_encrypted_preview.length, s_event_candidate);
            wipe(scratch, sizeof(scratch));
            if (error != ESP_OK) return error;
        }
        if (s_event_encrypted_reply.length != 0) {
            error = admitReplySpeechLocked(values[0], values[3]);
            if (error != ESP_OK) return error;
        }
        if (std::strcmp(values[3], s_dismissed_event_id) == 0) {
            s_event_received_for_nonce = true;
            return sendTerminalEventAckLocked(s_dismissed_event_id, s_dismissed_event_state);
        }
    }
    if (s_park_request_id[0] != '\0' && std::strcmp(s_park_request_id, s_find_park_request_id) != 0) {
        // This authenticated response belongs to the FIND preceding the explicit Back action.
        return ESP_OK;
    }
    const bool freshness_changed = !s_event_snapshot.data_valid || s_event_snapshot.data_stale;
    LUNASHELL::CodexTransactionEffect effect;
    error = LUNASHELL::applyCodexEvent(eventTransactionLocked(), values[3], state, ttl,
        absent ? nullptr : &s_event_candidate, now, effect, s_find_selected_request_id);
    if (error != ESP_OK) {
        return error;
    }
    s_event_received_for_nonce = true;
    if (!absent && s_event_candidate.kind == LUNASHELL::CodexEventKind::Question && now > 0) {
        LUNASHELL::codex_recovery::observe(values[3], s_event_candidate.selected_id, state,
            static_cast<uint64_t>(now));
    }
    if (effect.clear_reply) {
        s_reply_pending = false;
    }
    // Canonical validity describes the authenticated observation, while the
    // portable engine owns transaction identity, selection, deadline and closure.
    if (effect.unavailable) {
        s_event_snapshot.data_valid = false;
        s_event_snapshot.data_stale = true;
        s_event_snapshot.health = LUNASHELL::DeviceHealth::Degraded;
        ESP_LOGW(kTag, "CCP question recipient unavailable (%s)", esp_err_to_name(ESP_ERR_NOT_FOUND));
    } else if (!absent || effect.changed) {
        s_event_snapshot.data_valid = true;
        s_event_snapshot.data_stale = false;
        s_event_snapshot.health = LUNASHELL::DeviceHealth::Ready;
        s_event_snapshot.last_success_at_us = now;
    }
    s_event_snapshot.last_attempt_at_us = now;
    if (effect.changed || (!absent && freshness_changed)) {
        ++s_event_snapshot.revision;
        ESP_LOGI(kTag, "CCP EVENT authenticated: kind=%u state=%u", static_cast<unsigned>(s_event_snapshot.kind),
            static_cast<unsigned>(s_event_snapshot.state));
    }
    error = publishEventLocked();
    if (error == ESP_OK && s_park_request_id[0] != '\0' &&
        std::strcmp(s_park_request_id, s_find_park_request_id) == 0) {
        s_park_request_id[0] = '\0'; // Only the EVENT answering this parked FIND releases the retry.
    }
    if (error == ESP_OK && effect.wake) {
        error = LUNASHELL_power_manager_note_codex_notification();
        if (error != ESP_OK) {
            s_event_snapshot.last_error = error;
            ++s_event_snapshot.revision;
            const esp_err_t publication_error = publishEventLocked();
            if (publication_error != ESP_OK) {
                ESP_LOGE(kTag, "CCP wake failure report failed (%s)", esp_err_to_name(publication_error));
            }
        }
    }
    if (error == ESP_OK && effect.acknowledge) {
        error = sendTerminalEventAckLocked(s_event_snapshot.request_id, s_event_snapshot.state);
    }
    return error;
}

// payload: Complete bounded acknowledgement for the exact confirmed response.
// source: Current paired endpoint; no unrelated sender can complete screen31.
// Exception: Returns authentication, identity, state, publication or terminal-ACK transport errors unchanged.
esp_err_t acceptReplyAck(const char *payload, const sockaddr_in &source)
{
    static constexpr const char *names[] = {"device", "pc", "nonce", "id", "choice", "status", "proof"};
    char *values[7]{};
    if (!parseEventFields(payload, "CCP1|REPLYACK|", names, 7, values)) {
        return ESP_ERR_INVALID_ARG;
    }
    std::lock_guard<std::mutex> guard(s_mutex);
    esp_err_t error = admitEventEnvelopeLocked(source, values[0], values[1], values[2], InboundCommand::ReplyAck);
    if (error != ESP_OK) {
        return error;
    }
    const int length = std::snprintf(s_event_proof_input, sizeof(s_event_proof_input),
        "reply-ack|%s|%s|%s|%s|%s|%s", values[0], values[1], values[2], values[3], values[4], values[5]);
    if (length <= 0 || static_cast<size_t>(length) >= sizeof(s_event_proof_input)) {
        return ESP_ERR_INVALID_SIZE;
    }
    error = verifyEventProofLocked(values[6]);
    if (error != ESP_OK) {
        return error;
    }
    const int64_t now = esp_timer_get_time();
    LUNASHELL::CodexTransactionEffect effect;
    error = LUNASHELL::applyCodexReplyAck(eventTransactionLocked(), values[3], values[4], values[5], now, effect);
    if (!effect.clear_reply) {
        return error; // Admission failed; no transaction mutation was published.
    }
    if (effect.changed) {
        ++s_event_snapshot.revision;
    }
    s_event_snapshot.last_attempt_at_us = now;
    s_event_snapshot.last_success_at_us = s_event_snapshot.last_attempt_at_us;
    s_event_snapshot.data_valid = true;
    s_event_snapshot.data_stale = false;
    s_event_snapshot.health = LUNASHELL::DeviceHealth::Ready;
    s_reply_pending = false;
    if (now > 0) LUNASHELL::codex_recovery::observe(values[3], values[4],
        s_event_snapshot.state, static_cast<uint64_t>(now));
    ESP_LOGI(kTag, "CCP reply acknowledgement: state=%u", static_cast<unsigned>(s_event_snapshot.state));
    const esp_err_t publication_error = publishEventLocked();
    const esp_err_t ack_error = publication_error == ESP_OK
        ? sendTerminalEventAckLocked(s_event_snapshot.request_id, s_event_snapshot.state) : publication_error;
    return error != ESP_OK ? error : ack_error;
}

// No parameters: worker retries only the already confirmed ID/choice, never a different action.
// Exception: Transport errors remain canonical; an uncertain send cannot report success.
void maintainEvent()
{
    std::lock_guard<std::mutex> guard(s_mutex);
    using EventState = LUNASHELL::CodexEventState;
    const int64_t now = esp_timer_get_time();
    if (now <= 0 || (s_event_clock_us > 0 && now < s_event_clock_us)) {
        // A clock discontinuity cannot extend an old deadline or authorize an
        // uncertain reply. The separately saved reference remains historical.
        s_event_clock_us = now > 0 ? now : 0;
        s_reply_pending = false;
        if (LUNASHELL::codexEventIsOpen(s_event_snapshot.state)) {
            s_event_snapshot.state = EventState::Rejected;
            s_event_snapshot.selection_request_id[0] = '\0';
            s_event_snapshot.data_valid = false;
            s_event_snapshot.data_stale = true;
            s_event_snapshot.health = LUNASHELL::DeviceHealth::Degraded;
            s_event_snapshot.last_error = ESP_ERR_INVALID_STATE;
            ++s_event_snapshot.revision;
            const auto error = publishEventLocked();
            if (error != ESP_OK) {
                ESP_LOGE(kTag, "CCP clock discontinuity publication failed (%s)", esp_err_to_name(error));
            }
        }
        return;
    }
    s_event_clock_us = now;
    LUNASHELL::CodexTransactionEffect effect;
    LUNASHELL::expireCodexTransaction(eventTransactionLocked(), now, effect);
    bool changed = effect.changed;
    if (effect.clear_reply) {
        s_reply_pending = false;
        ESP_LOGI(kTag, "CCP transaction lifetime ended: state=%u", static_cast<unsigned>(s_event_snapshot.state));
    }
    if (s_event_snapshot.state != EventState::None && s_event_snapshot.data_valid &&
        now - s_event_snapshot.last_success_at_us >= kReadyExpiryUs) {
        s_event_snapshot.data_valid = false;
        s_event_snapshot.data_stale = true;
        s_event_snapshot.health = LUNASHELL::DeviceHealth::Degraded;
        s_event_snapshot.last_error = ESP_ERR_TIMEOUT;
        changed = true;
    }
    const bool reply_due = s_reply_pending && s_pending == Command::None && s_link_present &&
        !s_candidate_present && s_storage_error == ESP_OK && s_ready_nonce[0] != '\0' &&
        LUNASHELL::codex_presence::ready_current(s_link_snapshot, now) && now >= s_next_reply_at_us;
    const auto durable = reply_due ? LUNASHELL::codex_recovery::answer_ready(
        s_event_snapshot.request_id, s_event_snapshot.selected_id) : ESP_ERR_NOT_FINISHED;
    if (reply_due && durable != ESP_OK && durable != ESP_ERR_NOT_FINISHED &&
        durable != s_event_snapshot.last_error) {
        s_event_snapshot.last_error = durable;
        changed = true;
    }
    if (reply_due && durable == ESP_OK) {
        s_next_reply_at_us = now + kFindIntervalUs;
        char input[256]{};
        const int input_size = std::snprintf(input, sizeof(input), "reply|%s|%s|%s|%s|%s",
            s_link_snapshot.device_id, s_link_snapshot.paired_pc_id, s_ready_nonce,
            s_event_snapshot.request_id, s_event_snapshot.selected_id);
        uint8_t proof[32]{};
        char proof_hex[65]{};
        esp_err_t error = input_size > 0 && static_cast<size_t>(input_size) < sizeof(input)
            ? hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), input, proof)
            : ESP_ERR_INVALID_SIZE;
        if (error == ESP_OK) {
            error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
        }
        char packet[kMaximumDatagramBytes + 1]{};
        if (error == ESP_OK) {
            const int size = std::snprintf(packet, sizeof(packet),
                "CCP1|REPLY|device=%s|pc=%s|nonce=%s|id=%s|choice=%s|proof=%s",
                s_link_snapshot.device_id, s_link_snapshot.paired_pc_id, s_ready_nonce,
                s_event_snapshot.request_id, s_event_snapshot.selected_id, proof_hex);
            in_addr address{};
            if (size <= 0 || static_cast<size_t>(size) >= sizeof(packet)) {
                error = ESP_ERR_INVALID_SIZE;
            } else if (inet_pton(AF_INET, s_link_snapshot.peer_ip_address, &address) != 1) {
                error = ESP_ERR_INVALID_STATE;
            } else {
                error = sendDatagram(packet, address, kPluginPort, "CCP REPLY");
                if (error == ESP_OK) {
                    // A failed retry must retain ACK admission for the last transmitted reply.
                    std::memcpy(s_reply_nonce, s_ready_nonce, sizeof(s_reply_nonce));
                }
            }
        }
        wipe(proof, sizeof(proof));
        wipe(proof_hex, sizeof(proof_hex));
        wipe(input, sizeof(input));
        wipe(packet, sizeof(packet));
        if (error != s_event_snapshot.last_error) {
            s_event_snapshot.last_error = error;
            changed = true;
        }
        if (error != ESP_OK) {
            ESP_LOGE(kTag, "CCP reply send failed; confirmed identity retained (%s)", esp_err_to_name(error));
        }
    }
    if (changed) {
        ++s_event_snapshot.revision;
    }
    if (changed || s_event_publication_pending) {
        const esp_err_t error = publishEventLocked();
        if (error != ESP_OK) {
            ESP_LOGE(kTag, "CCP event maintenance publication failed (%s)", esp_err_to_name(error));
        }
    }
}

// payload: Explicit maintenance command; the literal code is a human intent check, not a password.
// source: Current paired peer and poll nonce; existing CCP authentication is reused unchanged.
// command: Separates a restart that preserves settings from an explicitly requested factory reset.
// Exception: Returns exact schema, code, authentication, power-admission or ACK transport failures.
esp_err_t acceptMaintenance(const char *payload, const sockaddr_in &source, MaintenanceCommand command)
{
    const bool factory = command == MaintenanceCommand::FactoryReset;
    const char *prefix = factory ? "CCP1|FACTORYRESET|" : "CCP1|RESET|";
    const char *domain = factory ? "factory-reset" : "reset";
    const char *ack_domain = factory ? "factory-reset-ack" : "reset-ack";
    const char *ack_verb = factory ? "FACTORYRESETACK" : "RESETACK";
    static constexpr const char *names[] = {"device", "pc", "nonce", "id", "code", "proof"};
    char *values[6]{};
    if (!parseEventFields(payload, prefix, names, 6, values)) {
        return ESP_ERR_INVALID_ARG;
    }
    std::lock_guard<std::mutex> guard(s_mutex);
    esp_err_t error = admitEventEnvelopeLocked(source, values[0], values[1], values[2], InboundCommand::Maintenance);
    if (error != ESP_OK) {
        return error;
    }
    if (!LUNASHELL::validCodexResetCode(values[4])) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t request_bytes[16]{};
    if (decodeHex(values[3], request_bytes, sizeof(request_bytes)) != ESP_OK ||
        allZero(request_bytes, sizeof(request_bytes))) {
        return ESP_ERR_INVALID_ARG;
    }
    const int length = std::snprintf(s_event_proof_input, sizeof(s_event_proof_input),
        "%s|%s|%s|%s|%s|%s", domain, values[0], values[1], values[2], values[3], values[4]);
    if (length <= 0 || static_cast<size_t>(length) >= sizeof(s_event_proof_input)) {
        return ESP_ERR_INVALID_SIZE;
    }
    error = verifyEventProofLocked(values[5]);
    if (error != ESP_OK) {
        return error;
    }
    const bool duplicate = std::strcmp(s_reset_request_id, values[3]) == 0;
    if (duplicate && s_last_maintenance_command != command) {
        return ESP_ERR_INVALID_STATE;
    }

    char packet[kMaximumDatagramBytes + 1]{};
    uint8_t proof[32]{};
    char proof_hex[65]{};
    const int proof_length = std::snprintf(s_event_proof_input, sizeof(s_event_proof_input),
        "%s|%s|%s|%s|%s|accepted", ack_domain, values[0], values[1], values[2], values[3]);
    error = proof_length > 0 && static_cast<size_t>(proof_length) < sizeof(s_event_proof_input)
        ? hmacSha256(s_persisted_link.link_key, sizeof(s_persisted_link.link_key), s_event_proof_input, proof)
        : ESP_ERR_INVALID_SIZE;
    if (error == ESP_OK) {
        error = encodeHex(proof, sizeof(proof), proof_hex, sizeof(proof_hex));
    }
    if (error == ESP_OK) {
        const int size = std::snprintf(packet, sizeof(packet),
            "CCP1|%s|device=%s|pc=%s|nonce=%s|id=%s|status=accepted|proof=%s",
            ack_verb, values[0], values[1], values[2], values[3], proof_hex);
        if (size <= 0 || static_cast<size_t>(size) >= sizeof(packet)) {
            error = ESP_ERR_INVALID_SIZE;
        }
    }
    if (error == ESP_OK && !duplicate) {
        error = factory ? LUNASHELL_power_manager_request_codex_factory_reset()
                        : LUNASHELL_power_manager_request_codex_restart();
        if (error == ESP_OK) {
            std::memcpy(s_reset_request_id, values[3], sizeof(s_reset_request_id));
            s_last_maintenance_command = command;
        }
    }
    if (error == ESP_OK) {
        // Once admitted, a lost ACK is an uncertain result for the caller. It
        // must not cause an automatic second command or postpone the restart.
        error = sendDatagram(packet, source.sin_addr, ntohs(source.sin_port), ack_verb);
    }
    wipe(proof, sizeof(proof));
    wipe(proof_hex, sizeof(proof_hex));
    wipe(s_event_proof_input, sizeof(s_event_proof_input));
    wipe(packet, sizeof(packet));
    return error;
}

// payload: Complete null-terminated datagram read by the owned socket.
// source: Exact source address and port supplied by lwIP.
// Exception: Logs original parsing, authentication, settings or transport rejection causes.
void handleDatagram(const char *payload, const sockaddr_in &source)
{
    State state = State::Idle;
    {
        std::lock_guard<std::mutex> guard(s_mutex);
        state = s_link_snapshot.state;
    }
    if (state == State::Pairing) {
        char request_id[17]{};
        if (parseDiscover(payload, request_id)) {
            const esp_err_t error = sendOffer(request_id, source);
            if (error != ESP_OK && error != ESP_ERR_INVALID_STATE) {
                ESP_LOGE(kTag, "CCP OFFER processing failed (%s)", esp_err_to_name(error));
            }
            return;
        }
        PairRequest request{};
        if (parsePair(payload, request)) {
            const esp_err_t error = acceptPair(request, source);
            if (error != ESP_OK) {
                reportDatagramRejection("PAIR", error);
            }
        } else if (parseConfirm(payload, request)) {
            const esp_err_t error = acceptConfirm(request, source);
            if (error != ESP_OK) {
                reportDatagramRejection("CONFIRM", error);
            }
        } else if (std::strncmp(payload, "CCP1|", 5) == 0) {
            reportDatagramRejection("pairing fields", ESP_ERR_INVALID_ARG);
        }
        return;
    }
    if (state == State::Paired || state == State::Discovering || state == State::Connected) {
        PairRequest request{};
        if (parseConfirm(payload, request)) {
            // The user may already have continued to discovery when an earlier
            // ACTIVE packet was lost. The short authenticated replay stays valid.
            const esp_err_t error = acceptConfirm(request, source);
            if (error != ESP_OK && error != ESP_ERR_INVALID_STATE) {
                ESP_LOGE(kTag, "CCP ACTIVE replay failed (%s)", esp_err_to_name(error));
            }
            return;
        }
        if (state == State::Paired) {
            return;
        }
    }
    if (state == State::Discovering || state == State::Connected) {
        if (std::strncmp(payload, "CCP1|APPSTATE|", 13) == 0) {
            const esp_err_t error = acceptAppPresence(payload, source);
            if (error != ESP_OK) {
                reportDatagramRejection("APPSTATE", error);
            }
            return;
        }
        if (std::strncmp(payload, "CCP1|ALLOWANCE|", 15) == 0) {
            const esp_err_t error = acceptWeeklyLimit(payload, source);
            if (error != ESP_OK) {
                reportDatagramRejection("ALLOWANCE", error);
            }
            return;
        }
        const bool subscription = std::strncmp(payload, kAccountSubscriptionPrefix,
            sizeof(kAccountSubscriptionPrefix) - 1) == 0;
        if (subscription || std::strncmp(payload, kAccountPrefix, sizeof(kAccountPrefix) - 1) == 0) {
            const esp_err_t error = acceptAccount(payload, source,
                subscription ? AccountPacket::Subscription : AccountPacket::Summary);
            if (error != ESP_OK) {
                reportDatagramRejection(subscription ? "ACCOUNT2" : "ACCOUNT", error);
            }
            return;
        }
        if (std::strncmp(payload, kVoucherPrefix, sizeof(kVoucherPrefix) - 1) == 0) {
            const esp_err_t error = acceptVouchers(payload, source);
            if (error != ESP_OK) {
                reportDatagramRejection("VOUCHERS", error);
            }
            return;
        }
        if (std::strncmp(payload, "CCP1|CLOCK|", 11) == 0) {
            const esp_err_t error = acceptClock(payload, source);
            if (error != ESP_OK) {
                reportDatagramRejection("CLOCK", error);
            }
            return;
        }
        if (std::strncmp(payload, "CCP1|TIME|", 10) == 0) {
            const esp_err_t error = acceptPcTime(payload, source);
            if (error != ESP_OK) reportDatagramRejection("TIME", error);
            return;
        }
        if (std::strncmp(payload, "CCP1|NAME|", 10) == 0) {
            const esp_err_t error = acceptName(payload, source);
            if (error != ESP_OK) {
                reportDatagramRejection("NAME", error);
            }
            return;
        }
#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
        if (std::strncmp(payload, "CCP1|ANIM|", 10) == 0) {
            const esp_err_t error = acceptAnimation(payload, source);
            if (error != ESP_OK) reportDatagramRejection("ANIM", error);
            return;
        }
        if (std::strncmp(payload, "CCP1|DEBUG|", 11) == 0) {
            const esp_err_t error = acceptDebugScreen(payload, source);
            if (error != ESP_OK) {
                reportDatagramRejection("DEBUG", error);
            }
            return;
        }
#endif
        if (std::strncmp(payload, "CCP1|FACTORYRESET|", 18) == 0) {
            const esp_err_t error = acceptMaintenance(payload, source, MaintenanceCommand::FactoryReset);
            if (error != ESP_OK) {
                reportDatagramRejection("FACTORYRESET", error);
            }
            return;
        }
        if (std::strncmp(payload, "CCP1|RESET|", 11) == 0) {
            const esp_err_t error = acceptMaintenance(payload, source, MaintenanceCommand::Restart);
            if (error != ESP_OK) {
                reportDatagramRejection("RESET", error);
            }
            return;
        }
        if (std::strncmp(payload, "CCP1|PCALERTACK|", sizeof("CCP1|PCALERTACK|") - 1U) == 0) {
            const auto error = acceptPcAlertAcknowledgement(payload, source);
            if (error != ESP_OK) reportDatagramRejection("PCALERTACK", error);
            return;
        }
        if (std::strncmp(payload, "CCP1|EVENT|", 11) == 0 ||
            std::strncmp(payload, "CCP1|REPLYACK|", 14) == 0) {
            const bool acknowledgement = std::strncmp(payload, "CCP1|REPLYACK|", 14) == 0;
            const esp_err_t error = acknowledgement ? acceptReplyAck(payload, source) : acceptEvent(payload, source);
            if (error != ESP_OK) {
                reportDatagramRejection(acknowledgement ? "REPLYACK" : "EVENT", error);
            }
            return;
        }
        if (std::strncmp(payload, "CCP1|CHATPAGE|", 14) == 0) {
            const auto error = acceptChatPage(payload, source);
            if (error != ESP_OK) reportDatagramRejection("CHATPAGE", error);
            return;
        }
        if (std::strncmp(payload, "CCP1|INBOX|", 11) == 0) {
            const auto error = acceptInbox(payload, source);
            if (error != ESP_OK) reportDatagramRejection("INBOX", error);
            return;
        }
        if (std::strncmp(payload, "CCP1|TECH|", 10) == 0) {
            const esp_err_t error = acceptTechnical(payload, source);
            if (error != ESP_OK) {
                reportDatagramRejection("TECH", error);
            }
            return;
        }
        if (std::strncmp(payload, "CCP1|ACTIVITY|", 14) == 0) {
            s_activity_response = {};
            const esp_err_t error = parseActivity(payload, s_activity_response)
                ? acceptActivity(s_activity_response, source) : ESP_ERR_INVALID_ARG;
            if (error != ESP_OK) {
                reportDatagramRejection("ACTIVITY", error);
            }
            return;
        }
        ReadyResponse response{};
        if (parseReady(payload, response)) {
            const esp_err_t error = acceptReady(response, source);
            if (error != ESP_OK) {
                reportDatagramRejection("READY", error);
            }
        } else if (std::strncmp(payload, "CCP1|", 5) == 0) {
            reportDatagramRejection("liveness fields", ESP_ERR_INVALID_ARG);
        }
    }
}

// No parameters: caller holds s_mutex while checking retained-key eligibility.
bool stateLinkEligibleLocked()
{
    return s_socket >= 0 && s_link_present && !s_candidate_present &&
        s_pending == Command::None && (s_link_snapshot.state == State::Discovering ||
        s_link_snapshot.state == State::Connected);
}

// No parameters: feed the state owner only a current canonical Wi-Fi observation.
void maintainStateLink()
{
    {
        std::lock_guard<std::mutex> guard(s_mutex);
        if (!stateLinkEligibleLocked()) {
            LUNASHELL::codex_state::disconnect(false);
            return;
        }
    }
    auto &connectivity = s_ready_connectivity;
    const auto observed = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(connectivity);
    std::lock_guard<std::mutex> guard(s_mutex);
    if (observed != ESP_OK || !wifiOnline(connectivity) || !stateLinkEligibleLocked()) {
        LUNASHELL::codex_state::disconnect(false);
        return;
    }
    char device[13]{};
    const auto error = formatDeviceId(connectivity.radios.wifi.mac_address, device);
    const auto now = esp_timer_get_time();
    if (error != ESP_OK || now <= 0) {
        LUNASHELL::codex_state::disconnect(false);
        return;
    }
    LUNASHELL::codex_state::maintain(s_socket, device, s_persisted_link.pc_id, s_persisted_link.link_key,
        connectivity.radios.wifi.ip_address, static_cast<uint64_t>(now));
}

// payload: Exact bounded CCP2 READY packet after the ingress token check.
// source: Socket-observed broker endpoint.
// Exception: Returns the canonical connectivity read or authentication failure.
esp_err_t acceptStateReady(const char *payload, const sockaddr_in &source)
{
    auto &connectivity = s_ready_connectivity;
    const auto error = LUNASHELL::DeviceSnapshotService::instance().readConnectivityObservation(connectivity);
    if (error != ESP_OK) return error;
    std::lock_guard<std::mutex> guard(s_mutex);
    const auto now = esp_timer_get_time();
    if (!stateLinkEligibleLocked() || !wifiOnline(connectivity) || now <= 0) return ESP_ERR_INVALID_STATE;
    return LUNASHELL::codex_state::accept_ready(s_socket, payload, source,
        connectivity.radios.wifi.ip_address, static_cast<uint64_t>(now));
}

// No parameters: processes one bounded receive slice before protocol maintenance.
void receiveDatagrams()
{
    const int64_t started_at_us = esp_timer_get_time();
    for (uint32_t packet_index = 0; packet_index < kMaximumPacketsPerPass; ++packet_index) {
        if (packet_index != 0 && esp_timer_get_time() - started_at_us >= kMaximumReceivePassUs) {
            return;
        }
        char *payload = s_receive_buffer;
        sockaddr_in source{};
        socklen_t source_size = sizeof(source);
        const int received = recvfrom(
            s_socket,
            payload,
            kMaximumEventDatagramBytes + 1,
            MSG_DONTWAIT,
            reinterpret_cast<sockaddr *>(&source),
            &source_size
        );
        if (received < 0) {
            if (errno != EAGAIN && errno != EWOULDBLOCK) {
                ESP_LOGE(kTag, "CCP receive failed: errno=%d", errno);
            }
            return;
        }
        if (!admitDatagram(source)) {
            reportDatagramRejection("ingress budget", ESP_ERR_TIMEOUT);
            continue;
        }
        if (received == 0 || received > static_cast<int>(kMaximumEventDatagramBytes)) {
            reportDatagramRejection("datagram length", ESP_ERR_INVALID_SIZE);
            continue;
        }
        if (received >= 4 && std::memcmp(payload, "CDS1", 4) == 0) {
            esp_err_t error = ESP_ERR_INVALID_STATE;
            {
                std::lock_guard<std::mutex> guard(s_mutex);
                const auto now = esp_timer_get_time();
                if (stateLinkEligibleLocked() && now > 0) {
                    error = LUNASHELL::codex_state::accept_packet(s_socket,
                        reinterpret_cast<const uint8_t *>(payload), static_cast<size_t>(received),
                        source, static_cast<uint64_t>(now));
                }
            }
            if (error != ESP_OK) reportDatagramRejection("state datagram", error);
            continue;
        }
        if (std::memchr(payload, '\0', static_cast<size_t>(received)) != nullptr) {
            reportDatagramRejection("embedded NUL", ESP_ERR_INVALID_ARG);
            continue;
        }
        payload[received] = '\0';
        if (std::strncmp(payload, "CCP2|READY|", 11) == 0) {
            const auto error = received <= static_cast<int>(kMaximumDatagramBytes)
                ? acceptStateReady(payload, source) : ESP_ERR_INVALID_SIZE;
            if (error != ESP_OK) reportDatagramRejection("state READY", error);
            continue;
        }
        const bool extended_activity = std::strncmp(payload, "CCP1|ACTIVITY|", 14) == 0 &&
            received <= static_cast<int>(kMaximumActivityDatagramBytes);
        const bool extended_technical = (std::strncmp(payload, "CCP1|TECH|", 10) == 0 ||
            std::strncmp(payload, "CCP1|CHATPAGE|", 14) == 0 ||
            std::strncmp(payload, "CCP1|INBOX|", 11) == 0) &&
            received <= static_cast<int>(kMaximumActivityDatagramBytes);
        const bool extended_account = (std::strncmp(payload, kAccountPrefix, sizeof(kAccountPrefix) - 1) == 0 &&
            received <= static_cast<int>(kMaximumAccountDatagramBytes)) ||
            (std::strncmp(payload, kAccountSubscriptionPrefix, sizeof(kAccountSubscriptionPrefix) - 1) == 0 &&
             received <= static_cast<int>(kMaximumAccountSubscriptionDatagramBytes));
        if (received > static_cast<int>(kMaximumDatagramBytes) &&
            std::strncmp(payload, "CCP1|EVENT|", 11) != 0 &&
            !extended_activity && !extended_technical && !extended_account) {
            reportDatagramRejection("ordinary datagram length", ESP_ERR_INVALID_SIZE);
            continue;
        }
        handleDatagram(payload, source);
    }
}

// No parameters: caller holds s_mutex; explicit commands keep priority over readiness hints.
bool networkReadyAdmittedLocked()
{
    return s_pending == Command::None && (s_link_present || s_candidate_present) &&
        (s_link_snapshot.state == State::Discovering || s_link_snapshot.state == State::Connected);
}

// No parameters: caller holds s_mutex; consume at most one hint for its original attempt.
void consumeNetworkReadyLocked()
{
    if (s_network_ready_pending) {
        s_network_ready_pending = false;
        if (networkReadyAdmittedLocked() &&
            s_network_ready_attempt_id == s_link_snapshot.attempt_id) {
            // Only scheduling changes. Nonce, proof admission and READY expiry
            // remain owned by the normal authenticated protocol transaction.
            s_next_find_at_us = 0;
        }
    }
}

// No parameters: expires code windows and retries retained discovery across LAN/standby loss.
// Exception: Read and send failures stay canonical until an authenticated READY succeeds.
void maintainState()
{
    State state = State::Idle;
    int64_t deadline_at_us = 0;
    int64_t next_find_at_us = 0;
    int64_t last_ready_at_us = 0;
    int64_t activation_replay_until_us = 0;
    uint32_t attempt_id = 0;
    {
        std::lock_guard<std::mutex> guard(s_mutex);
        if (s_link_publication_pending && esp_timer_get_time() >= s_link_publication_retry_at_us &&
            publishLinkObservationLocked() != ESP_OK) {
            return;
        }
        consumeNetworkReadyLocked();
        if (s_pending != Command::None) {
            return;
        }
        state = s_link_snapshot.state;
        deadline_at_us = s_link_snapshot.deadline_at_us;
        next_find_at_us = s_next_find_at_us;
        last_ready_at_us = s_last_ready_at_us;
        activation_replay_until_us = s_activation_replay_until_us;
        attempt_id = s_link_snapshot.attempt_id;
    }
    const int64_t now_us = esp_timer_get_time();
    if (activation_replay_until_us > 0 && now_us >= activation_replay_until_us) {
        std::lock_guard<std::mutex> guard(s_mutex);
        if (s_activation_replay_until_us > 0 &&
            now_us >= s_activation_replay_until_us) {
            clearActivationReplayLocked();
        }
    }
    if (state == State::Pairing && deadline_at_us > 0 && now_us >= deadline_at_us) {
        std::lock_guard<std::mutex> guard(s_mutex);
        if (s_pending == Command::None && s_link_snapshot.state == State::Pairing &&
            s_link_snapshot.deadline_at_us == deadline_at_us &&
            s_link_snapshot.attempt_id == attempt_id) {
            clearPairingSecretsLocked();
            if (s_candidate_present) {
                // Retire the display window, not the durable transaction. A
                // fresh candidate-key READY can finish interrupted commissioning.
                s_last_ready_at_us = 0;
                s_next_find_at_us = 0;
                s_link_snapshot.ready_at_us = 0;
                s_link_snapshot.peer_ip_address[0] = '\0';
                wipe(s_find_nonce, sizeof(s_find_nonce));
                s_activity_received_for_nonce = false;
                s_technical_received_for_nonce = false;
                s_weekly_limit_exchange = WeeklyLimitExchange::Idle;
                s_voucher_exchange = VoucherExchange::Idle;
                s_allowance_capability = AllowanceCapability::Subscription;
                s_account_received_for_nonce = false;
                publishLocked(State::Discovering, ESP_ERR_TIMEOUT);
                ESP_LOGW(kTag, "CCP code expired with a saved candidate; authenticated recovery continues");
            } else {
                publishLocked(State::TimedOut, ESP_ERR_TIMEOUT);
            }
        }
        return;
    }
    if (state != State::Discovering && state != State::Connected) {
        return;
    }
    {
        std::lock_guard<std::mutex> guard(s_mutex);
        if (s_pending != Command::None ||
            (s_link_snapshot.state != State::Discovering && s_link_snapshot.state != State::Connected)) {
            return;
        }
        auto &activity = s_link_snapshot.activity;
        if (LUNASHELL::codex_presence::age(s_link_snapshot.app_presence, now_us) &&
            publishLinkObservationLocked() != ESP_OK) {
            return;
        }
        if (activity.data_valid && activity.last_attempt_at_us > 0 &&
            now_us - activity.last_attempt_at_us >= kReadyExpiryUs) {
            activity.data_valid = false;
            activity.data_stale = true;
            activity.last_error = ESP_ERR_TIMEOUT;
            activity.health = LUNASHELL::DeviceHealth::Degraded;
            if (publishLinkObservationLocked() != ESP_OK) {
                return;
            }
            ESP_LOGW(kTag, "CCP activity expired: no authenticated snapshot for eight seconds");
        }
    }
    if (state == State::Connected && last_ready_at_us > 0 &&
        now_us - last_ready_at_us >= kReadyExpiryUs) {
        std::lock_guard<std::mutex> guard(s_mutex);
        if (s_pending == Command::None && s_link_snapshot.state == State::Connected &&
            s_last_ready_at_us == last_ready_at_us) {
            s_link_snapshot.peer_ip_address[0] = '\0';
            retireFind();
            ESP_LOGW(kTag, "CCP presence expired: last_ready_age_ms=%lld find_sent=%lu retries_sent=%lu ready_after_retry=%lu; "
                     "retained pairing will reconnect (%s)",
                     static_cast<long long>((now_us - last_ready_at_us) / 1000),
                     static_cast<unsigned long>(s_finds_since_ready), static_cast<unsigned long>(s_find_retries_sent),
                     static_cast<unsigned long>(s_find_ready_after_retry), esp_err_to_name(ESP_ERR_TIMEOUT));
            publishLocked(State::Discovering, ESP_ERR_TIMEOUT);
        }
    }
    if (next_find_at_us == 0 || now_us >= next_find_at_us) {
        retireFind();
        {
            std::lock_guard<std::mutex> guard(s_mutex);
            if (s_pending != Command::None ||
                (s_link_snapshot.state != State::Discovering && s_link_snapshot.state != State::Connected)) {
                return;
            }
            // Schedule failed attempts too. A radio transition must not create a hot loop.
            s_next_find_at_us = now_us + kFindIntervalUs;
        }
        auto &observation = s_ready_connectivity;
        esp_err_t error = LUNASHELL::DeviceSnapshotService::instance()
            .readConnectivityObservation(observation);
        if (error == ESP_OK && !wifiOnline(observation)) {
            error = observation.radios.wifi.last_error != ESP_OK
                ? observation.radios.wifi.last_error : ESP_ERR_INVALID_STATE;
            std::lock_guard<std::mutex> guard(s_mutex);
            if (s_pending == Command::None &&
                (s_link_snapshot.state == State::Discovering || s_link_snapshot.state == State::Connected) &&
                (s_link_snapshot.state != State::Discovering || s_link_snapshot.last_error != error)) {
                ESP_LOGW(kTag, "CCP reconnect waits for active LAN: power=%u connected=%u ip=%u (%s)",
                    static_cast<unsigned>(observation.operating_state),
                    observation.radios.wifi.connected, observation.radios.wifi.ip_acquired,
                    esp_err_to_name(error));
                s_link_snapshot.peer_ip_address[0] = '\0';
                publishLocked(State::Discovering, error);
            }
            return;
        }
        if (error == ESP_OK) {
            error = sendFind(observation.radios.wifi);
        }
        if (error != ESP_OK) {
            std::lock_guard<std::mutex> guard(s_mutex);
            // Discovery is idempotent. Preserve identity and the actual failure;
            // a successful UDP send alone cannot clear the error or prove a PC is ready.
            if (s_pending == Command::None &&
                (s_link_snapshot.state == State::Discovering || s_link_snapshot.state == State::Connected)) {
                ESP_LOGE(kTag, "CCP retained discovery attempt failed; retry in two seconds (%s)",
                         esp_err_to_name(error));
                s_link_snapshot.peer_ip_address[0] = '\0';
                publishLocked(State::Discovering, error);
            }
        }
    } else {
        retryFind(now_us);
    }
}

// No parameters: applies one admitted command; persistence runs on the internal settings owner.
// Exception: Cancellation/removal failures stay canonical and never report successful cleanup.
void processCommand()
{
    Command command = Command::None;
    {
        std::lock_guard<std::mutex> guard(s_mutex);
        command = s_pending;
    }
    if (command != Command::None) retireFind();
    switch (command) {
    case Command::StartPairing:
        startPairing();
        break;
    case Command::StartDiscovery:
        startDiscovery();
        break;
    case Command::Cancel: {
        std::lock_guard<std::mutex> guard(s_mutex);
        s_pending = Command::None;
        esp_err_t error = s_candidate_present ? eraseLinkRecord(kPendingPairingSetting) : ESP_OK;
        if (error != ESP_OK) {
            publishLocked(State::Failed, error);
            break;
        }
        wipe(&s_candidate_link, sizeof(s_candidate_link));
        s_candidate_present = false;
        clearPairingSecretsLocked();
        clearActivationReplayLocked();
        s_link_snapshot.peer_ip_address[0] = '\0';
        s_link_snapshot.ready_at_us = 0;
        publishLocked(s_link_present ? State::Paired : State::Idle, ESP_OK);
        break;
    }
    case Command::ForgetPairing: {
        std::lock_guard<std::mutex> guard(s_mutex);
        s_pending = Command::None;
        esp_err_t error = eraseLinkRecord(LUNASHELL::codex_saved::kPreviousCheckpointKey);
        if (error == ESP_OK) error = eraseLinkRecord(LUNASHELL::codex_saved::kCheckpointKey);
        if (error == ESP_OK) {
            LUNASHELL::codex_saved::reset_after_erase();
            error = LUNASHELL::codex_state_saved::erase();
        }
        if (error == ESP_OK) error = LUNASHELL::codex_recovery::erase();
        if (error == ESP_OK) {
            error = eraseLinkRecord(kPendingPairingSetting);
        }
        if (error == ESP_OK) {
            error = eraseLinkRecord(kPairingSetting);
        }
        s_storage_error = error;
        if (error != ESP_OK) {
            publishLocked(State::Failed, error);
            break;
        }
        wipe(&s_candidate_link, sizeof(s_candidate_link));
        LUNASHELL::codex_state::disconnect(true);
        wipe(&s_persisted_link, sizeof(s_persisted_link));
        s_candidate_present = false;
        s_link_present = false;
        clearPairingSecretsLocked();
        clearActivationReplayLocked();
        wipe(s_link_snapshot.paired_pc_id, sizeof(s_link_snapshot.paired_pc_id));
        wipe(s_link_snapshot.peer_ip_address, sizeof(s_link_snapshot.peer_ip_address));
        s_link_snapshot.ready_at_us = 0;
        s_link_snapshot.activity = {};
        const auto inbox_error = invalidateInboxLocked(true);
        if (inbox_error != ESP_OK) {
            ESP_LOGE(kTag, "CCP Forget notification invalidation failed (%s)", esp_err_to_name(inbox_error));
        }
        if (s_event_snapshot.state != LUNASHELL::CodexEventState::None) {
            wipePrivateReply(s_event_snapshot);
            s_event_snapshot.state = LUNASHELL::CodexEventState::Cancelled;
            s_event_snapshot.last_error = ESP_ERR_INVALID_STATE;
            s_reply_pending = false;
            ++s_event_snapshot.revision;
            const esp_err_t publication_error = publishEventLocked();
            if (publication_error != ESP_OK) {
                ESP_LOGE(kTag, "CCP Forget event invalidation failed (%s)", esp_err_to_name(publication_error));
            }
        }
        publishLocked(State::Idle, ESP_OK);
        ESP_LOGI(kTag, "CCP Forget pairing completed; link records and saved Codex data removed");
        break;
    }
    case Command::None:
        break;
    }
}

// No parameters: checkpoint scheduling and persisted key writes share the sole CCP worker.
void checkpointDomainState()
{
    {
        std::lock_guard<std::mutex> guard(s_mutex);
        if (!s_link_present || s_candidate_present || s_storage_error != ESP_OK ||
            s_pending != Command::None) return;
    }
    // Pairing mutations also run on this worker, so the retained key cannot
    // change during the synchronous settings call. Do not hold the CCP mutex.
    const auto now = esp_timer_get_time();
    if (now > 0) {
        LUNASHELL::codex_recovery::checkpoint(s_persisted_link.pc_id, s_persisted_link.link_key,
            static_cast<uint64_t>(now));
        LUNASHELL::codex_state_saved::checkpoint(s_persisted_link.pc_id, s_persisted_link.link_key,
            static_cast<uint64_t>(now));
    }
}

#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
// No parameters: retry the current signed optional capability at bounded intervals.
// Exception: Logs the real transport failure; another READY may retry later.
void maintainPcAlertCapability()
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (!s_pc_alert_retry_pending && !s_pc_alert_inbox_deferred) return;
    const int64_t now = esp_timer_get_time();
    if (s_pending != Command::None || !s_link_present || s_candidate_present ||
        s_link_snapshot.state != State::Connected || std::strcmp(s_ready_nonce, s_pc_alert_retry_ready.nonce) != 0) {
        s_pc_alert_retry_pending = false;
        s_pc_alert_inbox_deferred = false;
        return;
    }
    if (s_pc_alert_retry_pending && now >= s_pc_alert_retry_due_us) {
        const auto error = sendPcAlertCapabilityLocked(s_pc_alert_retry_ready, s_pc_alert_retry_source);
        if (error != ESP_OK) ESP_LOGW(kTag, "CCP PC alert capability retry failed (%s)", esp_err_to_name(error));
        ++s_pc_alert_retries;
        if (s_pc_alert_retries >= 3) s_pc_alert_retry_pending = false;
        else s_pc_alert_retry_due_us = now + 500000;
    }
    if (s_pc_alert_inbox_deferred && now >= s_pc_alert_inbox_due_us) {
        s_pc_alert_inbox_deferred = false;
        const auto error = sendInboxCapabilityLocked(s_pc_alert_retry_ready, s_pc_alert_retry_source);
        if (error != ESP_OK) ESP_LOGW(kTag, "CCP inbox fallback failed (%s)", esp_err_to_name(error));
    }
}
#endif

// No parameters: the worker retries outstanding requests at most twice for this authenticated READY.
// Exception: Report the original send error. A new heartbeat supersedes this retry window.
void maintainCounterCapabilities()
{
    std::lock_guard<std::mutex> guard(s_mutex);
    const int64_t now = esp_timer_get_time();
    if (!s_counter_retry_at_us || now < s_counter_retry_at_us) return;
    const bool weekly_pending = s_weekly_limit_exchange != WeeklyLimitExchange::Received || !s_account_received_for_nonce;
    const bool vouchers_pending = s_voucher_exchange != VoucherExchange::Received;
    if ((!weekly_pending && !vouchers_pending) || !s_link_present || s_candidate_present ||
        s_pending != Command::None || !LUNASHELL::codex_presence::ready_current(s_link_snapshot, now) ||
        std::strcmp(s_counter_retry_nonce, s_ready_nonce) != 0) {
        s_counter_retry_at_us = 0;
        return;
    }
    ++s_counter_retries;
    s_counter_retry_at_us = s_counter_retries < 2 ? now + 350000 : 0;
    const esp_err_t ready = sendProjectionReceiptLocked(s_counter_retry_source, "ready2", "-");
    if (ready != ESP_OK) ESP_LOGW(kTag, "Counter readiness retry failed (%s)", esp_err_to_name(ready));
    if (weekly_pending) {
        const auto error = sendObservationCapabilityLocked(s_counter_retry_nonce, s_counter_retry_source,
            ObservationCapability::WeeklyLimit, true);
        if (error != ESP_OK) ESP_LOGW(kTag, "Allowance capability retry failed (%s)", esp_err_to_name(error));
    }
    if (vouchers_pending) {
        const auto error = sendObservationCapabilityLocked(s_counter_retry_nonce, s_counter_retry_source,
            ObservationCapability::Vouchers, true);
        if (error != ESP_OK) ESP_LOGW(kTag, "Voucher capability retry failed (%s)", esp_err_to_name(error));
    }
}

// No parameters. Drive requests only while a visible, authenticated compact view has an outstanding read.
void maintainChatPages()
{
    std::lock_guard<std::mutex> guard(s_mutex);
    const auto now = esp_timer_get_time();
    if (!s_link_present || s_candidate_present || s_pending != Command::None || !s_ready_nonce[0] ||
        !LUNASHELL::codex_presence::ready_current(s_link_snapshot, now)) return;
    LUNASHELL::compact_chats::Request request{};
    if (LUNASHELL::compact_chats::next_request(now, request)) {
        const auto result = sendChatPageRequestLocked(request);
        if (result != ESP_OK) ESP_LOGW(kTag, "Compact chat page request failed (%s)", esp_err_to_name(result));
    }
}

// context: Unused singleton-task context; static state is protected by s_mutex.
void codexLinkWorker(void *context)
{
    (void)context;
    for (;;) {
        processCommand();
        maintainStateLink();
        receiveDatagrams();
        maintainState();
        maintainEvent();
        maintainCounterCapabilities();
        maintainPcTime();
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        bool voice_busy = false;
        {
            // Reuse the serialized CCP owner. Socket work is nonblocking, but
            // the AFE and the voice transport share the utterance mutex.
            std::lock_guard<std::mutex> guard(s_mutex);
            bool refresh_destination = false;
            voice_busy = LUNASHELL::tickVoiceInputTransport(s_persisted_link.link_key,
                s_link_snapshot.device_id, s_link_snapshot.peer_ip_address, s_ready_nonce,
                s_link_present && !s_candidate_present && s_pending == Command::None &&
                s_link_snapshot.state == State::Connected, refresh_destination);
            // Reuse FIND when its previous activity arrived. An in-flight exchange can
            // still supply the title, so do not invalidate its nonce to refresh it.
            if (refresh_destination && s_activity_received_for_nonce) s_next_find_at_us = 0;
        }
#endif
#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
        maintainChatPages();
        maintainPcAlertCapability();
        maintainDebugScreen();
        maintainAnimation();
#endif
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
        if (!voice_busy) {
            LUNASHELL::codex_saved::checkpoint(esp_timer_get_time());
            checkpointDomainState();
        }
        ulTaskNotifyTake(pdTRUE, voice_busy ? std::max<TickType_t>(1, pdMS_TO_TICKS(LUNASHELL::voice_poll::kActiveMs)) : pdMS_TO_TICKS(kWorkerPollMs));
#else
        LUNASHELL::codex_saved::checkpoint(esp_timer_get_time());
        checkpointDomainState();
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(kWorkerPollMs));
#endif
    }
}

// action: Rejected semantic action included without secrets.
// attempt_id: Attempt identity supplied by the caller.
// error: Exact admission error returned to the caller.
esp_err_t reject(
    LUNASHELL_codex_link_action_t action,
    uint32_t attempt_id,
    esp_err_t error
)
{
    ESP_LOGE(kTag, "CCP action %d for attempt %lu rejected (%s)",
             static_cast<int>(action), static_cast<unsigned long>(attempt_id),
             esp_err_to_name(error));
    return error;
}

}  // namespace

// status: Receives a bounded copy, never a pointer to a generation or key.
// Exception: The result preserves the transport failure while returning the last coherent summary.
esp_err_t LUNASHELL::readCodexDomainStatus(CodexDomainStatus &status)
{
    std::unique_lock<std::mutex> guard(s_mutex, std::try_to_lock);
    if (!guard.owns_lock()) return ESP_ERR_TIMEOUT;
    const auto now = esp_timer_get_time();
    return codex_state::copy_status(status, now > 0 ? static_cast<uint64_t>(now) : 0,
        now > 0 && stateLinkEligibleLocked());
}

// query: Exact bounded projection request or paging cursor.
// result: Caller-owned copy. Owner contention leaves the previous copy untouched.
esp_err_t LUNASHELL::readCodexDomain(const CODY::Domain::StateQuery &query,
                                    CODY::Domain::StateQueryResult &result)
{
    std::unique_lock<std::mutex> guard(s_mutex, std::try_to_lock);
    if (!guard.owns_lock()) return ESP_ERR_TIMEOUT;
    const auto now = esp_timer_get_time();
    if (query.kind == CODY::Domain::StateQueryKind::ActiveChats || query.kind == CODY::Domain::StateQueryKind::ChatActivity ||
        (query.kind == CODY::Domain::StateQueryKind::Chat && query.compact_chat_metadata)) {
        if (!s_link_present || s_candidate_present || s_pending != Command::None ||
            !codex_presence::ready_current(s_link_snapshot, now)) return ESP_ERR_INVALID_STATE;
        return compact_chats::query(query, result, now);
    }
    return codex_state::copy_query(query, result, now > 0 ? static_cast<uint64_t>(now) : 0,
        now > 0 && stateLinkEligibleLocked());
}

// status: Receives the committed source projection, not a borrowed registry pointer.
// Exception: Owner contention or an unavailable generation leaves status unchanged.
esp_err_t LUNASHELL::readCodexAssistantStatus(CODY::Domain::AssistantStatus &status)
{
    std::unique_lock<std::mutex> guard(s_mutex, std::try_to_lock);
    if (!guard.owns_lock()) return ESP_ERR_TIMEOUT;
    const auto now = esp_timer_get_time();
    return codex_state::copy_assistant_status(status, now > 0 ? static_cast<uint64_t>(now) : 0,
        now > 0 && stateLinkEligibleLocked());
}

// project, title: Full display origin of a semantic question, looked up in the last signed directory only.
uint8_t LUNASHELL::readCodexProjectColor(const char *project, const char *title)
{
    std::unique_lock<std::mutex> guard(s_mutex, std::try_to_lock);
    const auto now = esp_timer_get_time();
    if (!guard.owns_lock() || !s_link_present || s_candidate_present || s_pending != Command::None ||
        !codex_presence::ready_current(s_link_snapshot, now)) return 0;
    return compact_chats::project_color(project, title);
}

// chat: Exact current authenticated chat, or explicit zero to clear the pairing's bookmark.
esp_err_t LUNASHELL::saveCodexSelection(const CODY::Domain::ChatId &chat)
{
    std::unique_lock<std::mutex> guard(s_mutex, std::try_to_lock);
    if (!guard.owns_lock()) return ESP_ERR_TIMEOUT;
    if (!s_link_present || s_candidate_present || s_pending != Command::None) return ESP_ERR_INVALID_STATE;
    if (s_storage_error != ESP_OK) return s_storage_error;
    const auto now = esp_timer_get_time();
    if (now <= 0) return ESP_ERR_INVALID_STATE;
    if (chat != CODY::Domain::ChatId{}) {
        if (!stateLinkEligibleLocked()) return ESP_ERR_INVALID_STATE;
        if (!codex_presence::ready_current(s_link_snapshot, now)) return ESP_ERR_INVALID_STATE;
        const auto validation = compact_chats::validate_selection(chat, now);
        if (validation != ESP_OK) return validation;
    }
    const auto error = codex_recovery::queue_selection(chat, static_cast<uint64_t>(now));
    if (error == ESP_OK && s_worker) xTaskNotifyGive(s_worker);
    return error;
}

// chat: Verified retained bookmark, independent of the current route and never live authority.
esp_err_t LUNASHELL::readCodexSelection(CODY::Domain::ChatId &chat)
{
    std::unique_lock<std::mutex> guard(s_mutex, std::try_to_lock);
    if (!guard.owns_lock()) return ESP_ERR_TIMEOUT;
    if (!s_link_present || s_candidate_present || s_pending != Command::None) return ESP_ERR_NOT_FOUND;
    if (s_storage_error != ESP_OK) return s_storage_error;
    return codex_recovery::read_selection(chat);
}

// result: Historical question/answer projection, with no live ticket authority.
esp_err_t LUNASHELL::readCodexRecovery(CodexRecoveryObservation &result)
{
    std::unique_lock<std::mutex> guard(s_mutex, std::try_to_lock);
    if (!guard.owns_lock()) return ESP_ERR_TIMEOUT;
    if (!s_link_present || s_candidate_present || s_pending != Command::None) return ESP_ERR_NOT_FOUND;
    if (s_storage_error != ESP_OK) return s_storage_error;
    return codex_recovery::read_recovery(result);
}

// executor: Sole settings owner; repeat registration of that owner is idempotent.
// Exception: Rejects null or a different executor without replacing the existing owner.
esp_err_t LUNASHELL::registerCodexNameExecutor(CodexNameExecutor executor)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (executor == nullptr || (s_name_executor != nullptr && s_name_executor != executor)) {
        ESP_LOGE(kTag, "Preferred-name owner registration rejected (%s)", esp_err_to_name(ESP_ERR_INVALID_ARG));
        return ESP_ERR_INVALID_ARG;
    }
    s_name_executor = executor;
    return ESP_OK;
}

#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
// request: Receives an authenticated and unexpired animation command.
// Exception: Returns NOT_FOUND when no valid request is pending.
esp_err_t LUNASHELL::takeCodexAnimation(CodexAnimationRequest &request)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (!s_animation.pending || s_animation.taken || s_animation.complete ||
        esp_timer_get_time() >= s_animation.deadline_us || !s_link_present || s_candidate_present ||
        s_pending != Command::None || s_link_snapshot.state != State::Connected ||
        s_animation.pairing_attempt_id != s_link_snapshot.attempt_id) return ESP_ERR_NOT_FOUND;
    request = s_animation.request;
    s_animation.taken = true;
    return ESP_OK;
}

// request: Exact previously admitted request.
// result: Actual display-owner application result.
// Exception: Rejects expired or replaced requests.
esp_err_t LUNASHELL::completeCodexAnimation(const CodexAnimationRequest &request, esp_err_t result)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (!s_animation.pending || !s_animation.taken || s_animation.complete ||
        esp_timer_get_time() >= s_animation.deadline_us || !s_link_present || s_candidate_present ||
        s_pending != Command::None || s_link_snapshot.state != State::Connected ||
        s_animation.pairing_attempt_id != s_link_snapshot.attempt_id ||
        std::strcmp(request.request_id, s_animation.request.request_id) != 0 ||
        request.scene != s_animation.request.scene || request.operation != s_animation.request.operation) {
        return ESP_ERR_INVALID_STATE;
    }
    s_animation.result = result;
    s_animation.complete = true;
    xTaskNotifyGive(s_worker);
    return ESP_OK;
}

// request: Non-owning output receiving one authenticated transient request.
// Exception: Returns NOT_FOUND when empty/expired/retired; the worker does not sample sensors.
esp_err_t LUNASHELL::takeCodexDebugScreen(CodexDebugScreenRequest &request)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (!s_debug_screen.pending || s_debug_screen.taken || s_debug_screen.complete ||
        esp_timer_get_time() >= s_debug_screen.deadline_us || !s_link_present || s_candidate_present ||
        s_pending != Command::None || s_link_snapshot.state != State::Connected ||
        s_debug_screen.pairing_attempt_id != s_link_snapshot.attempt_id) {
        return ESP_ERR_NOT_FOUND;
    }
    request = s_debug_screen.request;
    s_debug_screen.taken = true;
    return ESP_OK;
}

// request: Exact immutable id/mode/scroll previously admitted by the mailbox.
// result: Actual view application error; signed esp_err_t is preserved on the wire.
// channel_count: Actual compiled channel count returned even when a scroll is rejected.
// Exception: Returns INVALID_STATE for a retired request; never acknowledges visible pixels.
esp_err_t LUNASHELL::completeCodexDebugScreen(const CodexDebugScreenRequest &request,
                                           esp_err_t result, uint8_t channel_count)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (!s_debug_screen.pending || !s_debug_screen.taken || s_debug_screen.complete ||
        esp_timer_get_time() >= s_debug_screen.deadline_us || !s_link_present || s_candidate_present ||
        s_pending != Command::None || s_link_snapshot.state != State::Connected ||
        s_debug_screen.pairing_attempt_id != s_link_snapshot.attempt_id ||
        std::strcmp(request.request_id, s_debug_screen.request.request_id) != 0 ||
        request.screen != s_debug_screen.request.screen || request.scroll != s_debug_screen.request.scroll) {
        ESP_LOGE(kTag, "CCP Debug completion rejected (%s)", esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    s_debug_screen.result = result;
    s_debug_screen.channel_count = channel_count;
    s_debug_screen.complete = true;
    if (result != ESP_OK) {
        // A Debug route is optional. Publish the actual service error while the
        // authenticated transport remains connected; do not claim view success.
        publishLocked(State::Connected, result);
        ESP_LOGE(kTag, "Optional CCP Debug view rejected (%s)", esp_err_to_name(result));
    }
    xTaskNotifyGive(s_worker);
    return ESP_OK;
}
#endif

// No parameters: a canonical LAN-ready or completed-wake event requests one prompt recheck.
// Exception: Returns INVALID_STATE before initialization or the actual notification failure.
extern "C" esp_err_t LUNASHELL_codex_link_notify_network_ready(void)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    // Before initialization there is no owner to publish into.
    esp_err_t error = ESP_ERR_INVALID_STATE;
    if (s_worker != nullptr) {
        if (!networkReadyAdmittedLocked() || (s_network_ready_pending &&
            s_network_ready_attempt_id == s_link_snapshot.attempt_id)) {
            // Dormant/pairing/explicit-command states need no discovery wake.
            // An already queued hint is coalesced; neither case claims presence.
            return ESP_OK;
        }
        if (xTaskNotifyGive(s_worker) == pdPASS) {
            // The worker cannot consume this until the owner lock is released.
            s_network_ready_attempt_id = s_link_snapshot.attempt_id;
            s_network_ready_pending = true;
            return ESP_OK;
        }
        error = ESP_FAIL;
        publishLocked(s_link_snapshot.state, error);
    }
    ESP_LOGE(kTag, "CCP hint failed (%s)", esp_err_to_name(error));
    return error;
}

// No parameters: loads exact retained state and binds the fixed CCP1 device port.
// Exception: Returns the original storage/crypto error or the logged socket/task failure.
extern "C" esp_err_t LUNASHELL_codex_link_service_init(void)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (s_worker != nullptr) {
        return s_storage_error;
    }
    const psa_status_t crypto_status = psa_crypto_init();
    if (crypto_status != PSA_SUCCESS) {
        const esp_err_t error = logCryptoFailure("CCP crypto initialization", crypto_status);
        publishLocked(State::Failed, error);
        return error;
    }
    esp_err_t error = loadPersistedLink();
    LUNASHELL::codex_saved::load();
    LUNASHELL::codex_state_saved::load(s_link_present ? s_persisted_link.pc_id : nullptr,
        s_link_present ? s_persisted_link.link_key : nullptr);
    LUNASHELL::codex_recovery::load(s_link_present ? s_persisted_link.pc_id : nullptr,
        s_link_present ? s_persisted_link.link_key : nullptr);
    // An optional CCP storage fault keeps a repair-only command owner alive.
    // Initialization still returns the original error and the snapshot remains failed.
    s_storage_error = error;
    s_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
    if (s_socket < 0) {
        ESP_LOGE(kTag, "CCP socket creation failed: errno=%d", errno);
        publishLocked(State::Failed, ESP_FAIL);
        return ESP_FAIL;
    }
    int enabled = 1;
    if (setsockopt(s_socket, SOL_SOCKET, SO_BROADCAST, &enabled, sizeof(enabled)) != 0 ||
        setsockopt(s_socket, SOL_SOCKET, SO_REUSEADDR, &enabled, sizeof(enabled)) != 0) {
        ESP_LOGE(kTag, "CCP socket option failed: errno=%d", errno);
        close(s_socket);
        s_socket = -1;
        publishLocked(State::Failed, ESP_FAIL);
        return ESP_FAIL;
    }
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(kDevicePort);
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s_socket, reinterpret_cast<const sockaddr *>(&address), sizeof(address)) != 0) {
        ESP_LOGE(kTag, "CCP UDP port %u bind failed: errno=%d",
                 static_cast<unsigned>(kDevicePort), errno);
        close(s_socket);
        s_socket = -1;
        publishLocked(State::Failed, ESP_FAIL);
        return ESP_FAIL;
    }
    // A monolithic PBKDF2 call must not outrank or migrate onto the frame owner.
    // CPU0 acquisition/radio tasks retain priority over this background work.
    s_worker = xTaskCreateStaticPinnedToCore(
        codexLinkWorker,
        "LUNASHELL_ccp",
        kWorkerStackSize,
        nullptr,
        kWorkerPriority,
        s_worker_stack,
        &s_worker_control,
        LUNASHELL::task_affinity::kCcpCoreId
    );
    if (s_worker == nullptr) {
        ESP_LOGE(kTag, "CCP worker creation failed (%s)", esp_err_to_name(ESP_ERR_NO_MEM));
        close(s_socket);
        s_socket = -1;
        publishLocked(State::Failed, ESP_ERR_NO_MEM);
        return ESP_ERR_NO_MEM;
    }
    // Retained identities reconnect under the acquisition owner even when Home
    // chooses a local companion and no setup screen requests discovery.
    const State restored = s_candidate_present || s_link_present ? State::Discovering : State::Idle;
    publishLocked(s_storage_error == ESP_OK ? restored : State::Failed, s_storage_error);
    return s_storage_error;
}

// action: Start initial pairing, explicitly confirmed replacement, discovery or cancellation.
// expected_attempt_id: Exact canonical attempt identity observed by the caller.
// Exception: Rejects implicit replacement, stale confirmations and conflicting pending commands.
extern "C" esp_err_t LUNASHELL_codex_link_request(
    LUNASHELL_codex_link_action_t action,
    uint32_t expected_attempt_id
)
{
    Command command = Command::None;
    switch (action) {
    case LUNASHELL_CODEX_LINK_ACTION_START_PAIRING:
    case LUNASHELL_CODEX_LINK_ACTION_REPLACE_PAIRING:
        command = Command::StartPairing;
        break;
    case LUNASHELL_CODEX_LINK_ACTION_START_DISCOVERY:
        command = Command::StartDiscovery;
        break;
    case LUNASHELL_CODEX_LINK_ACTION_CANCEL:
        command = Command::Cancel;
        break;
    case LUNASHELL_CODEX_LINK_ACTION_FORGET_PAIRING:
        command = Command::ForgetPairing;
        break;
    default:
        return reject(action, expected_attempt_id, ESP_ERR_INVALID_ARG);
    }
    std::lock_guard<std::mutex> guard(s_mutex);
    if (s_worker == nullptr || expected_attempt_id != s_link_snapshot.attempt_id ||
        s_pending != Command::None) {
        return reject(action, expected_attempt_id, ESP_ERR_INVALID_STATE);
    }
    const State state = s_link_snapshot.state;
    if (s_storage_error != ESP_OK && command != Command::ForgetPairing) {
        return reject(action, expected_attempt_id, s_storage_error);
    }
    if (command == Command::StartPairing) {
        const bool replacement_confirmed = action == LUNASHELL_CODEX_LINK_ACTION_REPLACE_PAIRING;
        if ((s_link_present || s_candidate_present) != replacement_confirmed) {
            ESP_LOGE(kTag, "CCP pairing admission rejected: retained=%u replacement_confirmed=%u",
                     s_link_present, replacement_confirmed);
            return reject(action, expected_attempt_id, ESP_ERR_INVALID_STATE);
        }
        if (state == State::StartingPairing || state == State::Pairing ||
            s_link_snapshot.attempt_id == UINT32_MAX) {
            return reject(action, expected_attempt_id, ESP_ERR_INVALID_STATE);
        }
        if (LUNASHELL::codexEventIsOpen(s_event_snapshot.state)) {
            // Explicit replacement retires the outstanding recipient ticket.
            // Keeping the old pairing on a later Cancel does not revive it.
            s_event_snapshot.state = LUNASHELL::CodexEventState::Cancelled;
            s_event_snapshot.last_error = ESP_ERR_INVALID_STATE;
            s_reply_pending = false;
            ++s_event_snapshot.revision;
            const esp_err_t event_error = publishEventLocked();
            if (event_error != ESP_OK) {
                return reject(action, expected_attempt_id, event_error);
            }
        }
        ++s_link_snapshot.attempt_id;
        s_pending = command;
        clearPairingSecretsLocked();
        clearActivationReplayLocked();
        publishLocked(State::StartingPairing, ESP_OK);
    } else if (command == Command::StartDiscovery) {
        if ((!s_link_present && !s_candidate_present) ||
            (state != State::Paired && state != State::Discovering &&
             state != State::Connected && state != State::Failed && state != State::TimedOut &&
             state != State::AwaitingConfirmation)) {
            return reject(action, expected_attempt_id, ESP_ERR_INVALID_STATE);
        }
        s_pending = command;
        publishLocked(State::Discovering, ESP_OK);
    } else if (command == Command::ForgetPairing) {
        s_pending = command;
        publishLocked(state, s_storage_error);
    } else {
        if ((state == State::Idle || state == State::Paired) && !s_candidate_present) {
            return reject(action, expected_attempt_id, ESP_ERR_INVALID_STATE);
        }
        s_pending = command;
        publishLocked(state, ESP_OK);
    }
    xTaskNotifyGive(s_worker);
    return ESP_OK;
}

// buffer: Caller-owned destination for six display characters plus terminator.
// buffer_size: Exact writable destination capacity.
// expected_attempt_id: Active pairing attempt identity from the canonical snapshot.
// Exception: Rejects stale attempts and every state outside the active code window.
extern "C" esp_err_t LUNASHELL_codex_link_copy_pairing_code(
    char *buffer,
    size_t buffer_size,
    uint32_t expected_attempt_id
)
{
    if (buffer == nullptr || buffer_size < sizeof(s_pairing_code)) {
        return ESP_ERR_INVALID_SIZE;
    }
    std::lock_guard<std::mutex> guard(s_mutex);
    if (s_link_snapshot.state != State::Pairing ||
        expected_attempt_id != s_link_snapshot.attempt_id ||
        s_pairing_code[0] == '\0' ||
        esp_timer_get_time() >= s_link_snapshot.deadline_at_us) {
        return ESP_ERR_INVALID_STATE;
    }
    std::memcpy(buffer, s_pairing_code, sizeof(s_pairing_code));
    return ESP_OK;
}

// No parameters: one explicit action admits an authenticated PC time request.
// Exception: Returns an actual link, busy, or snapshot publication failure.
extern "C" esp_err_t LUNASHELL_codex_request_pc_time(void)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (s_worker == nullptr) return ESP_ERR_INVALID_STATE;
    const auto error = queuePcTimeLocked(true);
    if (error == ESP_OK) xTaskNotifyGive(s_worker);
    else ESP_LOGW(kTag, "PC time request not admitted (%s)", esp_err_to_name(error));
    return error;
}

// No parameters: scrub only the current private reply and pending acknowledgement.
// Exception: Returns the original canonical event publication failure.
extern "C" esp_err_t LUNASHELL_codex_clear_reply_speech(void)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (s_find_speech_requested) s_next_find_at_us = 0; // Replace a pending packet carrying the former opt-in.
    s_find_speech_requested = false;
    s_reply_speech_ack_valid = false;
    wipe(s_reply_speech_ack_id, sizeof(s_reply_speech_ack_id));
    std::memcpy(s_find_speech_ack, "-", 2);
    wipe(s_event_candidate.reply_speech, sizeof(s_event_candidate.reply_speech));
    wipe(&s_event_encrypted_reply, sizeof(s_event_encrypted_reply));
    wipePrivateReply(s_event_rollback);
    if (s_event_snapshot.reply_speech[0] == '\0' && s_event_snapshot.reply_segment_count == 0) return ESP_OK;
    wipe(s_event_snapshot.reply_speech, sizeof(s_event_snapshot.reply_speech));
    s_event_snapshot.reply_segment_index = 0;
    s_event_snapshot.reply_segment_count = 0;
    ++s_event_snapshot.revision;
    const auto error = publishEventLocked();
    if (error != ESP_OK) ESP_LOGE(kTag, "CCP reply speech opt-out publication failed (%s)", esp_err_to_name(error));
    return error;
}

// expected_request_id: Exact current authenticated ReplyReady identity.
// segment: Segment whose speech owner reported real completion.
// Exception: Returns stale, disabled, expired or unavailable transport status.
extern "C" esp_err_t LUNASHELL_codex_reply_speech_completed(const char *expected_request_id, uint16_t segment)
{
    if (expected_request_id == nullptr || strnlen(expected_request_id, 33) != 32) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> guard(s_mutex);
    const int64_t now = esp_timer_get_time();
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
    LUNASHELL::CodyOptionsObservation options{};
    const auto options_error = LUNASHELL::DeviceSnapshotService::instance().readCodyOptionsObservation(options);
    if (options_error != ESP_OK) return options_error;
    if (!options.preferences.synth_voice_valid || options.preferences.synth_voice_error != ESP_OK ||
        !options.preferences.synth_voice_enabled) return ESP_ERR_INVALID_STATE;
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
    if (!s_find_speech_requested || !LUNASHELL_audio_user_sounds_enabled() || s_worker == nullptr ||
        s_link_snapshot.state != State::Connected || !s_event_snapshot.data_valid || s_event_snapshot.data_stale ||
        s_event_snapshot.last_error != ESP_OK || s_event_snapshot.kind != LUNASHELL::CodexEventKind::ReplyReady ||
        s_event_snapshot.state != LUNASHELL::CodexEventState::Pending ||
        (s_event_snapshot.expires_at_us > 0 && now >= s_event_snapshot.expires_at_us) ||
        std::strcmp(expected_request_id, s_event_snapshot.request_id) != 0 ||
        s_event_snapshot.reply_speech[0] == '\0' || s_event_snapshot.reply_segment_index != segment)
        return ESP_ERR_INVALID_STATE;
    std::memcpy(s_reply_speech_ack_id, expected_request_id, sizeof(s_reply_speech_ack_id));
    s_reply_speech_ack_segment = segment;
    s_reply_speech_ack_valid = true;
    s_next_find_at_us = 0;
    xTaskNotifyGive(s_worker);
    return ESP_OK;
}

// expected_request_id: Immutable identity displayed before explicit Send confirmation.
// choice_id: Semantic option identity, never a storage index or caption.
// Exception: Returns state, freshness, expiry, schema or publication admission failures.
extern "C" esp_err_t LUNASHELL_codex_event_reply(const char *expected_request_id, const char *choice_id)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    const auto now = esp_timer_get_time();
    const bool fresh = s_worker != nullptr && s_pending == Command::None && s_link_present &&
        !s_candidate_present && s_storage_error == ESP_OK &&
        LUNASHELL::codex_presence::ready_current(s_link_snapshot, now) &&
        s_event_snapshot.data_valid && !s_event_snapshot.data_stale &&
        now >= s_event_snapshot.last_success_at_us &&
        now - s_event_snapshot.last_success_at_us < kReadyExpiryUs;
    esp_err_t error = LUNASHELL::submitCodexChoice(eventTransactionLocked(), expected_request_id,
        choice_id, fresh, now);
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "CCP decision reply admission rejected (%s)", esp_err_to_name(error));
        return error;
    }
    ++s_event_snapshot.revision;
    error = publishEventLocked();
    if (error != ESP_OK) {
        // No packet was queued. Preserve a visible, retryable admission error.
        s_event_snapshot.state = LUNASHELL::CodexEventState::Pending;
        s_event_snapshot.selected_id[0] = '\0';
        s_event_snapshot.last_error = error;
        ++s_event_snapshot.revision;
        return error;
    }
    error = now > 0 ? LUNASHELL::codex_recovery::queue_answer(expected_request_id, choice_id,
        static_cast<uint64_t>(now)) : ESP_ERR_INVALID_STATE;
    if (error != ESP_OK) {
        // The visible attempt was not admitted to write-ahead storage. Do not
        // leave a reply pending, and show the reason against the same question.
        s_event_snapshot.state = LUNASHELL::CodexEventState::Pending;
        s_event_snapshot.selected_id[0] = '\0';
        s_event_snapshot.last_error = error;
        ++s_event_snapshot.revision;
        const auto publication = publishEventLocked();
        if (publication != ESP_OK) {
            ESP_LOGE(kTag, "CCP durable answer admission publication failed (%s)", esp_err_to_name(publication));
        }
        return error;
    }
    s_reply_pending = true;
    s_next_reply_at_us = 0;
    xTaskNotifyGive(s_worker);
    return ESP_OK;
}

// request_id: Exact displayed row identity.
// kind: Expected event kind, or None for any authenticated notification row.
bool inboxRowCurrentLocked(const char *request_id, LUNASHELL::CodexEventKind kind)
{
    const auto now = esp_timer_get_time();
    if (request_id == nullptr || !s_inbox_observation.data_valid || s_inbox_observation.data_stale ||
        s_inbox_observation.last_error != ESP_OK ||
        !LUNASHELL::codex_presence::ready_current(s_link_snapshot, now) ||
        now < s_inbox_observation.last_success_at_us ||
        now - s_inbox_observation.last_success_at_us >= kReadyExpiryUs) return false;
    for (uint8_t index = 0; index < s_inbox_observation.count; ++index) {
        const auto &row = s_inbox_observation.rows[index];
        if ((kind == LUNASHELL::CodexEventKind::None || row.kind == kind) &&
            std::strcmp(row.request_id, request_id) == 0) return true;
    }
    return false;
}

// offset: Requested first visible row within the bounded queue.
// Exception: Returns the original state or range error without changing the current projection.
extern "C" esp_err_t LUNASHELL_codex_inbox_page(uint8_t offset)
{
    if (offset >= LUNASHELL::kCodexInboxCapacity) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> guard(s_mutex);
    if (s_worker == nullptr || s_pending != Command::None || !s_link_present ||
        s_link_snapshot.state != State::Connected) return ESP_ERR_INVALID_STATE;
    if (s_inbox_offset != offset) {
        s_inbox_offset = offset;
        s_next_find_at_us = 0;
        xTaskNotifyGive(s_worker);
    }
    return ESP_OK;
}

// request_id: Exact authenticated informational notification shown in its detail or inbox row.
// Exception: Returns stale/identity/operation errors, preserving existing admission.
extern "C" esp_err_t LUNASHELL_codex_inbox_dismiss(const char *request_id)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    using Kind = LUNASHELL::CodexEventKind;
    const auto now = esp_timer_get_time();
    const bool current_detail = request_id != nullptr && s_event_snapshot.kind != Kind::None &&
        s_event_snapshot.kind != Kind::Question && s_event_snapshot.state == LUNASHELL::CodexEventState::Pending &&
        s_event_snapshot.data_valid && !s_event_snapshot.data_stale && s_event_snapshot.last_error == ESP_OK &&
        s_event_snapshot.last_success_at_us > 0 && now >= s_event_snapshot.last_success_at_us &&
        now - s_event_snapshot.last_success_at_us < kReadyExpiryUs &&
        std::strcmp(s_event_snapshot.request_id, request_id) == 0;
    const bool current_row = inboxRowCurrentLocked(request_id, Kind::None) && !inboxRowCurrentLocked(request_id, Kind::Question);
    if (s_worker == nullptr || s_pending != Command::None || !s_link_present || s_candidate_present ||
        s_storage_error != ESP_OK || !LUNASHELL::codex_presence::ready_current(s_link_snapshot, now) ||
        (!current_detail && !current_row) || std::strcmp(s_inbox_dismiss, "00000000000000000000000000000000") != 0) {
        return ESP_ERR_INVALID_STATE;
    }
    std::memcpy(s_inbox_dismiss, request_id, sizeof(s_inbox_dismiss));
    s_next_find_at_us = 0;
    xTaskNotifyGive(s_worker);
    return ESP_OK;
}

// request_id: Canonical advertised notification selected without answering or dismissing it.
// Exception: Returns admission/publication failure and retains an in-flight reply on rejection.
extern "C" esp_err_t LUNASHELL_codex_event_select(const char *request_id)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (s_park_request_id[0] != '\0') return ESP_ERR_INVALID_STATE;
    const bool fresh = s_worker != nullptr && s_pending == Command::None && s_link_present &&
        s_link_snapshot.state == State::Connected && s_event_snapshot.data_valid && !s_event_snapshot.data_stale;
    auto admission = LUNASHELL::selectCodexQuestion(eventTransactionLocked(), request_id,
        fresh, esp_timer_get_time());
    using EventState = LUNASHELL::CodexEventState;
    const bool waiting = s_event_snapshot.state == EventState::Sending ||
        s_event_snapshot.state == EventState::Received;
    const bool closing_question = s_event_snapshot.kind == LUNASHELL::CodexEventKind::Question &&
        s_event_snapshot.state != EventState::None && s_event_snapshot.state != EventState::Pending;
    if (admission != ESP_OK && !waiting && !closing_question && s_pending == Command::None &&
        inboxRowCurrentLocked(request_id, LUNASHELL::CodexEventKind::None)) {
        if (std::strcmp(s_event_snapshot.request_id, request_id) != 0) {
            std::memcpy(s_event_snapshot.selection_request_id, request_id, sizeof(s_event_snapshot.selection_request_id));
        }
        admission = ESP_OK;
    }
    if (admission != ESP_OK) {
        ESP_LOGE(kTag, "CCP notification selection rejected (%s)", esp_err_to_name(admission));
        return admission;
    }
    ++s_event_snapshot.revision;
    const esp_err_t error = publishEventLocked();
    if (error != ESP_OK) {
        s_event_snapshot.selection_request_id[0] = '\0';
        s_event_snapshot.last_error = error;
        return error;
    }
    std::memcpy(s_manual_event_id, request_id, sizeof(s_manual_event_id));
    s_next_find_at_us = 0;
    xTaskNotifyGive(s_worker);
    return ESP_OK;
}

// request_id: Exact manually opened, unanswered history item. Back preserves unread and answer state.
// Exception: Return identity, lifecycle or snapshot publication failures without affecting a newer item.
extern "C" esp_err_t LUNASHELL_codex_event_release_selection(const char *request_id)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    if (!request_id || !request_id[0] || !s_worker || !s_link_present || s_candidate_present ||
        s_pending != Command::None || s_storage_error != ESP_OK || std::strcmp(request_id, s_manual_event_id) != 0 ||
        std::strcmp(request_id, s_event_snapshot.request_id) != 0 || s_event_snapshot.kind == LUNASHELL::CodexEventKind::None ||
        s_event_snapshot.state != LUNASHELL::CodexEventState::Pending || s_reply_pending ||
        s_event_snapshot.selected_id[0] != '\0' || s_event_snapshot.selection_request_id[0] != '\0') return ESP_ERR_INVALID_STATE;
    s_event_rollback = s_event_snapshot;
    auto transaction = eventTransactionLocked();
    transaction.payload = {};
    transaction.state = LUNASHELL::CodexEventState::None;
    transaction.request_id[0] = '\0';
    ++s_event_snapshot.revision;
    const esp_err_t error = publishEventLocked();
    if (error == ESP_OK) {
        std::memcpy(s_park_request_id, s_manual_event_id, sizeof(s_park_request_id));
        s_manual_event_id[0] = '\0';
        s_next_find_at_us = 0;
        xTaskNotifyGive(s_worker);
    } else {
        s_event_snapshot = s_event_rollback;
    }
    wipePrivateReply(s_event_rollback);
    return error;
}

// expected_request_id: Exact informational or terminal event explicitly dismissed on Cody.
// Exception: Unanswered questions, changed identity and canonical publication errors remain errors.
extern "C" esp_err_t LUNASHELL_codex_event_dismiss(const char *expected_request_id)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    s_event_rollback = s_event_snapshot;
    const esp_err_t admission_error = LUNASHELL::dismissCodexTransaction(eventTransactionLocked(), expected_request_id);
    if (admission_error != ESP_OK) {
        wipePrivateReply(s_event_rollback);
        ESP_LOGE(kTag, "CCP event dismiss rejected (%s)", esp_err_to_name(admission_error));
        return admission_error;
    }
    s_event_snapshot.data_valid = true;
    s_event_snapshot.data_stale = false;
    ++s_event_snapshot.revision;
    const esp_err_t error = publishEventLocked();
    if (error != ESP_OK) {
        // The view has not observed dismissal. Preserve the request so its
        // visible Retry remains admissible after a transient snapshot failure.
        s_event_snapshot = s_event_rollback;
        s_event_snapshot.last_error = error;
        ++s_event_snapshot.revision;
        wipePrivateReply(s_event_rollback);
        return error;
    }
    std::memcpy(s_dismissed_event_id, s_event_rollback.request_id, sizeof(s_dismissed_event_id));
    s_dismissed_event_state = s_event_rollback.kind == LUNASHELL::CodexEventKind::Question
        ? s_event_rollback.state : LUNASHELL::CodexEventState::None;
    wipePrivateReply(s_event_rollback);
    s_reply_pending = false;
    s_next_find_at_us = 0;
    if (s_worker != nullptr) {
        xTaskNotifyGive(s_worker);
    }
    return ESP_OK;
}

#else

// No parameters: no authenticated event owner exists in this profile.
// Exception: None; there is no retained reply speech to clear.
extern "C" esp_err_t LUNASHELL_codex_clear_reply_speech(void)
{
    return ESP_OK;
}

// expected_request_id: Unused in a profile without the authenticated transport.
// segment: Unused segment identity.
// Exception: Returns the actual selected-route unavailability.
extern "C" esp_err_t LUNASHELL_codex_reply_speech_completed(const char *expected_request_id, uint16_t segment)
{
    (void)expected_request_id;
    (void)segment;
    return ESP_ERR_NOT_SUPPORTED;
}

// No parameters: no authenticated PC transport is present in this profile.
extern "C" esp_err_t LUNASHELL_codex_request_pc_time(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

// status: Unchanged when this profile excludes the Cody state link.
// Exception: Returns the unsupported-profile error.
esp_err_t LUNASHELL::readCodexAssistantStatus(CODY::Domain::AssistantStatus &status)
{
    (void)status;
    return ESP_ERR_NOT_SUPPORTED;
}

// status: Cleared when the selected profile excludes the Cody state link.
esp_err_t LUNASHELL::readCodexDomainStatus(CodexDomainStatus &status)
{
    status = {};
    return ESP_ERR_NOT_SUPPORTED;
}

// query: Unused request in a profile without Cody state support.
// result: Left untouched when the profile does not own a domain.
esp_err_t LUNASHELL::readCodexDomain(const CODY::Domain::StateQuery &query,
                                    CODY::Domain::StateQueryResult &result)
{
    (void)query;
    (void)result;
    return ESP_ERR_NOT_SUPPORTED;
}

// project, title: Unused in a profile without a connected Codex owner.
uint8_t LUNASHELL::readCodexProjectColor(const char *, const char *) { return 0; }

// chat: Unused selection in a profile without the Cody domain.
esp_err_t LUNASHELL::saveCodexSelection(const CODY::Domain::ChatId &chat)
{
    (void)chat;
    return ESP_ERR_NOT_SUPPORTED;
}

// chat: Unchanged in a profile without the Cody domain.
esp_err_t LUNASHELL::readCodexSelection(CODY::Domain::ChatId &chat)
{
    (void)chat;
    return ESP_ERR_NOT_SUPPORTED;
}

// result: Unchanged in a profile without the Cody domain.
esp_err_t LUNASHELL::readCodexRecovery(CodexRecoveryObservation &result)
{
    (void)result;
    return ESP_ERR_NOT_SUPPORTED;
}

// request_id: Unused queue identity in a build without the authenticated transport.
// Exception: Returns the actual selected-route unavailability.
extern "C" esp_err_t LUNASHELL_codex_event_select(const char *request_id)
{
    (void)request_id;
    return ESP_ERR_NOT_SUPPORTED;
}

// executor: Unused owner in a profile where the authenticated Cody transport is not compiled.
// Exception: Returns ESP_ERR_NOT_SUPPORTED without registering or invoking an owner.
esp_err_t LUNASHELL::registerCodexNameExecutor(CodexNameExecutor executor)
{
    (void)executor;
    return ESP_ERR_NOT_SUPPORTED;
}

// request_id: Unused history selection in a profile without CCP.
// Exception: Returns ESP_ERR_NOT_SUPPORTED without changing an event.
extern "C" esp_err_t LUNASHELL_codex_event_release_selection(const char *request_id)
{
    (void)request_id;
    return ESP_ERR_NOT_SUPPORTED;
}

// expected_request_id: Unused request in a profile without CCP support.
// choice_id: Unused choice in a profile without CCP support.
// Exception: Always returns ESP_ERR_NOT_SUPPORTED.
extern "C" esp_err_t LUNASHELL_codex_event_reply(const char *expected_request_id, const char *choice_id)
{
    (void)expected_request_id;
    (void)choice_id;
    return ESP_ERR_NOT_SUPPORTED;
}

// expected_request_id: Unused request in a profile without CCP support.
// Exception: Always returns ESP_ERR_NOT_SUPPORTED.
extern "C" esp_err_t LUNASHELL_codex_event_dismiss(const char *expected_request_id)
{
    (void)expected_request_id;
    return ESP_ERR_NOT_SUPPORTED;
}

// offset: Unused queue offset in a profile without CCP support.
// Exception: Always returns ESP_ERR_NOT_SUPPORTED.
extern "C" esp_err_t LUNASHELL_codex_inbox_page(uint8_t offset)
{
    (void)offset;
    return ESP_ERR_NOT_SUPPORTED;
}

// request_id: Unused event identity in a profile without CCP support.
// Exception: Always returns ESP_ERR_NOT_SUPPORTED.
extern "C" esp_err_t LUNASHELL_codex_inbox_dismiss(const char *request_id)
{
    (void)request_id;
    return ESP_ERR_NOT_SUPPORTED;
}

// No parameters: CCP1 is unavailable outside the selected Cody Wi-Fi profile.
// Exception: Returns ESP_ERR_NOT_SUPPORTED; no worker notification was attempted.
extern "C" esp_err_t LUNASHELL_codex_link_notify_network_ready(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

// No parameters: CCP1 is unavailable outside the selected Cody Wi-Fi profile.
extern "C" esp_err_t LUNASHELL_codex_link_service_init(void)
{
    return ESP_ERR_NOT_SUPPORTED;
}

// action: Unused action in a profile without CCP1 support.
// expected_attempt_id: Unused canonical identity in this profile.
extern "C" esp_err_t LUNASHELL_codex_link_request(
    LUNASHELL_codex_link_action_t action,
    uint32_t expected_attempt_id
)
{
    (void)action;
    (void)expected_attempt_id;
    return ESP_ERR_NOT_SUPPORTED;
}

// buffer: Unused destination in a profile without CCP1 support.
// buffer_size: Unused writable capacity.
// expected_attempt_id: Unused attempt identity.
extern "C" esp_err_t LUNASHELL_codex_link_copy_pairing_code(
    char *buffer,
    size_t buffer_size,
    uint32_t expected_attempt_id
)
{
    (void)buffer;
    (void)buffer_size;
    (void)expected_attempt_id;
    return ESP_ERR_NOT_SUPPORTED;
}

#endif
