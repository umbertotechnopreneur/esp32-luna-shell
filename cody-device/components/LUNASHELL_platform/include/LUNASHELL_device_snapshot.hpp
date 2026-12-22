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
 * Original file notice:
 *
 * Firmware backend support module.
 *
 * Copyright (c) 2026
 *
 * VBWR E */


#pragma once

#ifdef ESP_PLATFORM
#include "sdkconfig.h"
#endif

#include "LUNASHELL_provisioning_state.hpp"
#include "LUNASHELL_codex_events.hpp"
#include "LUNASHELL_codex_presence.hpp"
#include "LUNASHELL_codex_state_status.hpp"
#include "LUNASHELL_codex_recovery.hpp"
#include "LUNASHELL_voice_input.hpp"
#include "LUNASHELL_activity.hpp"
#include "LUNASHELL_battery_endurance.hpp"
#include "LUNASHELL_openrouter_catalog.hpp"

#include <cstddef>
#include <cstdint>

#include "esp_err.h"
#include "sdkconfig.h"
#include "LUNASHELL_clock.hpp"
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
#include "LUNASHELL_speech_state.hpp"
#endif
#include "LUNASHELL_power_policy.hpp"

namespace LUNASHELL {

struct AssistantCatalog;

struct SensorFusionResult;

enum class DeviceHealth : uint8_t {
    Unknown,
    Ready,
    Degraded,
    Missing,
};

struct ComponentSnapshot {
    DeviceHealth health = DeviceHealth::Unknown;
    esp_err_t last_error = ESP_ERR_INVALID_STATE;
    bool data_valid = false;
    bool data_stale = false;
    int64_t last_attempt_at_us = 0;
    int64_t last_success_at_us = 0;
};

inline constexpr int64_t kCodexMeterExternalIntervalUs = 60'000'000;
inline constexpr int64_t kCodexMeterBatteryIntervalUs = 600'000'000;
// Both usage projections and their connection proof must survive a scheduled read.
inline constexpr int64_t kCodexMeterLeaseUs = kCodexMeterBatteryIntervalUs + 30'000'000;

struct BatterySnapshot : ComponentSnapshot {
    // Configuration readback only; physical key timing remains unmeasured.
    bool power_key_config_valid = false;
    uint16_t power_on_hold_ms = 0;
    uint16_t emergency_power_off_hold_ms = 0;
    bool battery_present = false;
    bool usb_present = false;
    bool vbus_good = false;
    bool batfet_enabled = false;
    bool battery_active_mode = false;
    bool thermal_regulation_active = false;
    bool input_current_limit_active = false;
    bool level_percent_valid = false;
    bool battery_mv_valid = false;
    int level_percent = -1;
    int battery_mv = 0;
    int usb_mv = 0;
    int system_mv = 0;
    float die_temperature_c = 0.0F;
    char power_state[16] = "unknown";
    char charger_phase[20] = "unknown";
};

struct ImuSnapshot : ComponentSnapshot {
    ComponentSnapshot calibration;
    float acceleration_mps2[3] = {};
    float angular_velocity_dps[3] = {};
    float temperature_c = 0.0F;
    bool calibrated = false;
    bool calibration_stationary = false;
    uint16_t calibration_samples = 0;
    float calibration_accel_max_span_mps2 = 0.0F;
    float calibration_gyro_max_span_dps = 0.0F;
    float acceleration_bias_mps2[3] = {};
    float angular_velocity_bias_dps[3] = {};
    // Same measured acceleration before software smoothing, with the admitted bias applied.
    // Consumers also require current canonical IMU validity and the matching success timestamp.
    float gesture_acceleration_mps2[3] = {};
    bool gesture_acceleration_valid = false;
    int64_t gesture_sampled_at_us = 0;

    // No parameters. The gesture consumer still applies its own age limit.
    // Exception: None. Zero rejects missing or mismatched raw measurements.
    int64_t gesture_timestamp() const
    {
        return health == DeviceHealth::Ready && data_valid && !data_stale && last_error == ESP_OK &&
            gesture_acceleration_valid && gesture_sampled_at_us == last_success_at_us ?
            gesture_sampled_at_us : 0;
    }
};
static_assert(sizeof(ImuSnapshot) <= 152,
    "Review acquisition and nested observation stack budgets before growing IMU data");

struct RtcSnapshot : ComponentSnapshot {
    ComponentSnapshot system_time;
    bool clock_integrity = false;
    bool system_time_valid = false;
    bool synchronized = false;
    uint16_t year = 0;
    uint8_t month = 0;
    uint8_t day = 0;
    uint8_t hour = 0;
    uint8_t minute = 0;
    uint8_t second = 0;
    char source[8] = "none";
    char timezone[40] = "UTC0";
};

// Only the time owner confirms a network sample for a particular association.
enum class WifiTimeState : uint8_t { Unknown, Disabled, Pending, Delayed, Applied, Failed };

// Actual system-clock observation by the time owner, not an extrapolated RTC sample.
struct ClockSnapshot : ComponentSnapshot {
    NetworkTimeSyncState network_sync_state = NetworkTimeSyncState::Idle;
    WifiTimeState wifi_time_state = WifiTimeState::Unknown;
    uint32_t wifi_time_association_count = 0;
    esp_err_t network_sync_error = ESP_OK;
    // Independent error restoring periodic network time; not the manual request result.
    esp_err_t network_auto_error = ESP_OK;
    int64_t utc_epoch_seconds = 0;
    uint16_t local_minute = 0;
    uint16_t local_year = 0;
    uint8_t local_month = 0;
    uint8_t local_day = 0;
    uint8_t local_weekday = 0;
    uint8_t local_second = 0;
    ClockTimezone timezone = ClockTimezone::Utc;
    bool utc_offset_valid = false;
    int16_t utc_offset_minutes = 0;
    bool preferences_valid = false;
    bool routines_enabled = false;
    bool quiet_hours_enabled = false;
    uint16_t quiet_start_minute = 0;
    uint16_t quiet_end_minute = 0;
    RoutinePeriod period = RoutinePeriod::Unavailable;
    bool quiet = false;
    char source[8] = "none";
};

// Last synchronization measurement is historical, not a continuously sampled metric.
struct RtcDriftSnapshot : ComponentSnapshot {
    ComponentSnapshot baseline;
    bool offset_valid = false;
    bool rate_valid = false;
    int32_t rtc_minus_reference_seconds = 0;
    float rate_ppm = 0;
    float rate_uncertainty_ppm = 0;
    uint32_t interval_seconds = 0;
    uint32_t offset_uncertainty_seconds = 0;
    int64_t reference_utc_seconds = 0;
    int64_t rtc_sampled_at_us = 0;
    char source[8] = "none";
};

struct GpsSnapshot : ComponentSnapshot {
    uint32_t pending_nmea_bytes = 0;
    bool has_fix = false;
    bool utc_valid = false;
    uint8_t fix_quality = 0;
    uint8_t satellites = 0;
    double latitude_degrees = 0.0;
    double longitude_degrees = 0.0;
    float altitude_m = 0.0F;
    float speed_mps = 0.0F;
    float course_degrees = 0.0F;
    float hdop = 0.0F;
    char utc_time[11] = {};
    char utc_date[11] = {};
    char first_sentence[181] = {};
};

constexpr std::size_t kAudioSpectrumBandCount = 16;

enum class PlaybackState : uint8_t { Unavailable, Idle, Playing, Failed };
struct PlaybackSnapshot : ComponentSnapshot {
    PlaybackState state = PlaybackState::Unavailable;
    bool level_valid = false;
    uint32_t mean_level = 0;
    uint32_t sample_rate_hz = 0;
    uint8_t volume_percent = 0;
    // Application cue identity from the successful write; zero means generic PCM.
    uint32_t cue_id = 0;
};

struct AudioSnapshot {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    // Original microphone block time of the last confirmed external onset; zero before the first.
    int64_t last_external_sound_at_us = 0;
#endif
    PlaybackSnapshot playback;
    ComponentSnapshot speaker;
    ComponentSnapshot microphone;
    ComponentSnapshot spectrum;
    uint8_t channel_count = 0;
    uint32_t sample_rate_hz = 0;
    uint32_t microphone_mean_level = 0;
    uint32_t microphone_peak_level = 0;
    uint32_t channel_mean_level[2] = {};
    uint32_t channel_peak_level[2] = {};
    uint8_t channel_spectrum[2][kAudioSpectrumBandCount] = {};
    uint32_t spectrum_sequence = 0;
};

// Stable identities are independent of a model's position in ESP-SR arrays.
enum class WakeWordId : uint8_t {
    None,
    Sophia,
};

enum class VoiceState : uint8_t {
    Disabled,
    Starting,
    Listening,
    Paused,
    Failed,
};

struct VoiceSnapshot : ComponentSnapshot {
    VoiceInputObservation input{};
    VoiceState state = VoiceState::Disabled;
    WakeWordId configured_word = WakeWordId::None;
    WakeWordId detected_word = WakeWordId::None;
    uint64_t detection_sequence = 0;
    // Historical event time stays intact when listening pauses or fails.
    int64_t detected_at_us = 0;
    char model_name[32] = {};
};

enum class WifiDisconnectCause : uint8_t { Other, Authentication, HandshakeTimeout, NetworkMissing };

struct WifiSnapshot : ComponentSnapshot {
    // Connectivity is an event-owned fact even when a reconnect operation fails.
    bool connection_state_valid = false;
    bool started = false;
    bool credentials_configured = false;
    bool connect_requested = false;
    bool connected = false;
    bool ip_acquired = false;
    bool reconnect_pending = false;
    int8_t rssi = 0;
    uint8_t channel = 0;
    bool rssi_valid = false;
    esp_err_t rssi_error = ESP_ERR_INVALID_STATE;
    int64_t rssi_sampled_at_us = 0;

    uint16_t last_disconnect_reason = 0;
    WifiDisconnectCause disconnect_cause = WifiDisconnectCause::Other;
    uint32_t event_sequence = 0;
    uint32_t connect_attempt_count = 0;
    uint32_t association_count = 0;
    uint32_t reconnect_attempt_count = 0;
    uint32_t disconnect_count = 0;
    bool bssid_valid = false;
    uint8_t bssid[6] = {};
    char ssid[33] = {};
    char ip_address[16] = {};
    char mac_address[18] = {};
};

// One owner-acquired local scan. Passwords and other credentials never enter it.
enum class WifiScanState : uint8_t { Idle, Scanning, Complete, Failed, Unavailable };
enum class WifiNetworkSecurity : uint8_t {
    Open, WpaPersonal, Wpa2Personal, Wpa3Personal, Wpa2Wpa3Personal, Enterprise, Unsupported
};
inline constexpr size_t kWifiScanMaxNetworks = 16;
struct WifiScanNetwork {
    char ssid[33] = {};
    uint8_t bssid[6] = {};
    int8_t rssi = 0;
    uint8_t channel = 0;
    WifiNetworkSecurity security = WifiNetworkSecurity::Unsupported;
};
struct WifiScanSnapshot {
    WifiScanState state = WifiScanState::Idle;
    uint32_t generation = 0;
    uint64_t revision = 0;
    esp_err_t error = ESP_OK;
    int64_t completed_at_us = 0;
    uint8_t count = 0;
    WifiScanNetwork networks[kWifiScanMaxNetworks]{};
};

struct BleSnapshot : ComponentSnapshot {
    bool provisioning = false;
    bool advertising = false;
    bool connected = false;
    uint16_t connection_handle = 0xFFFF;
    uint32_t connection_count = 0;
    uint32_t disconnection_count = 0;
    char device_name[20] = {};
};

struct ProvisioningSnapshot : ComponentSnapshot {
    ProvisioningState state = ProvisioningState::Idle;
    ProvisioningFailureReason failure_reason = ProvisioningFailureReason::None;
    bool initialized = false;
    bool running = false;
    uint32_t session_id = 0;
    uint32_t event_sequence = 0;
    int64_t changed_at_us = 0;
    esp_err_t cleanup_error = ESP_OK;
    // Pairing secrets and credential payloads never enter the public snapshot.
};

struct PairingSessionSnapshot : ComponentSnapshot {
    PairingSessionState state = PairingSessionState::Idle;
    ProvisioningFailureReason failure_reason = ProvisioningFailureReason::None;
    uint32_t attempt_id = 0;
    uint32_t provisioning_session_id = 0;
    int64_t changed_at_us = 0;
    int64_t deadline_at_us = 0;
    esp_err_t cleanup_error = ESP_OK;
    esp_err_t dma_reservation_error = ESP_OK;
    bool command_pending = false;
};

enum class CodexChatTitleState : uint8_t { Unavailable, Current, Unsupported, Error };

inline constexpr uint64_t kCodexChatTitleLifetimeUs = 45000000;

struct CodexActivitySnapshot : ComponentSnapshot {
    CodexActivityState state = CodexActivityState::None;
    uint64_t revision = 0;
    char chat_id[65] = {}; // SHA-256 identity; no transcript or prompt content.
    char project[65] = {}; // Actual bounded ASCII display label, never a chat identity.
    char description[193] = {}; // Actual bounded purpose; no raw prompt, command or transcript.
    char branch[65] = {}; // Genuine checkout branch or explicit DETACHED; empty is unavailable.
    char title[256]{}; // Actual Codex display name from its indexed metadata, never the GUID or prompt.
    CodexChatTitleState title_state = CodexChatTitleState::Unavailable;
    uint64_t title_age_at_receive_us = 0;
    esp_err_t title_error = ESP_ERR_NOT_FOUND;
};

enum class CodexModelSource : uint8_t { Unavailable, HookMetadata };
enum class CodexCostBand : uint8_t { Unknown, Economy, Balanced, Expensive };
enum class CodexCostSource : uint8_t { Unavailable, CodexStandardCatalog };
enum class CodexCompactionState : uint8_t { None, Active, Refreshed, Orphaned, Interrupted, Stale };

// Technical measurements are separate from link liveness and tool-phase snapshots.
// Ages are host durations at receipt, never comparisons between host and device clocks.
struct CodexTechnicalSnapshot : ComponentSnapshot {
    char chat_id[65]{};
    char turn_id[65]{};
    uint64_t revision = 0;
    int64_t received_at_us = 0;
    char model[129]{};
    CodexModelSource model_source = CodexModelSource::Unavailable;
    bool model_valid = false;
    bool model_stale = false;
    uint64_t model_age_at_receive_us = 0;
    char effort[17]{};
    bool effort_valid = false;
    bool effort_stale = false;
    CodexCompactionState compaction = CodexCompactionState::None;
    uint64_t compaction_sequence = 0;
    bool compaction_valid = false;
    bool compaction_age_valid = false;
    uint64_t compaction_age_at_receive_us = 0;
    bool activity_age_valid = false;
    uint64_t activity_age_at_receive_us = 0;
    bool turn_elapsed_valid = false;
    uint64_t turn_elapsed_at_receive_us = 0;
    // Pair coherence is separate from independent native last-call/window presence.
    bool context_valid = false;
    bool context_stale = false;
    bool used_valid = false;
    bool capacity_valid = false;
    bool cumulative_valid = false;
    bool input_valid = false;
    bool output_valid = false;
    bool threshold_valid = false;
    uint64_t used = 0; // Native last model-call total; never the cumulative chat count.
    uint64_t capacity = 0;
    uint64_t cumulative = 0;
    uint64_t input = 0;
    uint64_t output = 0;
    uint64_t threshold = 0;
    uint64_t usage_age_at_receive_us = 0;
    // Host-classified Standard reference, not a bill; expiry is the PC's next local midnight.
    uint64_t cost_age_at_receive_us = 0;
    uint64_t cost_valid_for_us = 0;
    CodexCostBand cost_band = CodexCostBand::Unknown;
    CodexCostSource cost_source = CodexCostSource::Unavailable;
    bool cost_stale = false;
};
static_assert(sizeof(CodexTechnicalSnapshot) <= 512,
    "Technical telemetry projection must remain bounded to a 512-byte caller frame");

// App Server weekly allowance, separate from the tokens used by a particular chat.
// The sample timestamp is the authenticated receipt. The source age retains
// the host observation age independently of the device clock.
struct CodexWeeklyLimitSnapshot : ComponentSnapshot {
    int64_t reset_unix_seconds = 0;
    uint32_t source_age_at_receive_ms = 0;
    uint16_t remaining_basis_points = 0;
};
static_assert(sizeof(CodexWeeklyLimitSnapshot) <= 48,
    "Weekly allowance reads must remain a bounded scalar projection");

enum class CodexCreditKind : uint8_t { Unavailable, Finite, Unlimited };

// Account-level App Server observations. The eight dates end at anchor_unix_day;
// the mask distinguishes missing observations from a measured zero.
struct CodexAccountSnapshot : ComponentSnapshot {
    static constexpr size_t kDailyBucketCount = 8;
    static constexpr size_t kPlanIconSide = 16;
    static constexpr size_t kPlanIconBytes = kPlanIconSide * kPlanIconSide / 8;
    uint64_t daily_tokens[kDailyBucketCount]{};
    uint64_t credit_milliunits = 0;
    int64_t short_reset_unix_seconds = 0;
    uint32_t anchor_unix_day = 0;
    uint32_t current_streak_days = 0;
    uint32_t longest_streak_days = 0;
    uint32_t reset_vouchers = 0;
    uint32_t workspace_messages = 0;
    uint32_t source_age_at_receive_ms = 0;
    uint16_t short_remaining_basis_points = 0;
    uint16_t short_window_minutes = 0; // Zero means unavailable.
    uint16_t credit_remaining_tenths = UINT16_MAX; // Requires a same-balance reference.
    uint8_t daily_valid_mask = 0;
    CodexCreditKind credits_kind = CodexCreditKind::Unavailable;
    bool current_streak_valid = false;
    bool longest_streak_valid = false;
    bool reset_vouchers_valid = false;
    bool workspace_messages_valid = false;
    char plan[25]{};
    bool plan_projection_supported : 1 = false; // The current broker returned ACCOUNT2.
    bool plan_icon_valid : 1 = false;
    char plan_label[25]{};
    uint8_t plan_icon[kPlanIconBytes]{}; // Two bytes per row, high bit first.
    char plan_price[25]{}; // Public monthly list price caption; empty when unavailable.

    // unix_day: Calendar label as UTC days since the Unix epoch.
    const uint64_t *tokens_for_unix_day(int64_t unix_day) const
    {
        if (unix_day <= 0 || unix_day > anchor_unix_day) {
            return nullptr;
        }
        const int64_t offset = static_cast<int64_t>(anchor_unix_day) - unix_day;
        if (offset >= static_cast<int64_t>(kDailyBucketCount)) {
            return nullptr;
        }
        const size_t slot = kDailyBucketCount - 1U - static_cast<size_t>(offset);
        return (daily_valid_mask & (1U << slot)) ? &daily_tokens[slot] : nullptr;
    }

    // before_day: Exclusive UTC date cutoff for the latest observed bucket.
    // unix_day: Receives the original date label when a bucket is found.
    const uint64_t *latest_tokens_before(int64_t before_day, int64_t &unix_day) const
    {
        for (size_t offset = 0; offset < kDailyBucketCount; ++offset) {
            const int64_t day = static_cast<int64_t>(anchor_unix_day) - static_cast<int64_t>(offset);
            if (day > 0 && day < before_day) {
                if (const auto *tokens = tokens_for_unix_day(day)) {
                    unix_day = day;
                    return tokens;
                }
            }
        }
        return nullptr;
    }
};
static_assert(sizeof(CodexAccountSnapshot) <= 256,
    "Account reads must remain bounded independently of the full hardware snapshot");

// Live reset-voucher observations stay separate from saved account summaries.
// A zero expiry explicitly means no expiry; absent details never imply no expiry.
struct CodexVoucherSnapshot : ComponentSnapshot {
    static constexpr size_t kMaximumExpiries = 8;
    uint64_t series = 0;
    uint32_t expiries_unix_seconds[kMaximumExpiries]{};
    uint32_t available = 0;
    uint32_t source_age_at_receive_ms = 0;
    uint8_t expiry_count = 0;
    bool available_valid = false;
    bool expiries_valid = false;
};
static_assert(sizeof(CodexVoucherSnapshot) <= 88,
    "Voucher reads must remain a bounded projection outside account and hardware copies");

// Explicit historical projection. Neither saved sample carries a live transport lease.
struct CodexSavedSnapshot {
    CodexWeeklyLimitSnapshot weekly{};
    CodexAccountSnapshot account{};
    int64_t weekly_observed_utc = 0;
    int64_t account_observed_utc = 0;
    esp_err_t storage_error = ESP_OK;
};
static_assert(sizeof(CodexSavedSnapshot) <= 336, "Saved Codex values stay outside full snapshot copies");

// History is memory-only. UTC quarter numbers identify slots, even when no
// delta was observed. The component flags describe the latest source lease.
struct CodexTokenIntervalsSnapshot : ComponentSnapshot {
    static constexpr uint32_t kCapacity = 96;
    uint64_t tokens[kCapacity]{};
    uint32_t valid_mask[kCapacity / 32]{};
    uint32_t anchor_quarter = 0;
    uint32_t first_observed_quarter = 0; // Older slots predate this device's current series.
    uint32_t source_age_at_receive_ms = 0;
    bool initialized = false;

    // quarter: UTC interval start, represented as Unix seconds divided by 900.
    // delta: Receives an observed token count only when the slot is present.
    bool read_token_delta(uint32_t quarter, uint64_t &delta) const
    {
        if (!initialized || quarter > anchor_quarter || anchor_quarter - quarter >= kCapacity) {
            return false;
        }
        const uint32_t slot = quarter % kCapacity;
        if ((valid_mask[slot / 32] & (uint32_t{1} << (slot % 32))) == 0) {
            return false;
        }
        delta = tokens[slot];
        return true;
    }
};
static_assert(sizeof(CodexTokenIntervalsSnapshot) <= 832,
    "The caller retains the fixed 96-slot history outside full snapshot copies");

struct CodexTokenIntervalObservation {
    uint64_t series = 0; // Zero means no current account interval.
    uint64_t tokens = 0;
    uint32_t quarter = 0;
    bool tokens_valid = false;
};

struct CodexInboxSnapshot : ComponentSnapshot, CodexInboxPage {
    char acknowledged_reply[33]{};
};
static_assert(sizeof(CodexInboxSnapshot) <= 704, "Inbox page includes separate bounded event and chat captions");

struct CodexEventSnapshot : ComponentSnapshot, CodexEventPayload {
    CodexEventState state = CodexEventState::None;
    uint64_t revision = 0;
    char request_id[33]{};
    int64_t expires_at_us = 0;
    char selection_request_id[33]{}; // Explicit navigation admission; never an answer.
};
static_assert(sizeof(CodexEventSnapshot) <= 2816, "Event projection includes origin, status and private speech in owner storage");

enum class PcTimeSyncState : uint8_t { Idle, Pending, Applied, Failed };

struct CodexLinkSnapshot : ComponentSnapshot {
    CodexLinkState state = CodexLinkState::Idle;
    PcTimeSyncState pc_time_state = PcTimeSyncState::Idle;
    esp_err_t pc_time_error = ESP_OK;
    uint32_t attempt_id = 0;
    int64_t changed_at_us = 0;
    int64_t deadline_at_us = 0;
    int64_t ready_at_us = 0;
    bool command_pending = false;
    bool pairing_window_active = false;
    bool retained_link_present = false;
    bool pending_pairing_present = false;
    bool pairing_repair_required = false;
    char device_id[13] = {};
    char paired_pc_id[33] = {};
    char peer_ip_address[16] = {};
    CodexActivitySnapshot activity;
    CodexAppPresenceSnapshot app_presence;
    // The displayed code, verifier, salt and link key never enter the snapshot.
};

namespace codex_presence {
// link: Canonical CCP snapshot. READY describes the bridge independently of the app.
// now_us: Current monotonic time in the same clock domain as READY.
inline bool ready_current(const CodexLinkSnapshot &link, int64_t now_us)
{
    return link.data_valid && !link.data_stale && link.state == CodexLinkState::Connected &&
        link.ready_at_us > 0 && now_us >= link.ready_at_us &&
        static_cast<uint64_t>(now_us - link.ready_at_us) < kTransportTtlUs;
}
} // namespace codex_presence

struct RadioSnapshot {
    WifiSnapshot wifi;
    BleSnapshot ble;
    ProvisioningSnapshot provisioning;
    PairingSessionSnapshot pairing;
    CodexLinkSnapshot codex_link;
};

struct CodexTechnicalObservation {
    CodexLinkSnapshot link;
    CodexTechnicalSnapshot technical;
    // Immutable running-image identity, acquired only by the canonical owner.
    char firmware_version[33]{};
};

enum class StorageMountOutcome : uint8_t {
    NotAttempted,
    Mounted,
    CardOrTransportFailed,
    FormatRequired,
    FilesystemFailed,
    FormatFailed,
    InternalFailed,
};

enum class StorageMountStage : uint8_t {
    None,
    Request,
    HostInit,
    SlotInit,
    CardInit,
    CardIdentity,
    DriveAlloc,
    DiskIoRegister,
    VfsRegister,
    FatMount,
    PreFormatUnmount,
    Partition,
    Format,
    PostFormatMount,
    RuntimeStatus,
    RuntimeFilesystem,
    RuntimeUnmount,
};

enum class StorageCleanupStage : uint8_t {
    None,
    FatUnmount,
    VfsUnregister,
    HostDeinit,
};

struct StorageMountReport {
    StorageMountOutcome outcome = StorageMountOutcome::NotAttempted;
    StorageMountStage stage = StorageMountStage::None;
    StorageCleanupStage cleanup_stage = StorageCleanupStage::None;
    esp_err_t error = ESP_ERR_INVALID_STATE;
    esp_err_t cleanup_error = ESP_OK;
    bool initial_fatfs_result_valid = false;
    int32_t initial_fatfs_result = 0;
    bool fatfs_result_valid = false;
    int32_t fatfs_result = 0;
    bool cleanup_fatfs_result_valid = false;
    int32_t cleanup_fatfs_result = 0;
    bool cleanup_complete = true;
    bool poisoned = false;
    bool mounted = false;
    bool card_response_verified = false;
    bool format_required = false;
    bool authorization_consumed = false;
    bool authorization_identity_matched = false;
    bool format_attempted = false;
    bool partition_written = false;
    bool formatted = false;
    uint32_t mount_attempt_count = 0;
    uint64_t capacity_bytes = 0;
    uint64_t filesystem_total_bytes = 0;
    uint64_t free_bytes = 0;
    bool logger_mirror_requested = true;
    bool logger_mirror_enabled = false;
};

struct LoggerCaptureReport {
    esp_err_t query_error = ESP_OK;
    int64_t sampled_at_us = 0;
    uint32_t boot_dropped_lines = 0;
    uint32_t usb_dropped_lines = 0;
    uint32_t format_dropped_lines = 0;
    uint32_t queue_dropped_lines = 0;
    uint32_t truncated_lines = 0;
    uint32_t boot_retained_bytes = 0;
    uint32_t boot_archive_bytes = 0;
    esp_err_t capture_error = ESP_OK;
    int64_t capture_error_at_us = 0;
};

struct LoggerCaptureSnapshot : ComponentSnapshot {
    LoggerCaptureReport observation{};
};

enum class StorageDebugWriteStage : uint8_t {
    NotAttempted,
    Directory,
    Open,
    Write,
    Sync,
    Readback,
    Close,
    Complete,
};

// Debug acquisition belongs to the existing storage owner. Last I/O timestamps
// remain unchanged during suspension; a heartbeat is not a new card sample.
struct StorageDebugReport {
    bool enabled = false;
    bool mounted = false;
    bool power_suspended = false;
    bool performance_suspended = false;
    bool terminal_failure = false;
    bool waiting_for_format = false;
    bool resume_pending = false;
    bool logger_enabled = false;
    bool probe_allowed = false;
    uint32_t mount_attempt_count = 0;
    esp_err_t mount_error = ESP_ERR_INVALID_STATE;
    esp_err_t cleanup_error = ESP_OK;
    int64_t heartbeat_at_us = 0;
    esp_err_t previous_publication_error = ESP_OK;
    bool status_attempted = false;
    uint32_t status_mount_attempt_count = 0;
    esp_err_t status_error = ESP_ERR_INVALID_STATE;
    int64_t status_sampled_at_us = 0;
    bool write_attempted = false;
    bool write_blocked = false;
    StorageDebugWriteStage write_stage = StorageDebugWriteStage::NotAttempted;
    esp_err_t write_error = ESP_ERR_INVALID_STATE;
    int write_errno = 0;
    uint32_t write_sequence = 0;
    uint32_t write_mount_attempt_count = 0;
    uint32_t requested_bytes = 0;
    uint32_t written_bytes = 0;
    uint32_t read_bytes = 0;
    int close_errno = 0;
    int64_t write_started_at_us = 0;
    int64_t write_completed_at_us = 0;
    int64_t write_verified_at_us = 0;
};

struct StorageSnapshot : ComponentSnapshot {
    ComponentSnapshot logger_mirror;
    LoggerCaptureSnapshot logger_capture;
    StorageDebugReport debug;
    StorageMountOutcome mount_outcome = StorageMountOutcome::NotAttempted;
    StorageMountStage mount_stage = StorageMountStage::None;
    StorageCleanupStage cleanup_stage = StorageCleanupStage::None;
    esp_err_t cleanup_error = ESP_OK;
    bool initial_fatfs_result_valid = false;
    int32_t initial_fatfs_result = 0;
    bool fatfs_result_valid = false;
    int32_t fatfs_result = 0;
    bool cleanup_fatfs_result_valid = false;
    int32_t cleanup_fatfs_result = 0;
    bool cleanup_complete = true;
    bool poisoned = false;
    bool mounted = false;
    bool card_response_verified = false;
    bool format_required = false;
    bool authorization_consumed = false;
    bool authorization_identity_matched = false;
    bool format_attempted = false;
    bool partition_written = false;
    bool formatted = false;
    uint32_t mount_attempt_count = 0;
    uint64_t capacity_bytes = 0;
    uint64_t filesystem_total_bytes = 0;
    uint64_t free_bytes = 0;
    bool logger_mirror_requested = true;
    bool logger_mirror_enabled = false;
    int logger_mirror_errno = 0;
    int64_t logger_mirror_changed_at_us = 0;
    uint32_t logger_mirror_failure_count = 0;
};

struct OrientationSnapshot : ComponentSnapshot {
    bool auto_rotation_enabled = false;
    bool gravity_valid = false;
    bool rotation_pending = false;
    uint16_t physical_orientation_degrees = 0;
    uint16_t rendering_rotation_degrees = 0;
    uint32_t change_sequence = 0;
    int64_t sampled_at_us = 0;
    int64_t changed_at_us = 0;
};

struct DisplayFrameSnapshot {
    bool measured = false;
    bool deadline_expired = false; // The BSP observed this frame's own rendering deadline.
    uint32_t completed_frames = 0;
    uint32_t failed_frames = 0;
    uint32_t last_lock_wait_us = 0;
    uint32_t last_duration_us = 0;
    uint32_t last_rectangle_count = 0;
    uint32_t last_conversion_us = 0;
    uint32_t last_submission_us = 0;
    uint32_t last_completion_wait_us = 0;
    uint16_t last_buffer_count = 0;
    uint16_t last_transfer_rows = 0;
    esp_err_t last_completion_error = ESP_ERR_INVALID_STATE;
    uint32_t retained_dma_bytes = 0;
    uint32_t retained_consumer_bytes = 0;
    esp_err_t retained_consumer_error = ESP_OK;
    bool reset_required = false;
    esp_err_t last_error = ESP_ERR_INVALID_STATE;
    int64_t completed_at_us = 0;
};

struct UiHardwareSnapshot {
    ComponentSnapshot display;
    DisplayFrameSnapshot rendering;
    ComponentSnapshot touch;
    ComponentSnapshot brightness;
    ComponentSnapshot display_power_mode;
    uint32_t touch_activity_sequence = 0;
    int64_t touch_last_activity_at_us = 0;
    uint32_t brightness_percent = 100;
    uint32_t configured_brightness_percent = 100;
    enum class DisplayPowerMode : uint8_t {
        Unknown,
        Active,
        Dimmed,
        DisplayOff,
    } display_power_mode_state = DisplayPowerMode::Unknown;
    OrientationSnapshot orientation;
};

struct SensorFusionSnapshot : ComponentSnapshot {
    bool gravity_dominant = false;
    bool stationary = false;
    float acceleration_magnitude_mps2 = 0.0F;
    float angular_speed_dps = 0.0F;
};

struct DistanceGeometrySnapshot {
    ComponentSnapshot imu;
    ComponentSnapshot sensor_fusion;
    float acceleration_mps2[3] = {};
    bool imu_calibrated = false;
    bool gravity_dominant = false;
    bool stationary = false;
};

constexpr std::size_t kTofSensorCount = 2;
constexpr uint16_t kDistanceMinimumSampleCount = 20;
constexpr uint16_t kDistanceMaximumSampleCount = 500;
constexpr uint16_t kDistanceMinimumReferenceMm = 500;
constexpr uint16_t kDistanceMaximumReferenceMm = 1500;

enum class DistanceCalibrationState : uint8_t {
    Required,
    Ready,
    Running,
    Succeeded,
    Failed,
};

struct TofSensorSnapshot : ComponentSnapshot {
    uint16_t raw_distance_mm = 0;
    uint16_t filtered_distance_mm = 0;
    uint16_t window_sample_count = 0;
    uint16_t inlier_count = 0;
    uint16_t median_absolute_deviation_mm = 0;
    int32_t calibration_offset_mm = 0;
    uint32_t frame_sequence = 0;
    uint32_t crc_error_count = 0;
    uint32_t protocol_error_count = 0;
    uint32_t timeout_count = 0;
    uint32_t uart_error_count = 0;
};

struct DistanceSettingsSnapshot : ComponentSnapshot {
    uint16_t sample_count = kDistanceMaximumSampleCount;
    uint16_t reference_distance_mm = 1000;
    uint32_t sample_interval_ms = 250;
};

struct DistanceCalibrationSnapshot : ComponentSnapshot {
    DistanceCalibrationState state = DistanceCalibrationState::Required;
    bool record_valid = false;
    uint16_t requested_samples = 0;
    uint16_t accepted_samples[kTofSensorCount] = {};
    uint16_t rejected_samples[kTofSensorCount] = {};
    uint16_t reference_distance_mm = 0;
    uint8_t progress_percent = 0;
    int32_t offsets_mm[kTofSensorCount] = {};
    int8_t z_axis_sign = 0;
    int64_t started_at_us = 0;
    int64_t completed_at_us = 0;
};

struct DistanceSnapshot : ComponentSnapshot {
    TofSensorSnapshot sensors[kTofSensorCount];
    DistanceSettingsSnapshot settings;
    DistanceCalibrationSnapshot calibration;
    uint16_t slant_distance_mm = 0;
    uint16_t vertical_distance_mm = 0;
    uint16_t sensor_spread_mm = 0;
    uint16_t samples_used = 0;
    float tilt_degrees = 0.0F;
    uint8_t confidence_percent = 0;
    bool tilt_compensated = false;
    bool acquisition_timing_valid = false;
    uint32_t tof_pair_skew_us = 0;
    uint32_t geometry_skew_us = 0;
    uint32_t rejected_pair_count = 0;
    uint32_t timing_rejection_count = 0;
    uint32_t consecutive_transport_failure_count = 0;
    uint32_t recovery_attempt_count = 0;
    uint32_t current_backoff_ms = 0;
    bool worker_stack_high_water_valid = false;
    uint32_t worker_stack_min_free_bytes = 0;
};

struct DiagnosticsSettingsSnapshot {
    ComponentSnapshot sample_period;
    ComponentSnapshot imu_smoothing;
    ComponentSnapshot monitor;
    ComponentSnapshot full_snapshot_period;
    ComponentSnapshot full_snapshot_monitor;
    uint32_t sample_period_ms = 300;
    uint32_t imu_smoothing_percent = 70;
    uint32_t full_snapshot_period_ms = 1000;
    bool monitor_active = false;
    bool imu_monitor_active = false;
    bool microphone_monitor_active = false;
    bool microphone_spectrum_monitor_active = false;
    bool full_snapshot_monitor_active = false;
};

struct InputSnapshot {
    ComponentSnapshot io_expander;
    ComponentSnapshot boot_button;
    ComponentSnapshot power_button;
    bool boot_pressed = false;
    bool power_pressed = false;
    bool power_pressed_valid = false;
    int64_t power_pressed_at_us = 0;
    uint32_t boot_press_count = 0;
    uint32_t boot_long_press_count = 0;
    uint32_t power_short_press_count = 0;
    uint32_t power_long_press_count = 0;
    uint32_t wakeup_cause = 0;
};

enum class DeviceOperatingState : uint8_t {
    Active,
    EnteringStandby,
    Standby,
    Waking,
};

enum class DeviceStateReason : uint8_t {
    Startup,
    BootButton,
    PowerButton,
    Touch,
    ImuMotion,
    WakeWord,
    Inactivity,
    CodexNotification,
    CodexOffline,
};

// A local reset request stays pending until reboot or a terminal failure.
struct FactoryResetObservation {
    uint32_t request_id = 0;
    esp_err_t error = ESP_OK;
    bool pending = false;
};

struct PowerManagementSnapshot : ComponentSnapshot {
    DeviceOperatingState state = DeviceOperatingState::Active;
    DeviceStateReason reason = DeviceStateReason::Startup;
    bool audio_suspended = false;
    bool fullscreen_active = false;
    bool command_arc_visible = true;
    bool status_arc_visible = true;
    UiHardwareSnapshot::DisplayPowerMode display_idle_stage =
        UiHardwareSnapshot::DisplayPowerMode::Active;
    uint32_t command_arc_timeout_seconds =
        power_policy::kDefaultCommandArcTimeoutSeconds;
    uint32_t status_arc_timeout_seconds =
        power_policy::kDefaultStatusArcTimeoutSeconds;
    uint32_t display_dim_timeout_seconds =
        power_policy::kDefaultDisplayDimTimeoutSeconds;
    uint32_t screen_sleep_delay_seconds =
        power_policy::kDefaultScreenSleepDelaySeconds;
    uint32_t screen_idle_timeout_seconds =
        power_policy::kDefaultScreenIdleTimeoutSeconds;
    uint32_t transition_sequence = 0;
    int64_t last_activity_at_us = 0;
    int64_t changed_at_us = 0;
    FactoryResetObservation factory_reset{};
};

struct MemorySnapshot : ComponentSnapshot {
    uint32_t flash_capacity_bytes = 0;
    uint32_t app_partition_bytes = 0;
    uint32_t firmware_image_bytes = 0;
    uint32_t heap_total_bytes = 0;
    uint32_t heap_free_bytes = 0;
    uint32_t heap_minimum_free_bytes = 0;
    uint32_t internal_heap_total_bytes = 0;
    uint32_t internal_free_bytes = 0;
    uint32_t internal_largest_block_bytes = 0;
    uint32_t internal_minimum_free_bytes = 0;
    uint32_t internal_allocated_blocks = 0;
    uint32_t internal_free_blocks = 0;
    uint32_t internal_total_blocks = 0;
    bool internal_memory_pressure = false;
    uint32_t psram_capacity_bytes = 0;
    uint32_t psram_heap_total_bytes = 0;
    uint32_t psram_free_bytes = 0;
    uint32_t psram_used_bytes = 0;
    uint32_t psram_largest_block_bytes = 0;
    uint32_t psram_minimum_free_bytes = 0;
    uint32_t psram_allocated_blocks = 0;
    uint32_t psram_free_blocks = 0;
    uint32_t psram_total_blocks = 0;
    bool allocation_failure_monitor_active = false;
    uint32_t allocation_failure_count = 0;
    uint32_t largest_failed_allocation_bytes = 0;
    uint32_t failed_allocation_caps_seen_mask = 0;
};

struct CoreSnapshot {
    bool available = false;
    bool utilization_available = false;
    uint8_t utilization_percent = 0;
    char current_task[24] = "unavailable";
    // ESP-IDF reports the minimum remaining task stack in bytes.
    uint32_t stack_high_water_bytes = 0;
    uint32_t priority = 0;
};

struct ProcessorSnapshot : ComponentSnapshot {
    uint8_t core_count = 0;
    uint8_t sampling_core = 0;
    CoreSnapshot cores[2];
};

// Derived from acquired touch coordinates and the displayed character geometry.
struct CharacterInteractionSnapshot : ComponentSnapshot {
    enum class Kind : uint8_t { None, EyeLeftTap, EyeRightTap };
    Kind kind = Kind::None;
};

// Acquired body gesture in logical display coordinates, not an IMU-frame vector.
struct CharacterTouchSnapshot : ComponentSnapshot {
    bool pressed = false;
    uint16_t origin_x = 0;
    uint16_t origin_y = 0;
    uint16_t x = 0;
    uint16_t y = 0;
    uint16_t rendering_rotation_degrees = 0;
    int64_t gesture_started_at_us = 0;
};

// Outcome of an optional, explicitly requested preference write, not sensor data.
struct CharacterLookSaveSnapshot {
    enum class State : uint8_t { NoAttempt, Saving, Saved, Failed };
    State state = State::NoAttempt;
    uint32_t request_id = 0;
    char requested_id[64]{};
    esp_err_t error = ESP_OK;
    int64_t started_at_us = 0;
    int64_t completed_at_us = 0;
};

// A settings profile is independent of master sounds and motion preferences.
struct CodyUserNameSnapshot : ComponentSnapshot {
    char name[25]{};
    uint32_t revision = 0;
};

// Settings owner publishes readback-confirmed values; consumers never read NVS.

enum class CodyCounterPin : uint8_t { None = 0, WeeklyReset = 1, Context = 2, Model = 3 };

inline constexpr uint8_t kStandaloneDeskMode = 1U;
inline constexpr uint8_t kStandaloneBatteryDim = 2U;
inline constexpr uint8_t kStandalonePowerValid = 128U;

// Each bank is one verified NVS word. A broken filter record cannot disable other banks.
struct CodyAudioMixSnapshot {
    static constexpr unsigned kBankSize = 4;
    static constexpr unsigned kBanks = 4;
    uint8_t values[kBankSize * kBanks]{};
    esp_err_t errors[kBanks]{ESP_ERR_INVALID_STATE, ESP_ERR_INVALID_STATE, ESP_ERR_INVALID_STATE, ESP_ERR_INVALID_STATE};
};

struct CodyPreferencesSnapshot : ComponentSnapshot {
    bool shake_to_wake = false;
    bool sounds_enabled = false;
    bool screensaver_enabled = false;
    bool screensaver_valid = false;
    esp_err_t screensaver_error = ESP_ERR_INVALID_STATE;
    bool screensaver_clock_enabled = false;
    bool screensaver_clock_valid = false;
    uint16_t screensaver_delay_seconds = 0;
    esp_err_t screensaver_clock_error = ESP_ERR_INVALID_STATE;
    bool screensaver_delay_valid = false;
    bool counter_mode_enabled = false;
    bool counter_mode_valid = false;
    CodyCounterPin counter_pin = CodyCounterPin::None;
    esp_err_t screensaver_delay_error = ESP_ERR_INVALID_STATE;
    esp_err_t counter_mode_error = ESP_ERR_INVALID_STATE;
    esp_err_t counter_pin_error = ESP_ERR_INVALID_STATE;
    bool weekly_alarm_enabled = false;
    // Keep this group in one byte to preserve the display worker's 256-byte snapshot budget.
    bool weekly_alarm_valid : 1 = false;
    bool clock_mode_enabled : 1 = false;
    bool side_buttons_enabled : 1 = false;
    bool side_buttons_valid : 1 = false;
    uint8_t standalone_power = 0;
    esp_err_t weekly_alarm_error = ESP_ERR_INVALID_STATE;
    // Both perimeter switches share one aligned group with their independent errors.
    bool assistant_quota_ring_enabled = false;
    bool assistant_quota_ring_valid = false;
    bool battery_ring_enabled = false;
    bool battery_ring_valid = false;
    esp_err_t assistant_quota_ring_error = ESP_ERR_INVALID_STATE;
    esp_err_t battery_ring_error = ESP_ERR_INVALID_STATE;
    // Keep flags together so the display can copy the observation within its stack budget.
    bool auto_time_enabled = false;
    bool auto_time_valid = false;
    // Audio values are the codec's confirmed settings.
    uint8_t playback_volume_percent = 0;
    bool playback_volume_valid = false;
    esp_err_t auto_time_error = ESP_ERR_INVALID_STATE;
    esp_err_t playback_volume_error = ESP_ERR_INVALID_STATE;
    uint8_t microphone_gain_db = 0;
    bool microphone_gain_valid = false;
    bool synth_voice_enabled = false;
    bool synth_voice_valid = false;
    esp_err_t microphone_gain_error = ESP_ERR_INVALID_STATE;
    esp_err_t synth_voice_error = ESP_ERR_NOT_SUPPORTED;
    bool dictation_enabled = false;
    bool dictation_valid = false;
    bool sofia_enabled = false;
    bool sofia_valid = false;
    esp_err_t dictation_error = ESP_ERR_INVALID_STATE;
    esp_err_t sofia_error = ESP_ERR_INVALID_STATE;
    CodyUserNameSnapshot user_name;
};

struct CodyOptionsObservation {
    CodyPreferencesSnapshot preferences;
    OrientationSnapshot orientation;
    uint32_t brightness_percent = 0;
    bool brightness_valid = false;
};

// Independent readback-confirmed idle display policy; no full options copy is required.
struct CodyIdleObservation {
    uint16_t delay_seconds = 0;
    bool show_muse = false;
    bool valid = false;
    esp_err_t last_error = ESP_ERR_INVALID_STATE;
};
static_assert(sizeof(CodyIdleObservation) <= 8, "Idle policy must remain a compact projection");

struct CodyEventVisualObservation {
    bool enabled = false;
    bool valid = false;
    esp_err_t last_error = ESP_ERR_INVALID_STATE;
};
static_assert(sizeof(CodyEventVisualObservation) <= 8, "Event visual policy must remain compact");

struct CodyParallaxObservation {
    uint8_t level = 0;
    bool valid = false;
    esp_err_t last_error = ESP_ERR_INVALID_STATE;
};
static_assert(sizeof(CodyParallaxObservation) <= 8, "Parallax policy must remain compact");

struct CodyCharacterThemeObservation {
    uint8_t theme = 0;
    bool valid = false;
    esp_err_t last_error = ESP_ERR_INVALID_STATE;
};
static_assert(sizeof(CodyCharacterThemeObservation) <= 8, "Character theme must remain compact");

struct DeviceSnapshot {
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    CodyAudioMixSnapshot cody_audio_mix{};
#endif
    CodyIdleObservation cody_idle{};
    CodyEventVisualObservation cody_event_visual{};
    CodyParallaxObservation cody_parallax{};
    CodyCharacterThemeObservation cody_character_theme{};
    BatteryEnduranceSnapshot battery_endurance;
    ActivitySnapshot activity;
    CodexEventSnapshot codex_event;
    CodexInboxSnapshot codex_inbox;
    CodexTechnicalSnapshot codex_technical;
    uint32_t sequence = 0;
    int64_t last_update_attempt_at_us = 0;
    bool last_update_complete = false;
    esp_err_t last_update_error = ESP_ERR_INVALID_STATE;
    char reason[32] = "not-refreshed";
    BatterySnapshot battery;
    ImuSnapshot imu;
    SensorFusionSnapshot sensor_fusion;
    DistanceSnapshot distance;
    RtcSnapshot rtc;
    ClockSnapshot clock;
    RtcDriftSnapshot rtc_drift;
    GpsSnapshot gps;
    AudioSnapshot audio;
    VoiceSnapshot voice;
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
    SpeechSnapshot speech;
#endif
    CharacterInteractionSnapshot character_interaction;
    CharacterTouchSnapshot character_touch;
    CharacterLookSaveSnapshot character_look_save;
    CodyPreferencesSnapshot cody_preferences;
    RadioSnapshot radios;
    StorageSnapshot storage;
    DiagnosticsSettingsSnapshot diagnostics;
    UiHardwareSnapshot ui;
    InputSnapshot input;
    PowerManagementSnapshot power;
    MemorySnapshot memory;
    ProcessorSnapshot processor;
};

#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
struct SpeechObservation {
    ClockSnapshot clock;
    StorageSnapshot storage;
    SpeechSnapshot speech;
    DeviceOperatingState operating_state = DeviceOperatingState::Active;
};
#endif

struct TouchActivityObservation {
    uint32_t sequence = 0;
    int64_t last_activity_at_us = 0;
};

// A coherent view of the same canonical snapshot, not a second sensor cache.
// Small consumers avoid copying audio spectra and storage inventories on their stack.
struct ConnectivityObservation {
    RadioSnapshot radios;
    DeviceOperatingState operating_state = DeviceOperatingState::Active;
};

struct PairingObservation {
    ProvisioningSnapshot provisioning;
    DeviceOperatingState operating_state = DeviceOperatingState::Active;
    bool wifi_online = false;
};
static_assert(sizeof(PairingObservation) <= 96, "Pairing shares its stack with BLE controller startup");

// Scalar link/setup state only: PC absence must not copy chat text onto the power stack.
struct CodexStandbyObservation {
    ComponentSnapshot link;
    CodexLinkState link_state = CodexLinkState::Idle;
    PairingSessionState pairing_state = PairingSessionState::Idle;
    bool link_command_pending = false;
    bool pairing_command_pending = false;
    bool pairing_window_active = false;
    bool pending_pairing_present = false;
    bool retained_link_present = false;
    bool pairing_repair_required = false;
    bool wifi_started = false;
    bool usb_power_known = false;
    bool usb_power_present = false;
};
static_assert(sizeof(CodexStandbyObservation) <= 64,
    "Standby PC policy must remain a scalar projection on the internal power stack");

// Only the canonical inputs consumed by the internal-stack power worker.
// Unrelated audio, storage and CCP growth must not enlarge its wake call chain.
struct PowerControlObservation {
    WifiSnapshot wifi;
    BleSnapshot ble;
    InputSnapshot input;
    ImuSnapshot imu;
    VoiceSnapshot voice;
    uint8_t standalone_power = 0;
};

// Read again after wake: the earlier control sample predates panel restoration.
struct DisplayPolicyObservation {
    ComponentSnapshot brightness;
    ComponentSnapshot display_power_mode;
    uint32_t brightness_percent = 100;
    uint32_t configured_brightness_percent = 100;
    UiHardwareSnapshot::DisplayPowerMode display_power_mode_state =
        UiHardwareSnapshot::DisplayPowerMode::Unknown;
};

// A bounded hardware-only view of the existing acquisition owner's snapshot.
// Each measurement retains its own validity, error and acquisition timestamps.
struct HardwareStatus {
    BatterySnapshot battery;
    ClockSnapshot clock;
    WifiSnapshot wifi;
    BleSnapshot ble;
};

// Legacy CCP application presence is separate from hardware and domain sources.
// It cannot establish the presence of another assistant provider.
struct CodexPresenceStatus {
    ComponentSnapshot codex_link;
    CodexLinkState codex_link_state = CodexLinkState::Idle;
    bool codex_app_open = false;
    PcTimeSyncState pc_time_state = PcTimeSyncState::Idle;
    esp_err_t pc_time_error = ESP_OK;
};

// Compatibility projection for consumers not yet migrated to separate reads.
struct DeviceStatusObservation : HardwareStatus, CodexPresenceStatus {};

// One coherent projection for the native diagnostics HUD, without spectra or routes.
struct DiagnosticsObservation {
    WifiSnapshot wifi;
    MemorySnapshot memory;
    ProcessorSnapshot processor;
    StorageSnapshot storage;
};

// Only fields serialized by BLE telemetry; unrelated snapshot growth stays off
// NimBLE's stack. Component status retains the original acquisition timestamps.
struct BleTelemetryObservation {
    uint32_t sequence = 0;
    ComponentSnapshot battery;
    ComponentSnapshot gps;
    ComponentSnapshot imu;
    ComponentSnapshot storage;
    ComponentSnapshot wifi;
    ComponentSnapshot memory;
    int battery_level_percent = -1;
    bool battery_level_percent_valid = false;
    bool usb_present = false;
    bool gps_has_fix = false;
    uint8_t gps_satellites = 0;
    bool imu_calibrated = false;
    bool storage_card_response_verified = false;
    char wifi_ssid[33]{};
    char wifi_ip_address[16]{};
    uint32_t heap_free_bytes = 0;
    uint32_t psram_free_bytes = 0;
};
static_assert(sizeof(BleTelemetryObservation) <= 320,
    "BLE telemetry must remain a bounded projection for the NimBLE stack");

struct MotionPowerObservation {
    bool storage_available = false;
    BatterySnapshot battery;
    ImuSnapshot imu;
    ClockSnapshot clock;
    uint16_t rendering_rotation_degrees = 0;
    AudioSnapshot audio;
    VoiceSnapshot voice;
    int64_t touch_last_activity_at_us = 0;
    CharacterInteractionSnapshot character_interaction;
    CharacterTouchSnapshot character_touch;
};

/**
 * Canonical point-in-time hardware state.
 *
 * Drivers are sampled only through refresh(). Manual requests and the periodic
 * Full Snapshot worker share that serialized input boundary, while lightweight
 * diagnostic publication remains separate.
 */
class DeviceSnapshotService final {
public:
    static DeviceSnapshotService &instance();

    esp_err_t initialize();
    /**
     * Refresh all full-snapshot components.
     *
     * The periodic worker may provide a non-zero diagnostic reuse window. A
     * committed IMU or microphone sample can then be consumed once without
     * changing the time at which that hardware measurement was taken.
     */
    esp_err_t refresh(
        const char *reason = "manual",
        uint32_t diagnostic_reuse_limit_ms = 0
    );
    [[nodiscard]]
    TouchActivityObservation touchActivityObservation() const noexcept;

    // observation: Original canonical touch service health, without the full hardware snapshot.
    // Exception: Returns the original snapshot mutex error without changing the destination.
    esp_err_t readTouchHealthObservation(ComponentSnapshot &observation) const;
    DeviceSnapshot snapshot() const;
    // destination: Caller-owned full buffer; usable only when this read returns ESP_OK.
    // Exception: Returns the original canonical lock/release error without reading hardware.
    esp_err_t readSnapshot(DeviceSnapshot &destination) const;
    // status: Bounded hardware-only projection from the existing canonical owner.
    // Exception: Returns the original lock/release error without changing status.
    esp_err_t readHardwareStatus(HardwareStatus &status) const;
    // status: Legacy CCP presence without battery, clock or radio observations.
    // Exception: Returns the original snapshot lock/release error without replacing status.
    esp_err_t readCodexPresenceStatus(CodexPresenceStatus &status) const;
    // destination: Small caller-owned projection, no full snapshot on its stack.
    // Exception: Returns the original canonical snapshot lock error.
    esp_err_t readActivity(ActivitySnapshot &destination) const;
    // destination: Bounded canonical record projection with original persistence status.
    // Exception: Returns the real canonical lock or release error.
    esp_err_t readBatteryEndurance(BatteryEnduranceSnapshot &destination) const;
    // destination: Aged canonical PMU measurement, never a consumer-side I2C read.
    // Exception: Returns the real canonical lock or release error.
    esp_err_t readBatteryObservation(BatterySnapshot &destination) const;
    // No parameters: asks the canonical PMU owner for one serialized endurance checkpoint.
    // Exception: Returns original acquisition, publication or ownership errors.
    esp_err_t refreshBatteryForEndurance();
    // report: Recorder-owned persisted values and actual optional-operation error.
    // Exception: Returns original canonical publication error.
    esp_err_t reportBatteryEndurance(const BatteryEnduranceSnapshot &report);
#if CONFIG_LUNASHELL_BUILD_ENABLE_TTS
    // observation: Coherent speech policy and card availability; never samples hardware.
    // Exception: Returns the original canonical lock or release error.
    esp_err_t readSpeechObservation(SpeechObservation &observation) const;
    // speech: Actual service state, identity, timestamps and original error causes.
    // Exception: Canonical publication failure follows the platform fatal invariant.
    esp_err_t reportSpeech(const SpeechSnapshot &speech);
#endif
    // observation: Canonical radio/session state and power state under one lock.
    esp_err_t readConnectivityObservation(ConnectivityObservation &observation) const;
    // observation: Canonical bounded Wi-Fi scan, copied without a hardware read.
    esp_err_t readWifiScanObservation(WifiScanSnapshot &observation) const;
    // scan: Owner's measured scan state and networks; older revisions are ignored.
    esp_err_t reportWifiScan(const WifiScanSnapshot &scan);
    // observation: Provisioning and verified Wi-Fi state for the pairing worker.
    // Exception: Returns the original snapshot lock or release error.
    esp_err_t readPairingObservation(PairingObservation &observation) const;
    // observation: Bounded canonical link/setup state; never reads radios or sensors.
    // Exception: Returns the original snapshot lock/release error.
    esp_err_t readCodexStandbyObservation(CodexStandbyObservation &observation) const;
    // observation: Coherent, bounded options projection; assigned only after a successful read.
    // Exception: Returns the original snapshot lock/release error.
    esp_err_t readCodyOptionsObservation(CodyOptionsObservation &observation) const;
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    // mix: Compact per-source settings, never read with the perimeter projection.
    // Exception: Preserves lock or release errors.
    esp_err_t readCodyAudioMix(CodyAudioMixSnapshot &mix) const;
    // mix: Verified settings and independent bank errors from the settings worker.
    // Exception: Returns the original publication error.
    esp_err_t reportCodyAudioMix(const CodyAudioMixSnapshot &mix);
#endif
    // observation: Receives the separately published idle policy under the snapshot lock.
    // Exception: Returns the original synchronization error.
    esp_err_t readCodyIdleObservation(CodyIdleObservation &observation) const;
    // observation: Settings-owner policy with independent validity and original error.
    // Exception: Returns the original snapshot publication error.
    esp_err_t reportCodyIdleObservation(const CodyIdleObservation &observation);
    // observation: Receives the event-visual policy from the snapshot owner.
    // Exception: Returns the original snapshot synchronization error.
    esp_err_t readCodyEventVisualObservation(CodyEventVisualObservation &observation) const;
    // observation: Readback-confirmed event-visual policy or its original error.
    // Exception: Returns the original snapshot publication error.
    esp_err_t reportCodyEventVisualObservation(const CodyEventVisualObservation &observation);
    // observation: Receives the separately published parallax setting.
    // Exception: Returns the original snapshot synchronization error.
    esp_err_t readCodyParallaxObservation(CodyParallaxObservation &observation) const;
    // observation: Readback-confirmed parallax level or its original error.
    // Exception: Returns the original snapshot publication error.
    esp_err_t reportCodyParallaxObservation(const CodyParallaxObservation &observation);
    // observation: Receives the canonical character-theme preference.
    // Exception: Returns the original synchronization error.
    esp_err_t readCodyCharacterThemeObservation(CodyCharacterThemeObservation &observation) const;
    // observation: Readback-confirmed theme or its original settings error.
    // Exception: Returns the original snapshot publication error.
    esp_err_t reportCodyCharacterThemeObservation(const CodyCharacterThemeObservation &observation);
    // observation: Bounded canonical interaction; no radio, sensor or transcript reads.
    // Exception: Returns the original canonical snapshot lock/read failure.
    esp_err_t readCodexEventObservation(CodexEventSnapshot &observation) const;
    // observation: Caller-owned Events page; its age derives from the authenticated receive time.
    // Exception: Returns the original snapshot synchronization error.
    esp_err_t readCodexInboxObservation(CodexInboxSnapshot &observation) const;
    // request: Selection, page cursor or summary for the authenticated vNext domain.
    // result: Caller-owned bounded projection. Use its query status to interpret the page.
    // Exception: Returns original link/owner availability errors. No I/O or snapshot lock nesting.
    esp_err_t readCodexDomainObservation(const CODY::Domain::StateQuery &request,
                                         CODY::Domain::StateQueryResult &result) const;
    // status: Caller-owned metadata of the current committed CCP assistant source.
    // Exception: Returns the original owner error without changing status.
    esp_err_t readCodexAssistantStatus(CODY::Domain::AssistantStatus &status) const;
    // catalog: Caller-owned status/error for each independently registered assistant owner.
    // Exception: Returns the first source error while retaining all partial observations.
    esp_err_t readAssistantStatuses(AssistantCatalog &catalog) const;
    // status: Caller-owned counts, generation and link/recovery state.
    // Exception: Returns the original owner error, including an unavailable profile.
    esp_err_t readCodexDomainStatus(CodexDomainStatus &status) const;

    // chat: Explicit local bookmark, or a zero ID to clear the retained selection.
    esp_err_t saveCodexSelection(const CODY::Domain::ChatId &chat);

    // chat: Verified persisted hint. Revalidate against the exact current Chat query.
    esp_err_t readCodexSelection(CODY::Domain::ChatId &chat) const;

    // result: Bounded historical evidence, never an active question or send admission.
    esp_err_t readCodexRecovery(CodexRecoveryObservation &result) const;

    // observation: Persistent caller-owned link/telemetry projection, copied under one lock.
    // Exception: Returns original lock/release errors; do not consume output on failure.
    esp_err_t readCodexTechnicalObservation(CodexTechnicalObservation &observation) const;

    // technical: Authenticated owner-produced projection; no prompts or transcript content.
    // Exception: Returns the original canonical publication error.
    esp_err_t reportCodexTechnical(const CodexTechnicalSnapshot &technical);

    // status: Bounded published OpenRouter catalog state; no catalog copy on the stack.
    // Exception: Reports owner initialization or synchronization failure.
    esp_err_t readOpenRouterCatalogStatus(OpenRouterCatalogStatus &status) const;
    // generation: Previously observed generation, or zero to read the current one.
    // offset, output, capacity: Caller-owned page of at most kOpenRouterCatalogPageMax entries;
    // written is the copied count. Values are OpenRouter base quotes in USD per token.
    // Exception: A changed generation is rejected so pages cannot silently mix versions.
    esp_err_t readOpenRouterCatalogPage(uint32_t generation, size_t offset,
        OpenRouterModelQuote *output, size_t capacity, size_t &written) const;
    // limit: Current authenticated allowance, aged against source and LAN freshness.
    // Exception: Returns the original canonical lock or release error.
    esp_err_t readCodexWeeklyLimit(CodexWeeklyLimitSnapshot &limit) const;
    // limit: Authenticated owner projection, including unavailable source results.
    // Exception: Returns the original canonical publication error.
    esp_err_t reportCodexWeeklyLimit(const CodexWeeklyLimitSnapshot &limit);
    // limit: Weekly limit from the authenticated Standalone HTTPS response.
    // account: Same-response account data, including unavailable credit balances.
    // Exception: Returns the original publication error.
    esp_err_t reportDirectCodexMeter(const CodexWeeklyLimitSnapshot &limit, const CodexAccountSnapshot &account);
    // account: Current authenticated App Server projection, with missing fields explicit.
    // Exception: Returns the original canonical lock or release error.
    esp_err_t readCodexAccount(CodexAccountSnapshot &account) const;
    // vouchers: Live voucher projection with independent count and expiry availability.
    // Exception: Returns the original canonical lock or release error.
    esp_err_t readCodexVouchers(CodexVoucherSnapshot &vouchers) const;
    // vouchers: Authenticated self-contained account generation and source observation.
    // Exception: Returns the original canonical publication error.
    esp_err_t reportCodexVouchers(const CodexVoucherSnapshot &vouchers);

    // saved: Receives only historical data admitted for the retained PC pairing.
    // Exception: Returns the original snapshot lock or release error.
    esp_err_t readCodexSaved(CodexSavedSnapshot &saved) const;
    // history: Persistent caller-owned history; unavailable bins have unset mask bits.
    // Exception: Returns the original lock or release error; output is unusable on failure.
    esp_err_t readCodexTokenIntervals(CodexTokenIntervalsSnapshot &history) const;
    // account: Authenticated owner projection, including unavailable source results.
    // interval: Completed UTC quarter, missing measurement or absent account series.
    // Exception: Returns the original publication or interval ordering error.
    esp_err_t reportCodexAccount(const CodexAccountSnapshot &account,
                                const CodexTokenIntervalObservation &interval);
    // event: Authenticated controller state, including real delivery and expiry outcomes.
    // Exception: Returns the original publication failure and logs its cause.
    esp_err_t reportCodexEvent(const CodexEventSnapshot &event);
    // inbox: Network-owned authenticated page borrowed only for this publication.
    // Exception: Returns the original canonical publication error.
    esp_err_t reportCodexInbox(const CodexInboxSnapshot &inbox);

    // preferences: Actual settings-owner outcome, including failed reads and writes.
    // Exception: Returns the original publication error.
    esp_err_t reportCodyPreferences(const CodyPreferencesSnapshot &preferences);
    // observation: Coherent radio, button, motion and voice inputs, with original timestamps.
    // Exception: Returns the original lock/release error without changing the destination.
    esp_err_t readPowerControlObservation(PowerControlObservation &observation) const;
    // power: Bounded canonical state and transition identity; no hardware access.
    // Exception: Returns the original lock/release error without changing the destination.
    esp_err_t readPowerState(PowerManagementSnapshot &power) const;
    // observation: Current applied panel policy from the canonical owner, without hardware I/O.
    // Exception: Returns the original lock/release error without changing the destination.
    esp_err_t readDisplayPolicyObservation(DisplayPolicyObservation &observation) const;
    // observation: Receives battery, local calendar, Wi-Fi and BLE from one canonical lock.
    // No hardware read, live-clock read or renderer-specific cache is introduced here.
    esp_err_t readDeviceStatusObservation(DeviceStatusObservation &observation) const;
    // processor: Receives current/aged CPU fields under the canonical snapshot lock.
    // This read never samples FreeRTOS directly or starts another telemetry cache.
    esp_err_t readProcessorObservation(ProcessorSnapshot &processor) const;
    // observation: Only existing BLE telemetry fields, copied coherently under one canonical lock.
    // Exception: Returns the original lock/release error without assigning a partial observation.
    esp_err_t readBleTelemetryObservation(BleTelemetryObservation &observation) const;
    // observation: Receives canonical Wi-Fi, memory, processors and removable storage.
    // No renderer-side hardware reads or independent telemetry cache are introduced.
    // Exception: Returns the original snapshot lock or release error without publishing a partial copy.
    esp_err_t readDiagnosticsObservation(DiagnosticsObservation &observation) const;
    // storage: Bounded canonical SD observation, aged independently of sensor cadence.
    // Exception: Returns original lock/release errors without changing the destination.
    esp_err_t readStorageObservation(StorageSnapshot &storage) const;
    // frame: Last completed operation, including its timestamp and measured/error flags.
    // This projection never asks the display driver to acquire another measurement.
    esp_err_t readDisplayFrameObservation(DisplayFrameSnapshot &frame) const;
    // observation: Receives published motion/power fields under one snapshot lock.
    // No hardware refresh or independent measurement ownership is introduced here.
    esp_err_t readMotionPowerObservation(MotionPowerObservation &observation) const;
    // clock: Receives only the canonical time-owner observation, aged at read time.
    esp_err_t readClockObservation(ClockSnapshot &clock) const;

    // voice: Receives canonical recognition state and the last historical event.
    esp_err_t readVoiceObservation(VoiceSnapshot &voice) const;
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    // admission: Receives the persisted preference and current LAN route in one canonical read.
    // Exception: Returns the original lock or release failure without assigning a partial result.
    esp_err_t readVoiceInputAdmissionObservation(VoiceInputAdmissionObservation &admission) const;
    // requested_at_us: Monotonic time of the voice request. Older metadata is ineligible.
    // destination: Receives the authenticated digest and its bounded title together.
    // Exception: Returns NOT_FINISHED while waiting for metadata, NOT_FOUND for a confirmed absent chat,
    // or the original snapshot lock or release error.
    esp_err_t readVoiceInputDestination(int64_t requested_at_us, VoiceInputDestinationObservation &destination) const;
#endif
#if CONFIG_LUNASHELL_BUILD_ENABLE_WAKE_WORD
    // input: Real capture/transport state from the sole voice-input owner.
    // Returns the original snapshot publication failure.
    esp_err_t reportVoiceInput(const VoiceInputObservation &input);
    // state: Confirmed AFE lifecycle state.
    // error: Original initialization, capture or inference error.
    // detected_at_us: Real Sophia detection time, or zero for a status-only update.
    // Returns publication status; the original operation error remains in the snapshot.
    esp_err_t reportVoice(VoiceState state, esp_err_t error, int64_t detected_at_us = 0);
    // audio: Real microphone block statistics acquired by the AFE owner.
    // sampled_at_us: Original completed capture timestamp, never refresh time.
    // error: Original hardware capture error; failures invalidate the sample.
    // Returns publication status, separate from the acquisition result.
    esp_err_t reportVoiceMicrophones(const AudioSnapshot &audio, int64_t sampled_at_us,
                                    esp_err_t error);
#endif
    /** Sample only the fresh IMU/fusion geometry needed by the TOF worker. */
    esp_err_t sampleDistanceGeometry(DistanceGeometrySnapshot *geometry);

    void reportStorage(const StorageMountReport &report);
    // report: Storage-owner heartbeat with unchanged original I/O timestamps.
    // Exception: Returns the original snapshot publication failure.
    esp_err_t reportStorageDebug(const StorageDebugReport &report);
    void reportStorageMirror(
        bool requested,
        bool enabled,
        esp_err_t error,
        int last_errno,
        int64_t changed_at_us,
        uint32_t failure_count
    );
    // report: Original owner query timestamp, counters, retained bytes and actual errors.
    // Exception: Returns an invalid report or the real snapshot publication failure.
    esp_err_t reportLoggerCapture(const LoggerCaptureReport &report);
    void reportDiagnosticPeriod(uint32_t sample_period_ms, esp_err_t error);
    void reportImuSmoothing(uint32_t imu_smoothing_percent, esp_err_t error);
    void reportFullSnapshotPeriod(
        uint32_t full_snapshot_period_ms,
        esp_err_t error
    );
    void reportFullSnapshotMonitor(bool monitor_active, esp_err_t error);
    void reportSensorFusion(
        const SensorFusionResult &result,
        esp_err_t error,
        int64_t sampled_at_us = 0
    );
    void reportDistance(const DistanceSnapshot &distance);
    void reportDiagnosticMonitor(
        bool imu_monitor_active,
        bool microphone_monitor_active,
        bool microphone_spectrum_monitor_active,
        esp_err_t error
    );
    void reportDisplayBrightness(uint32_t brightness_percent, esp_err_t error);
    void reportDisplayConfiguredBrightness(
        uint32_t brightness_percent,
        esp_err_t error
    );
    void reportDisplayPowerMode(
        UiHardwareSnapshot::DisplayPowerMode display_power_mode,
        esp_err_t error
    );
    void reportDisplay(bool ready, esp_err_t error);
    // frame: Completed operation metrics; unmeasured fields remain explicitly unavailable.
    void reportDisplayFrame(const DisplayFrameSnapshot &frame);
    // bytes: Consumer-owned PSRAM retained because cleanup could not prove exclusive ownership.
    // error: Original cleanup failure, preserved separately from transfer failures.
    void reportDisplayConsumerRetention(uint32_t bytes, esp_err_t error);
    void reportTouch(bool ready, esp_err_t error);
    void reportTouchActivity();
    void reportSpeaker(bool ready, esp_err_t error);
    // active: Whether a successful codec write is currently driving playback.
    // mean_level: Mean absolute PCM16 amplitude from that successful write only.
    // sample_rate_hz: Actual selected playback format.
    // volume_percent: Actual requested codec volume, in the supported 0..100 range.
    // error: Original playback or codec error; failures invalidate the level.
    // cue_id: Stable application identity; zero for generic PCM.
    // Exception: Returns original publication or rejected-value errors.
    esp_err_t reportPlayback(bool active, uint32_t mean_level, uint32_t sample_rate_hz,
                            int volume_percent, esp_err_t error, uint32_t cue_id = 0);
    // kind: Semantic target recognized from displayed geometry and an acquired touch.
    // sampled_at_us: Original report timestamp; duplicate/backward events are rejected.
    esp_err_t reportCharacterInteraction(CharacterInteractionSnapshot::Kind kind, int64_t sampled_at_us);
    // sample: Body gesture derived from an acquired touch and the displayed geometry.
    // sampled_at_us: Original hardware report time; no synthetic release or freshening.
    esp_err_t reportCharacterTouch(const CharacterTouchSnapshot &sample, int64_t sampled_at_us);
    // operation: Actual admitted write or its terminal result, including the original error.
    // Exception: Returns publication/ordering errors; the write result remains in operation.error.
    esp_err_t reportCharacterLookSave(const CharacterLookSaveSnapshot &operation);
    // wifi: Original owner-produced connectivity and signal observation.
    // Exception: Returns the original canonical publication error.
    esp_err_t reportWifi(const WifiSnapshot &wifi);
    // provisioning: Coherent lifecycle observation published by its sole owner.
    void reportProvisioning(const ProvisioningSnapshot &provisioning);
    // pairing: Coherent async controller observation, without any secret payload.
    void reportPairingSession(const PairingSessionSnapshot &pairing);
    // codex_link: Coherent commissioning/liveness state, without code or key material.
    // Exception: Returns and logs the original canonical publication failure.
    esp_err_t reportCodexLink(const CodexLinkSnapshot &codex_link);
    // device_name: Verified boot-scoped public name from the radio owner.
    // Exception: Returns the original validation or publication error.
    esp_err_t reportBleIdentity(const char *device_name);
    void reportBle(
        bool ready,
        esp_err_t error,
        bool advertising = false,
        bool connected = false,
        uint16_t connection_handle = 0xFFFF,
        uint32_t connection_count = 0,
        uint32_t disconnection_count = 0,
        const char *device_name = nullptr,
        bool provisioning = false
    );
    esp_err_t reportTime(
        bool system_time_valid,
        bool synchronized,
        const char *source,
        const char *timezone,
        esp_err_t error
    );
    // clock: Time-owner observation with its original attempt/success timestamps.
    esp_err_t reportClock(const ClockSnapshot &clock);
    // drift: Historical measurement made before correcting RTC against trusted UTC.
    esp_err_t reportRtcDrift(const RtcDriftSnapshot &drift);
    void reportInputs(const InputSnapshot &inputs);
    esp_err_t reportPowerManagement(
        DeviceOperatingState state,
        DeviceStateReason reason,
        bool audio_suspended,
        bool fullscreen_active,
        bool command_arc_visible,
        bool status_arc_visible,
        UiHardwareSnapshot::DisplayPowerMode display_idle_stage,
        uint32_t command_arc_timeout_seconds,
        uint32_t status_arc_timeout_seconds,
        uint32_t display_dim_timeout_seconds,
        uint32_t screen_sleep_delay_seconds,
        uint32_t screen_idle_timeout_seconds,
        uint32_t transition_sequence,
        int64_t last_activity_at_us,
        esp_err_t error,
        FactoryResetObservation factory_reset
    );

private:
    // No parameters: acquisition owner reads logger counters independently of SD availability.
    // Exception: Returns the original logger query or snapshot publication error.
    esp_err_t refreshLoggerCapture();
    DeviceSnapshotService() = default;
};

const char *deviceHealthName(DeviceHealth health);

}  // namespace LUNASHELL
