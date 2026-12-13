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


#include "LUNASHELL_platform.h"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_liveness.h"
#include "LUNASHELL_wifi_provisioning.hpp"

#include <cstdlib>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <new>

#include "esp_attr.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_timer.h"
#include "esp_wifi_default.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "lwip/ip4_addr.h"
#include "nvs_flash.h"

#define WIFI_RECONNECT_INITIAL_MS 1000U
#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
#define WIFI_RECONNECT_MAX_MS 60000U
#else
#define WIFI_RECONNECT_MAX_MS 30000U
#endif
#define WIFI_STATE_LOCK_TIMEOUT_MS 1000U

namespace {

const char *TAG = "LUNASHELL_wifi";

#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION
constexpr bool kCodyWifiRetry = true;
#else
constexpr bool kCodyWifiRetry = false;
#endif

SemaphoreHandle_t s_lock;
StaticSemaphore_t s_lock_storage;
SemaphoreHandle_t s_lifecycle_lock;
StaticSemaphore_t s_lifecycle_lock_storage;
SemaphoreHandle_t s_scan_publication_lock;
StaticSemaphore_t s_scan_publication_lock_storage;
portMUX_TYPE s_lock_init_mux = portMUX_INITIALIZER_UNLOCKED;
TimerHandle_t s_reconnect_timer;
StaticTimer_t s_reconnect_timer_storage;
TickType_t s_reconnect_scheduled_tick;
esp_netif_t *s_station_netif;
esp_event_handler_instance_t s_wifi_event_instance;
esp_event_handler_instance_t s_ip_event_instance;
bool s_initialized;
bool s_driver_initialized;
bool s_driver_started;
esp_err_t s_initialization_result = ESP_ERR_INVALID_STATE;
bool s_scan_watch_active;
bool s_connect_requested;
// Updated from driver operations and events under the Wi-Fi state lock.
// A requested disconnect is not evidence that the old attempt has retired.
enum class StationActivity : uint8_t { Idle, Connecting, Associated };
StationActivity s_station_activity = StationActivity::Idle;
bool s_ip_timeout_rejoin_requested; // Protected by the Wi-Fi status lock.
bool s_provisioning_owns_connection;
std::atomic<bool> s_factory_reset_sealed{false};
uint8_t s_consecutive_disconnects;
LUNASHELL_wifi_status_t s_status;
// Scan results are CPU-copied and never used by the Wi-Fi DMA/ISR path.
EXT_RAM_BSS_ATTR LUNASHELL_wifi_network_t s_networks[LUNASHELL_WIFI_MAX_NETWORKS];
EXT_RAM_BSS_ATTR wifi_ap_record_t s_scan_records[LUNASHELL_WIFI_MAX_NETWORKS];
size_t s_network_count;
static_assert(LUNASHELL::kWifiScanMaxNetworks == LUNASHELL_WIFI_MAX_NETWORKS, "Wi-Fi scan capacities must agree");
alignas(LUNASHELL::WifiScanSnapshot) EXT_RAM_BSS_ATTR
uint8_t s_scan_snapshot_storage[sizeof(LUNASHELL::WifiScanSnapshot)]{};
LUNASHELL::WifiScanSnapshot &s_scan_snapshot =
    *new (s_scan_snapshot_storage) LUNASHELL::WifiScanSnapshot{};
alignas(LUNASHELL::WifiScanSnapshot) EXT_RAM_BSS_ATTR
uint8_t s_scan_publication_storage[sizeof(LUNASHELL::WifiScanSnapshot)]{};
LUNASHELL::WifiScanSnapshot &s_scan_publication =
    *new (s_scan_publication_storage) LUNASHELL::WifiScanSnapshot{};

void log_scan_heap_checkpoint(const char *stage)
{
    constexpr uint32_t internal_caps =
        MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    constexpr uint32_t dma_caps =
        MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT;
    multi_heap_info_t internal = {};
    multi_heap_info_t dma = {};
    multi_heap_info_t psram = {};
    heap_caps_get_info(&internal, internal_caps);
    heap_caps_get_info(&dma, dma_caps);
    heap_caps_get_info(&psram, MALLOC_CAP_SPIRAM);
    ESP_LOGI(
        TAG,
        "Wi-Fi heap %s: internal free=%lu min=%lu largest=%lu; "
        "DMA free=%lu min=%lu largest=%lu; PSRAM free=%lu min=%lu largest=%lu",
        stage,
        static_cast<unsigned long>(internal.total_free_bytes),
        static_cast<unsigned long>(internal.minimum_free_bytes),
        static_cast<unsigned long>(internal.largest_free_block),
        static_cast<unsigned long>(dma.total_free_bytes),
        static_cast<unsigned long>(dma.minimum_free_bytes),
        static_cast<unsigned long>(dma.largest_free_block),
        static_cast<unsigned long>(psram.total_free_bytes),
        static_cast<unsigned long>(psram.minimum_free_bytes),
        static_cast<unsigned long>(psram.largest_free_block)
    );
}

SemaphoreHandle_t ensure_wifi_state_lock()
{
    portENTER_CRITICAL(&s_lock_init_mux);
    if (s_lock == nullptr) {
        s_lock = xSemaphoreCreateMutexStatic(&s_lock_storage);
    }
    SemaphoreHandle_t lock = s_lock;
    portEXIT_CRITICAL(&s_lock_init_mux);
    return lock;
}

SemaphoreHandle_t ensure_wifi_lifecycle_lock()
{
    portENTER_CRITICAL(&s_lock_init_mux);
    if (s_lifecycle_lock == nullptr) {
        s_lifecycle_lock =
            xSemaphoreCreateMutexStatic(&s_lifecycle_lock_storage);
    }
    SemaphoreHandle_t lock = s_lifecycle_lock;
    portEXIT_CRITICAL(&s_lock_init_mux);
    return lock;
}

esp_err_t wifi_lifecycle_lock(const char *operation)
{
    SemaphoreHandle_t lock = ensure_wifi_lifecycle_lock();
    if (lock == nullptr) {
        ESP_LOGE(TAG, "Wi-Fi %s lock creation failed", operation);
        return ESP_ERR_NO_MEM;
    }
    if (xSemaphoreTake(
            lock,
            pdMS_TO_TICKS(WIFI_STATE_LOCK_TIMEOUT_MS)
        ) != pdTRUE) {
        ESP_LOGE(
            TAG,
            "Wi-Fi %s rejected: lifecycle busy for %u ms",
            operation,
            WIFI_STATE_LOCK_TIMEOUT_MS
        );
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
}

esp_err_t wifi_lifecycle_try_lock(const char *operation)
{
    SemaphoreHandle_t lock = ensure_wifi_lifecycle_lock();
    if (lock == nullptr) {
        ESP_LOGE(TAG, "Wi-Fi %s lock creation failed", operation);
        return ESP_ERR_NO_MEM;
    }
    if (xSemaphoreTake(lock, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Wi-Fi %s deferred: lifecycle is busy", operation);
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
}

void wifi_lifecycle_unlock()
{
    if (s_lifecycle_lock == nullptr ||
        xSemaphoreGive(s_lifecycle_lock) != pdTRUE) {
        ESP_LOGE(TAG, "Wi-Fi lifecycle lock release invariant failed");
        std::abort();
    }
}

class WifiLifecycleGuard final {
public:
    ~WifiLifecycleGuard()
    {
        wifi_lifecycle_unlock();
    }

    WifiLifecycleGuard() = default;
    WifiLifecycleGuard(const WifiLifecycleGuard &) = delete;
    WifiLifecycleGuard &operator=(const WifiLifecycleGuard &) = delete;
};

class WifiEventWatch final {
public:
    WifiEventWatch()
    {
        const esp_err_t result = LUNASHELL_liveness_watch_begin(
            LUNASHELL_LIVENESS_WIFI_EVENTS
        );
        if (result != ESP_OK) {
            ESP_LOGE(
                TAG,
                "Wi-Fi event watchdog start failed (%s)",
                esp_err_to_name(result)
            );
            std::abort();
        }
    }

    ~WifiEventWatch()
    {
        const esp_err_t result = LUNASHELL_liveness_watch_end(
            LUNASHELL_LIVENESS_WIFI_EVENTS,
            ESP_OK
        );
        if (result != ESP_OK) {
            ESP_LOGE(
                TAG,
                "Wi-Fi event watchdog stop failed (%s)",
                esp_err_to_name(result)
            );
            std::abort();
        }
    }

    WifiEventWatch(const WifiEventWatch &) = delete;
    WifiEventWatch &operator=(const WifiEventWatch &) = delete;
};

void wifi_lock()
{
    SemaphoreHandle_t lock = ensure_wifi_state_lock();
    if (lock == nullptr) {
        ESP_LOGE(TAG, "Wi-Fi state lock creation failed");
        std::abort();
    }
    if (xSemaphoreTake(
            lock,
            pdMS_TO_TICKS(WIFI_STATE_LOCK_TIMEOUT_MS)
        ) != pdTRUE) {
        ESP_LOGE(
            TAG,
            "Wi-Fi state lock timed out after %u ms",
            WIFI_STATE_LOCK_TIMEOUT_MS
        );
        std::abort();
    }
}

void wifi_unlock()
{
    if (xSemaphoreGive(s_lock) != pdTRUE) {
        ESP_LOGE(TAG, "Wi-Fi state lock release invariant failed");
        std::abort();
    }
}

// No parameters: start one driver-owned station attempt under the lifecycle gate.
// Exception: Returns the original driver error, preserving uncertain old activity.
esp_err_t start_station_connection()
{
    wifi_lock();
    const auto previous = s_station_activity;
    const uint32_t associations = s_status.association_count;
    const uint32_t disconnects = s_status.disconnect_count;
    const uint32_t events = s_status.event_sequence;
    s_station_activity = StationActivity::Connecting;
    wifi_unlock();

    const esp_err_t error = esp_wifi_connect();
    // These documented precondition errors reject this request. A known idle
    // state is restorable only if no event has since changed the observation.
    // WIFI_STATE/CONN are deliberately excluded: an older attempt may exist.
    const bool rejected = error == ESP_ERR_WIFI_NOT_INIT || error == ESP_ERR_WIFI_NOT_STARTED ||
        error == ESP_ERR_WIFI_MODE || error == ESP_ERR_WIFI_SSID;
    if (rejected && previous == StationActivity::Idle) {
        wifi_lock();
        if (s_station_activity == StationActivity::Connecting &&
            s_status.association_count == associations && s_status.disconnect_count == disconnects &&
            s_status.event_sequence == events) {
            s_station_activity = StationActivity::Idle;
        }
        wifi_unlock();
    }
    return error;
}

void copy_ssid(char *destination, size_t destination_size, const uint8_t *source, size_t source_size)
{
    if (destination == nullptr || destination_size == 0 || source == nullptr) {
        return;
    }
    size_t length = 0;
    while (length < source_size && source[length] != '\0') {
        ++length;
    }
    if (length >= destination_size) {
        length = destination_size - 1U;
    }
    std::memcpy(destination, source, length);
    destination[length] = '\0';
}

LUNASHELL::WifiNetworkSecurity scan_security(wifi_auth_mode_t auth)
{
    using Security = LUNASHELL::WifiNetworkSecurity;
    switch (auth) {
    case WIFI_AUTH_OPEN: return Security::Open;
    case WIFI_AUTH_WPA_PSK: return Security::WpaPersonal;
    case WIFI_AUTH_WPA2_PSK:
    case WIFI_AUTH_WPA_WPA2_PSK: return Security::Wpa2Personal;
    case WIFI_AUTH_WPA3_PSK: return Security::Wpa3Personal;
    case WIFI_AUTH_WPA2_WPA3_PSK: return Security::Wpa2Wpa3Personal;
    case WIFI_AUTH_WPA2_ENTERPRISE:
    case WIFI_AUTH_WPA3_ENT_192: return Security::Enterprise;
    default: return Security::Unsupported;
    }
}

// Snapshot only owner-retained observations; never hold both owner and service locks.
esp_err_t publish_scan_snapshot()
{
    portENTER_CRITICAL(&s_lock_init_mux);
    if (s_scan_publication_lock == nullptr) {
        s_scan_publication_lock = xSemaphoreCreateMutexStatic(&s_scan_publication_lock_storage);
    }
    const auto lock = s_scan_publication_lock;
    portEXIT_CRITICAL(&s_lock_init_mux);
    if (lock == nullptr) return ESP_ERR_NO_MEM;
    if (xSemaphoreTake(lock, pdMS_TO_TICKS(WIFI_STATE_LOCK_TIMEOUT_MS)) != pdTRUE) return ESP_ERR_TIMEOUT;
    wifi_lock();
    s_scan_publication = s_scan_snapshot;
    wifi_unlock();
    const auto error = LUNASHELL::DeviceSnapshotService::instance().reportWifiScan(s_scan_publication);
    if (xSemaphoreGive(lock) != pdTRUE) std::abort();
    if (error != ESP_OK) ESP_LOGE(TAG, "Wi-Fi scan publication failed (%s)", esp_err_to_name(error));
    return error;
}

// Caller holds the Wi-Fi owner lock.
void fail_scan_locked(esp_err_t error)
{
    s_scan_snapshot.state = LUNASHELL::WifiScanState::Failed;
    s_scan_snapshot.error = error;
    s_scan_snapshot.completed_at_us = esp_timer_get_time();
    s_scan_snapshot.count = 0;
    ++s_scan_snapshot.revision;
}

// reason: Native station disconnect event. A timeout alone cannot establish a wrong password.
// Exception: None. Preserve the raw reason alongside this portable classification.
LUNASHELL::WifiDisconnectCause disconnect_cause(uint16_t reason)
{
    using Cause = LUNASHELL::WifiDisconnectCause;
    switch (reason) {
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_802_1X_AUTH_FAILED: return Cause::Authentication;
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT: return Cause::HandshakeTimeout;
    case WIFI_REASON_NO_AP_FOUND: return Cause::NetworkMissing;
    default: return Cause::Other;
    }
}

// No parameters: copy the network owner under its state lock, then publish without it.
// Exception: Returns and logs the original canonical publication error.
esp_err_t publish_snapshot()
{
    LUNASHELL_wifi_status_t status = {};
    wifi_lock();
    status = s_status;
    wifi_unlock();

    LUNASHELL::WifiSnapshot snapshot;
    snapshot.health = status.initialized && status.started
                          ? LUNASHELL::DeviceHealth::Ready
                          : (status.last_error == ESP_ERR_NOT_FOUND
                                 ? LUNASHELL::DeviceHealth::Missing
                                 : LUNASHELL::DeviceHealth::Degraded);
    snapshot.last_error = status.last_error;
    snapshot.started = status.started;
    snapshot.connection_state_valid = status.connection_state_valid;
    snapshot.credentials_configured = status.credentials_configured;
    snapshot.connect_requested = status.connect_requested;
    snapshot.connected = status.connected;
    snapshot.ip_acquired = status.ip_acquired;
    snapshot.reconnect_pending = status.reconnect_pending;
    snapshot.rssi = status.rssi;
    snapshot.rssi_valid = status.rssi_valid && status.connected && status.ip_acquired;
    snapshot.rssi_error = status.rssi_error;
    snapshot.rssi_sampled_at_us = status.rssi_sampled_at_us;
    snapshot.channel = status.channel;
    snapshot.last_disconnect_reason = status.last_disconnect_reason;
    snapshot.disconnect_cause = disconnect_cause(status.last_disconnect_reason);
    snapshot.event_sequence = status.event_sequence;
    snapshot.connect_attempt_count = status.connect_attempt_count;
    snapshot.association_count = status.association_count;
    snapshot.reconnect_attempt_count = status.reconnect_attempt_count;
    snapshot.disconnect_count = status.disconnect_count;
    // STA_CONNECTED identifies the AP before DHCP supplies an address.
    snapshot.bssid_valid = status.bssid_valid && status.connected;
    std::memcpy(snapshot.bssid, status.bssid, sizeof(snapshot.bssid));
    strlcpy(snapshot.ssid, status.ssid, sizeof(snapshot.ssid));
    strlcpy(snapshot.ip_address, status.ip_address, sizeof(snapshot.ip_address));
    strlcpy(snapshot.mac_address, status.mac_address, sizeof(snapshot.mac_address));
    return LUNASHELL::DeviceSnapshotService::instance().reportWifi(snapshot);
}

void record_error(esp_err_t error)
{
    wifi_lock();
    s_status.last_error = error;
    ++s_status.event_sequence;
    wifi_unlock();
    publish_snapshot();
}

esp_err_t finish_scan_watch_if_active(esp_err_t result)
{
    wifi_lock();
    const bool active = s_scan_watch_active;
    s_scan_watch_active = false;
    wifi_unlock();
    if (!active) {
        return ESP_OK;
    }
    return LUNASHELL_liveness_watch_end(
        LUNASHELL_LIVENESS_WIFI_SCAN,
        result
    );
}

[[noreturn]] void abort_incomplete_cleanup(
    const char *operation,
    esp_err_t error
)
{
    ESP_LOGE(
        TAG,
        "%s failed; Wi-Fi ownership is indeterminate (%s)",
        operation,
        esp_err_to_name(error)
    );
    wifi_lock();
    s_initialized = false;
    s_status.initialized = false;
    s_status.started = s_driver_started;
    s_status.last_error = error;
    s_initialization_result = error;
    ++s_status.event_sequence;
    wifi_unlock();
    publish_snapshot();
    std::abort();
}

esp_err_t cancel_reconnect(
    bool clear_connection_intent,
    bool restore_connection_intent_on_failure
)
{
    wifi_lock();
    const bool previous_connect_requested = s_connect_requested;
    const bool previous_status_connect_requested = s_status.connect_requested;
    if (clear_connection_intent) {
        // Intent and timer cancellation share the status lock, so a stale
        // disconnect event cannot observe the old intent after cancellation.
        s_connect_requested = false;
        s_status.connect_requested = false;
    }
    const bool timer_available = s_reconnect_timer != nullptr;
    const bool command_accepted = timer_available &&
        xTimerStop(s_reconnect_timer, 0) == pdPASS;
    if (command_accepted) {
        s_status.reconnect_pending = false;
        s_status.reconnect_delay_ms = 0;
        s_ip_timeout_rejoin_requested = false;
    } else {
        if (clear_connection_intent &&
            restore_connection_intent_on_failure) {
            s_connect_requested = previous_connect_requested;
            s_status.connect_requested = previous_status_connect_requested;
        }
        s_status.last_error = timer_available
            ? ESP_ERR_TIMEOUT
            : ESP_ERR_INVALID_STATE;
    }
    ++s_status.event_sequence;
    wifi_unlock();
    publish_snapshot();
    if (!command_accepted) {
        const esp_err_t error = timer_available
            ? ESP_ERR_TIMEOUT
            : ESP_ERR_INVALID_STATE;
        if (timer_available) {
            ESP_LOGE(
                TAG,
                "Reconnect cancellation failed: timer queue full (%s)",
                esp_err_to_name(error)
            );
        } else {
            ESP_LOGE(
                TAG,
                "Reconnect cancellation failed: timer unavailable (%s)",
                esp_err_to_name(error)
            );
        }
        return error;
    }
    return ESP_OK;
}

// delay_ms: Existing bounded reconnect delay; reset admission permanently cancels this boot's intent.
// Exception: Returns the original timer error when a live reconnect cannot be scheduled.
esp_err_t schedule_reconnect(uint32_t delay_ms)
{
    if (s_reconnect_timer == nullptr) {
        ESP_LOGE(TAG, "Scheduling Wi-Fi reconnect failed: timer unavailable");
        wifi_lock();
        s_status.last_error = ESP_ERR_INVALID_STATE;
        ++s_status.event_sequence;
        wifi_unlock();
        publish_snapshot();
        return ESP_ERR_INVALID_STATE;
    }
    if (delay_ms < WIFI_RECONNECT_INITIAL_MS) {
        delay_ms = WIFI_RECONNECT_INITIAL_MS;
    } else if (delay_ms > WIFI_RECONNECT_MAX_MS) {
        delay_ms = WIFI_RECONNECT_MAX_MS;
    }

    wifi_lock();
    if (!s_initialized || !s_status.started || !s_connect_requested ||
        s_provisioning_owns_connection || s_factory_reset_sealed.load(std::memory_order_acquire)) {
        // A disconnect event may have captured an older intent before an
        // explicit disconnect/stop transaction cancelled it. Revalidate under
        // the same lock as the timer command and treat the newer intent as the
        // authoritative no-reconnect result.
        s_status.reconnect_pending = false;
        s_status.reconnect_delay_ms = 0;
        ++s_status.event_sequence;
        wifi_unlock();
        publish_snapshot();
        ESP_LOGI(
            TAG,
            "Reconnect scheduling skipped: connection intent is inactive"
        );
        return ESP_OK;
    }
    const TickType_t scheduled_tick = xTaskGetTickCount();
    if (kCodyWifiRetry) {
        if (s_status.ip_acquired) {
            wifi_unlock();
            return ESP_OK;
        }
        if (s_status.reconnect_pending) {
            const TickType_t elapsed = scheduled_tick - s_reconnect_scheduled_tick;
            const TickType_t period = pdMS_TO_TICKS(s_status.reconnect_delay_ms);
            // A delayed IP event or timeout fallback must not postpone a nearer retry.
            if (elapsed >= period || period - elapsed <= pdMS_TO_TICKS(delay_ms)) {
                wifi_unlock();
                return ESP_OK;
            }
        }
    }

    // Publish the pending reconnect only after the timer daemon has accepted
    // the command. On failure, an already-active reconnect (if any) remains
    // represented by its previous delay instead of exposing an unscheduled one.
    const bool command_accepted = xTimerChangePeriod(
        s_reconnect_timer,
        pdMS_TO_TICKS(delay_ms),
        0
    ) == pdPASS;
    if (command_accepted) {
        s_reconnect_scheduled_tick = scheduled_tick;
        s_status.reconnect_pending = true;
        s_status.reconnect_delay_ms = delay_ms;
    } else {
        s_status.last_error = ESP_ERR_TIMEOUT;
    }
    ++s_status.event_sequence;
    wifi_unlock();
    publish_snapshot();
    if (!command_accepted) {
        ESP_LOGE(TAG, "Scheduling Wi-Fi reconnect failed: timer queue full");
        return ESP_ERR_TIMEOUT;
    }
    return ESP_OK;
}

// No parameters: caller holds the Wi-Fi status lock.
// Exception: None; unsigned tick subtraction preserves deadlines across tick wrap.
bool reconnect_deadline_pending_locked()
{
    const TickType_t elapsed = xTaskGetTickCount() - s_reconnect_scheduled_tick;
    return s_status.reconnect_pending &&
        elapsed < pdMS_TO_TICKS(s_status.reconnect_delay_ms);
}

// No parameters: the lifecycle owner is held and the station was associated without IPv4 at the deadline.
// Exception: Returns the original network-interface or driver error; only a real event confirms the rejoin.
esp_err_t request_rejoin_after_ip_timeout()
{
    esp_netif_ip_info_t ip{};
    const esp_err_t ip_error = esp_netif_get_ip_info(s_station_netif, &ip);
    if (ip_error != ESP_OK) {
        ESP_LOGE(TAG, "Reading station IPv4 before recovery failed (%s)", esp_err_to_name(ip_error));
        record_error(ip_error);
        return ip_error;
    }

    wifi_lock();
    const bool still_without_ip = s_status.connected && !s_status.ip_acquired && ip.ip.addr == 0;
    if (still_without_ip) {
        s_ip_timeout_rejoin_requested = true;
        s_status.last_error = ESP_ERR_TIMEOUT;
        ++s_status.event_sequence;
    }
    wifi_unlock();
    if (!still_without_ip) return ESP_OK;

    const esp_err_t error = esp_wifi_disconnect();
    if (error == ESP_OK) {
        ESP_LOGW(TAG, "Station has no IPv4 lease after the retry interval; rejoining its configured network");
        publish_snapshot();
    } else {
        wifi_lock();
        s_ip_timeout_rejoin_requested = false;
        wifi_unlock();
        ESP_LOGE(TAG, "Disconnecting the station for IPv4 recovery failed (%s)", esp_err_to_name(error));
        record_error(error);
    }
    return error;
}

// timer: Existing one-shot reconnect timer; its callback rechecks reset ownership before connecting.
// Exception: Logs real lock/driver/watch failures; never restarts a sealed factory-reset connection.
void reconnect_timer_callback(TimerHandle_t timer)
{
    (void)timer;
    const esp_err_t lifecycle_error =
        wifi_lifecycle_try_lock("reconnect callback");
    if (lifecycle_error != ESP_OK) {
        wifi_lock();
        // An expired old callback may run before a queued ChangePeriod is
        // processed. The newly accepted deadline belongs to that command.
        if (!s_status.reconnect_pending || reconnect_deadline_pending_locked()) {
            wifi_unlock();
            return;
        }
        const bool retry =
            s_initialized && s_status.started && s_connect_requested &&
            !s_provisioning_owns_connection && !s_factory_reset_sealed.load(std::memory_order_acquire);
        // A one-shot timer is no longer pending once its callback begins.
        // Clear it before rescheduling so a queue failure cannot leave a false
        // pending latch behind.
        s_status.reconnect_pending = false;
        s_status.reconnect_delay_ms = 0;
        ++s_status.event_sequence;
        wifi_unlock();
        if (retry) {
            const esp_err_t schedule_error =
                schedule_reconnect(WIFI_RECONNECT_INITIAL_MS);
            if (schedule_error != ESP_OK) {
                ESP_LOGE(
                    TAG,
                    "Deferred reconnect could not be rescheduled (%s)",
                    esp_err_to_name(schedule_error)
                );
            }
        } else {
            publish_snapshot();
        }
        return;
    }
    WifiLifecycleGuard lifecycle_guard;

    // State may have changed while this timer was pending. Recheck only after
    // acquiring the lifecycle gate, before calling into the Wi-Fi driver.
    wifi_lock();
    if (!s_status.reconnect_pending || reconnect_deadline_pending_locked()) {
        wifi_unlock();
        return;
    }
    const bool should_retry = s_initialized && s_status.started &&
        s_connect_requested && !s_provisioning_owns_connection &&
        (!kCodyWifiRetry || !s_status.ip_acquired) &&
        !s_factory_reset_sealed.load(std::memory_order_acquire);
    const bool needs_rejoin = should_retry && kCodyWifiRetry && s_status.connected;
    s_status.reconnect_pending = false;
    s_status.reconnect_delay_ms = 0;
    ++s_status.event_sequence;
    if (should_retry && !needs_rejoin) {
        ++s_status.connect_attempt_count;
        ++s_status.reconnect_attempt_count;
    }
    wifi_unlock();
    publish_snapshot();

    if (!should_retry) {
        return;
    }
    const esp_err_t watch_error = LUNASHELL_liveness_watch_begin(
        LUNASHELL_LIVENESS_WIFI
    );
    if (watch_error != ESP_OK) {
        ESP_LOGE(
            TAG,
            "Wi-Fi reconnect watchdog start failed (%s)",
            esp_err_to_name(watch_error)
        );
        std::abort();
    }
    const esp_err_t error = needs_rejoin ? request_rejoin_after_ip_timeout() : start_station_connection();
    if (!needs_rejoin) record_error(error);
    // A successful disconnect posts the event that schedules a quick rejoin.
    // Keep a bounded fallback if that event is delayed or the driver call fails.
    if (needs_rejoin || (error != ESP_OK && (kCodyWifiRetry || error == ESP_ERR_WIFI_STATE))) {
        const esp_err_t schedule_error = schedule_reconnect(
            kCodyWifiRetry ? WIFI_RECONNECT_MAX_MS : WIFI_RECONNECT_INITIAL_MS);
        if (schedule_error != ESP_OK) {
            ESP_LOGE(
                TAG,
                "Reconnect retry could not be scheduled (%s)",
                esp_err_to_name(schedule_error)
            );
        }
    }
    (void)LUNASHELL_liveness_watch_end(
        LUNASHELL_LIVENESS_WIFI,
        error
    );
}

// event: SDK scan completion supplied by the event owner.
// Exception: Logs/publishes scan or cleanup failures; reset never accepts retired scan content.
void handle_scan_done(const wifi_event_sta_scan_done_t *event)
{
    wifi_lock();
    const bool local_scan = s_status.scanning;
    const uint32_t generation = s_scan_snapshot.generation;
    wifi_unlock();
    if (!local_scan) {
        // Reading the driver list frees it. Provisioning consumes its own results.
        return;
    }

    uint16_t count = LUNASHELL_WIFI_MAX_NETWORKS;
    std::memset(s_scan_records, 0, sizeof(s_scan_records));
    const esp_err_t records_error = esp_wifi_scan_get_ap_records(&count, s_scan_records);
    const esp_err_t error = records_error != ESP_OK ? records_error :
        event == nullptr || event->status != 0 ? ESP_FAIL : ESP_OK;

    wifi_lock();
    if (s_scan_snapshot.generation != generation) {
        wifi_unlock();
        return;
    }
    if (s_factory_reset_sealed.load(std::memory_order_acquire) || !s_status.scanning) {
        s_status.scanning = false;
        if (s_scan_snapshot.generation == generation && s_scan_snapshot.state == LUNASHELL::WifiScanState::Scanning) {
            fail_scan_locked(ESP_ERR_INVALID_STATE);
        }
        ++s_status.event_sequence;
        wifi_unlock();
        (void)publish_scan_snapshot();
        const esp_err_t cleanup_error = finish_scan_watch_if_active(error);
        const esp_err_t result = error != ESP_OK ? error : cleanup_error;
        if (result != ESP_OK) {
            ESP_LOGE(TAG, "Retired factory-reset scan failed (%s)", esp_err_to_name(result));
            record_error(result);
        } else {
            publish_snapshot();
        }
        return;
    }
    ++s_status.event_sequence;
    if (error == ESP_OK) {
        s_network_count = count;
        for (size_t index = 0; index < count; ++index) {
            copy_ssid(
                s_networks[index].ssid,
                sizeof(s_networks[index].ssid),
                s_scan_records[index].ssid,
                sizeof(s_scan_records[index].ssid)
            );
            s_networks[index].rssi = s_scan_records[index].rssi;
            s_networks[index].channel = s_scan_records[index].primary;
            s_networks[index].secured = s_scan_records[index].authmode != WIFI_AUTH_OPEN;
            auto &network = s_scan_snapshot.networks[index];
            copy_ssid(network.ssid, sizeof(network.ssid), s_scan_records[index].ssid,
                sizeof(s_scan_records[index].ssid));
            std::memcpy(network.bssid, s_scan_records[index].bssid, sizeof(network.bssid));
            network.rssi = s_scan_records[index].rssi;
            network.channel = s_scan_records[index].primary;
            network.security = scan_security(s_scan_records[index].authmode);
        }
        s_scan_snapshot.count = static_cast<uint8_t>(count);
        s_scan_snapshot.state = LUNASHELL::WifiScanState::Complete;
        s_scan_snapshot.error = ESP_OK;
        s_scan_snapshot.completed_at_us = esp_timer_get_time();
        ++s_scan_snapshot.revision;
        s_status.last_error = ESP_OK;
    } else {
        s_network_count = 0;
        s_status.last_error = error;
        fail_scan_locked(error);
    }
    wifi_unlock();

    // Keep the scan unavailable to a new caller until its cross-task watchdog
    // user has been closed. The handler's WIFI_EVENTS watch remains active
    // until this callback exits.
    const esp_err_t watch_error = finish_scan_watch_if_active(error);
    wifi_lock();
    s_status.scanning = false;
    if (error == ESP_OK && watch_error != ESP_OK) {
        s_status.last_error = watch_error;
        fail_scan_locked(watch_error);
    }
    wifi_unlock();
    publish_snapshot();
    (void)publish_scan_snapshot();

    const auto final_error = error != ESP_OK ? error : watch_error;
    if (final_error == ESP_OK) {
        ESP_LOGI(TAG, "Scan complete: %u access point(s)", static_cast<unsigned>(count));
    } else {
        ESP_LOGW(TAG, "Scan result failed: %s", esp_err_to_name(final_error));
    }
    log_scan_heap_checkpoint("after-scan");
}

// arg: Unused event registration context.
// event_base: ESP-IDF Wi-Fi or IP event family.
// event_id: Concrete event identifier inside that family.
// event_data: SDK-owned event payload, valid only during this callback.
// Exception: Logs real event/watch failures; retired events cannot republish reset credentials.
void wifi_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    (void)arg;
    WifiEventWatch event_watch;

    if (s_factory_reset_sealed.load(std::memory_order_acquire)) {
        // A retired association/IP callback must not republish credentials or
        // replace the reset error. Stop/disconnect still retire observed links;
        // a completed scan closes its existing watch without publishing results.
        if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_SCAN_DONE) {
            const esp_err_t error = finish_scan_watch_if_active(ESP_OK);
            if (error != ESP_OK) {
                ESP_LOGE(TAG, "Factory reset scan watch cleanup failed (%s)", esp_err_to_name(error));
                record_error(error);
            }
        }
        if (event_base == WIFI_EVENT &&
            (event_id == WIFI_EVENT_STA_STOP || event_id == WIFI_EVENT_STA_DISCONNECTED)) {
            wifi_lock();
            if (event_id == WIFI_EVENT_STA_STOP) {
                s_status.started = false;
            }
            s_status.connection_state_valid = true;
            s_status.connected = false;
            s_status.ip_acquired = false;
            s_status.ip_address[0] = '\0';
            s_status.netmask[0] = '\0';
            s_status.gateway[0] = '\0';
            ++s_status.event_sequence;
            wifi_unlock();
            publish_snapshot();
        }
        return;
    }

    if (event_base == WIFI_EVENT) {
        switch (event_id) {
        case WIFI_EVENT_STA_START:
            wifi_lock();
            if (s_factory_reset_sealed.load(std::memory_order_acquire)) {
                wifi_unlock();
                return;
            }
            s_status.started = true;
            s_status.connection_state_valid = true;
            s_status.last_error = ESP_OK;
            ++s_status.event_sequence;
            wifi_unlock();
            publish_snapshot();
            ESP_LOGI(TAG, "Station driver started");
            break;

        case WIFI_EVENT_STA_CONNECTED: {
            const auto *connected = static_cast<const wifi_event_sta_connected_t *>(event_data);
            const esp_err_t event_error =
                connected != nullptr ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
            wifi_lock();
            if (s_factory_reset_sealed.load(std::memory_order_acquire)) {
                wifi_unlock();
                return;
            }
            s_status.connected = true;
            s_status.ip_acquired = false;
            s_status.bssid_valid = connected != nullptr;
            if (connected != nullptr) {
                s_station_activity = StationActivity::Associated;
                std::memcpy(s_status.bssid, connected->bssid, sizeof(s_status.bssid));
                ++s_status.association_count;
            }
            s_status.channel = connected != nullptr ? connected->channel : 0;
            s_status.connection_state_valid = connected != nullptr;
            s_status.last_error = event_error;
            const bool watch_lease = kCodyWifiRetry && event_error == ESP_OK && s_initialized &&
                s_connect_requested && !s_provisioning_owns_connection;
            ++s_status.event_sequence;
            wifi_unlock();
            publish_snapshot();
            if (event_error != ESP_OK) {
                ESP_LOGE(TAG, "Connected event had no payload");
            }
            ESP_LOGI(TAG, "Associated with %s on channel %u; waiting for DHCP",
                     s_status.ssid, static_cast<unsigned>(s_status.channel));
            if (watch_lease) {
                const esp_err_t retry_error = schedule_reconnect(WIFI_RECONNECT_MAX_MS);
                if (retry_error != ESP_OK) {
                    ESP_LOGE(TAG, "Waiting for the Wi-Fi lease could not be scheduled (%s)",
                        esp_err_to_name(retry_error));
                }
            }
            break;
        }

        case WIFI_EVENT_STA_DISCONNECTED: {
            const auto *disconnected = static_cast<const wifi_event_sta_disconnected_t *>(event_data);
            bool reconnect = false;
            uint32_t delay_ms = 0;
            wifi_lock();
            const bool was_associated = s_status.connected;
            const bool had_ip = s_status.ip_acquired;
            const bool timed_out_lease = s_ip_timeout_rejoin_requested;
            s_ip_timeout_rejoin_requested = false;
            const auto previous_channel = s_status.channel;
            const bool connection_requested = s_connect_requested;
            const bool provisioning = s_provisioning_owns_connection;
            s_status.connected = false;
            s_status.ip_acquired = false;
            s_status.bssid_valid = false;
            if (disconnected != nullptr) s_station_activity = StationActivity::Idle;
            s_status.rssi = 0;
            s_status.rssi_valid = false;
            s_status.channel = 0;
            s_status.ip_address[0] = '\0';
            s_status.netmask[0] = '\0';
            s_status.gateway[0] = '\0';
            ++s_status.disconnect_count;
            s_status.last_disconnect_reason = disconnected != nullptr ? disconnected->reason : 0;
            s_status.connection_state_valid = disconnected != nullptr;
            // The provisioning manager owns its five credential retries. A
            // second timer here would race that state machine and retry twice.
            const bool sealed = s_factory_reset_sealed.load(std::memory_order_acquire);
            reconnect = connection_requested && !provisioning && !sealed;
            if (!sealed) {
                s_status.last_error = disconnected == nullptr
                    ? ESP_ERR_INVALID_RESPONSE : (reconnect ? ESP_ERR_WIFI_CONN : ESP_OK);
            }
            ++s_status.event_sequence;
            if (reconnect) {
                const uint8_t shift = s_consecutive_disconnects < 5 ? s_consecutive_disconnects : 5;
                if (kCodyWifiRetry) {
                    delay_ms = had_ip || timed_out_lease ? WIFI_RECONNECT_INITIAL_MS : WIFI_RECONNECT_MAX_MS;
                } else {
                    delay_ms = WIFI_RECONNECT_INITIAL_MS << shift;
                }
                if (s_consecutive_disconnects < UINT8_MAX) {
                    ++s_consecutive_disconnects;
                }
            }
            wifi_unlock();
            publish_snapshot();
            char reason[12] = "unavailable";
            char signal[16] = "unavailable";
            char channel[12] = "unavailable";
            if (was_associated && previous_channel != 0) {
                std::snprintf(channel, sizeof(channel), "%u", static_cast<unsigned>(previous_channel));
            }
            if (disconnected != nullptr) {
                std::snprintf(reason, sizeof(reason), "%u", static_cast<unsigned>(disconnected->reason));
                if (was_associated && disconnected->rssi < 0 && disconnected->rssi > -127) {
                    std::snprintf(signal, sizeof(signal), "%d dBm", static_cast<int>(disconnected->rssi));
                }
            }
            ESP_LOGW(TAG, "Station disconnected: reason=%s rssi=%s previous_channel=%s "
                     "was_associated=%u had_ip=%u connect_requested=%u provisioning=%u reconnect=%s delay_ms=%lu",
                     reason, signal, channel,
                     was_associated, had_ip, connection_requested, provisioning, reconnect ? "yes" : "no",
                     static_cast<unsigned long>(delay_ms));
            if (reconnect) {
                const esp_err_t schedule_error =
                    schedule_reconnect(delay_ms);
                if (schedule_error != ESP_OK) {
                    ESP_LOGE(
                        TAG,
                        "Disconnect recovery could not be scheduled (%s)",
                        esp_err_to_name(schedule_error)
                    );
                }
            }
            break;
        }

        case WIFI_EVENT_SCAN_DONE:
            handle_scan_done(static_cast<const wifi_event_sta_scan_done_t *>(event_data));
            break;

        case WIFI_EVENT_STA_STOP: {
            const esp_err_t cancel_error = cancel_reconnect(true, false);
            wifi_lock();
            s_status.started = false;
            s_status.connection_state_valid = true;
            s_status.connected = false;
            s_status.ip_acquired = false;
            s_station_activity = StationActivity::Idle;
            if (!s_factory_reset_sealed.load(std::memory_order_acquire)) {
                s_status.last_error = cancel_error == ESP_OK ? ESP_ERR_INVALID_STATE : cancel_error;
            }
            ++s_status.event_sequence;
            wifi_unlock();
            publish_snapshot();
            ESP_LOGI(TAG, "Station driver stopped");
            break;
        }

        default:
            break;
        }
        return;
    }

    if (event_base != IP_EVENT) {
        return;
    }
    if (event_id == IP_EVENT_STA_GOT_IP) {
        wifi_lock();
        const bool ip_expected =
            s_initialized && s_status.started && s_connect_requested &&
            !s_factory_reset_sealed.load(std::memory_order_acquire);
        wifi_unlock();
        if (!ip_expected) {
            ESP_LOGW(TAG, "Ignoring stale IP event without connection intent");
            return;
        }

        const auto *got_ip = static_cast<const ip_event_got_ip_t *>(event_data);
        wifi_ap_record_t access_point = {};
        const esp_err_t access_point_error =
            esp_wifi_sta_get_ap_info(&access_point);
        const esp_err_t signal_error = access_point_error == ESP_OK && access_point.rssi >= 0
            ? ESP_ERR_INVALID_RESPONSE : access_point_error;
        if (signal_error != ESP_OK) {
            ESP_LOGE(TAG, "Wi-Fi initial signal acquisition rejected: rssi=%d (%s)",
                static_cast<int>(access_point.rssi), esp_err_to_name(signal_error));
        }
        const bool has_ipv4 = got_ip != nullptr && got_ip->ip_info.ip.addr != 0;
        // The association event already supplies the BSSID. Signal sampling is
        // independent of the DHCP lease and must preserve its own error.
        esp_err_t event_error = has_ipv4 ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
        const esp_err_t cancel_error = !kCodyWifiRetry || has_ipv4
            ? cancel_reconnect(false, false) : ESP_OK;
        if (event_error == ESP_OK && cancel_error != ESP_OK) {
            event_error = cancel_error;
        }

        wifi_lock();
        if (!s_initialized || !s_status.started || !s_connect_requested ||
            s_factory_reset_sealed.load(std::memory_order_acquire)) {
            wifi_unlock();
            ESP_LOGW(
                TAG,
                "Ignoring IP event after connection intent changed"
            );
            return;
        }
        s_status.connected = true;
        s_status.ip_acquired = has_ipv4;
        s_status.connection_state_valid = got_ip != nullptr;
        s_status.credentials_configured = true;
        s_status.connect_requested = true;
        s_status.rssi_valid = signal_error == ESP_OK;
        s_status.rssi_error = signal_error;
        if (signal_error == ESP_OK) {
            s_status.rssi_sampled_at_us = esp_timer_get_time();
        }
        if (access_point_error == ESP_OK) {
            std::memcpy(s_status.bssid, access_point.bssid, sizeof(s_status.bssid));
            s_status.bssid_valid = true;
            s_status.rssi = access_point.rssi;
            s_status.channel = access_point.primary;
            copy_ssid(
                s_status.ssid,
                sizeof(s_status.ssid),
                access_point.ssid,
                sizeof(access_point.ssid)
            );
        }
        if (cancel_error == ESP_OK && (!kCodyWifiRetry || has_ipv4)) {
            s_status.reconnect_pending = false;
            s_status.reconnect_delay_ms = 0;
        }
        s_status.last_disconnect_reason = 0;
        s_status.last_error = event_error;
        if (event_error == ESP_OK) {
            s_initialization_result = ESP_OK;
        }
        if (got_ip != nullptr) {
            ip4addr_ntoa_r(
                reinterpret_cast<const ip4_addr_t *>(&got_ip->ip_info.ip),
                s_status.ip_address,
                sizeof(s_status.ip_address)
            );
            ip4addr_ntoa_r(
                reinterpret_cast<const ip4_addr_t *>(&got_ip->ip_info.netmask),
                s_status.netmask,
                sizeof(s_status.netmask)
            );
            ip4addr_ntoa_r(
                reinterpret_cast<const ip4_addr_t *>(&got_ip->ip_info.gw),
                s_status.gateway,
                sizeof(s_status.gateway)
            );
        }
        ++s_status.event_sequence;
        const auto association_count = s_status.association_count;
        s_consecutive_disconnects = 0;
        wifi_unlock();
        publish_snapshot();
        if (event_error != ESP_OK) {
            ESP_LOGE(
                TAG,
                "Got-IP event incomplete (%s)",
                esp_err_to_name(event_error)
            );
            return;
        }
#if CONFIG_LUNASHELL_BUILD_PROFILE_CODY_COMPANION && CONFIG_LUNA_SHELL_CODY_ENABLE_CODEX
        const esp_err_t link_error = LUNASHELL_codex_link_notify_network_ready();
        if (link_error != ESP_OK) {
            ESP_LOGE(TAG, "CCP hint failed (%s)",
                esp_err_to_name(link_error));
        }
#endif
        ESP_LOGI(TAG, "Online: SSID=%s IP=%s", s_status.ssid, s_status.ip_address);
        const esp_err_t time_error = LUNASHELL_time_notify_wifi_online(association_count);
        if (time_error != ESP_OK) {
            ESP_LOGE(
                TAG,
                "Starting SNTP after DHCP failed (%s)",
                esp_err_to_name(time_error)
            );
        }
    } else if (event_id == IP_EVENT_STA_LOST_IP) {
        wifi_lock();
        const bool needs_lease = kCodyWifiRetry && s_status.connected && s_connect_requested &&
            !s_provisioning_owns_connection && !s_factory_reset_sealed.load(std::memory_order_acquire);
        s_status.ip_acquired = false;
        s_status.ip_address[0] = '\0';
        s_status.netmask[0] = '\0';
        s_status.gateway[0] = '\0';
        if (!s_factory_reset_sealed.load(std::memory_order_acquire)) {
            s_status.last_error = s_connect_requested ? ESP_ERR_WIFI_CONN : ESP_OK;
        }
        ++s_status.event_sequence;
        wifi_unlock();
        publish_snapshot();
        ESP_LOGW(TAG, "DHCP lease lost");
        if (needs_lease) {
            const esp_err_t retry_error = schedule_reconnect(WIFI_RECONNECT_MAX_MS);
            if (retry_error != ESP_OK) {
                ESP_LOGE(TAG, "Wi-Fi retry after lease loss could not be scheduled (%s)",
                    esp_err_to_name(retry_error));
            }
        }
    }
}

esp_err_t initialize_nvs()
{
    const esp_err_t error = nvs_flash_init();
    if (error != ESP_OK) {
        ESP_LOGE(
            TAG,
            "NVS initialization failed; explicit recovery required (%s)",
            esp_err_to_name(error)
        );
    }
    return error;
}

}  // namespace

// No parameters: starts only outside an explicitly sealed factory-reset lifecycle.
// Exception: Returns original driver/init failures or INVALID_STATE after reset admission.
static esp_err_t wifi_init_impl(void)
{
    if (s_factory_reset_sealed.load(std::memory_order_acquire)) {
        ESP_LOGE(TAG, "Wi-Fi initialization rejected after factory-reset admission (%s)",
            esp_err_to_name(ESP_ERR_INVALID_STATE));
        record_error(ESP_ERR_INVALID_STATE);
        return ESP_ERR_INVALID_STATE;
    }
    if (s_initialized) {
        wifi_lock();
        const esp_err_t result = s_initialization_result;
        wifi_unlock();
        return result;
    }
    if (s_ip_event_instance != nullptr ||
        s_wifi_event_instance != nullptr ||
        s_driver_initialized ||
        s_driver_started ||
        s_station_netif != nullptr) {
        const esp_err_t residual_error =
            s_initialization_result != ESP_OK
                ? s_initialization_result
                : ESP_ERR_INVALID_STATE;
        ESP_LOGE(
            TAG,
            "Wi-Fi initialization retry rejected after incomplete cleanup "
            "(%s)",
            esp_err_to_name(residual_error)
        );
        return residual_error;
    }

    if (ensure_wifi_state_lock() == nullptr) {
        return ESP_ERR_NO_MEM;
    }
    if (s_reconnect_timer == nullptr) {
        s_reconnect_timer = xTimerCreateStatic(
            "LUNASHELL_wifi_retry",
            pdMS_TO_TICKS(WIFI_RECONNECT_INITIAL_MS),
            pdFALSE,
            nullptr,
            reconnect_timer_callback,
            &s_reconnect_timer_storage
        );
    }
    if (s_reconnect_timer == nullptr) {
        return ESP_ERR_NO_MEM;
    }

    std::memset(&s_status, 0, sizeof(s_status));
    s_status.last_error = ESP_OK;

    esp_err_t error = initialize_nvs();
    if (error != ESP_OK) {
        goto fail;
    }
    error = esp_netif_init();
    if (error != ESP_OK && error != ESP_ERR_INVALID_STATE) {
        goto fail;
    }
    error = esp_event_loop_create_default();
    if (error != ESP_OK && error != ESP_ERR_INVALID_STATE) {
        goto fail;
    }
    s_station_netif = esp_netif_create_default_wifi_sta();
    if (s_station_netif == nullptr) {
        error = ESP_ERR_NO_MEM;
        goto fail;
    }

    {
        wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
        config.nvs_enable = 1;
        error = esp_wifi_init(&config);
    }
    if (error != ESP_OK) {
        goto fail;
    }
    s_driver_initialized = true;
    error = esp_event_handler_instance_register(
        WIFI_EVENT,
        ESP_EVENT_ANY_ID,
        wifi_event_handler,
        nullptr,
        &s_wifi_event_instance
    );
    if (error != ESP_OK) {
        goto fail;
    }
    error = esp_event_handler_instance_register(
        IP_EVENT,
        ESP_EVENT_ANY_ID,
        wifi_event_handler,
        nullptr,
        &s_ip_event_instance
    );
    if (error != ESP_OK) {
        goto fail;
    }
    error = esp_wifi_set_storage(WIFI_STORAGE_FLASH);
    if (error != ESP_OK) {
        goto fail;
    }
    error = esp_wifi_set_mode(WIFI_MODE_STA);
    if (error != ESP_OK) {
        goto fail;
    }
    error = esp_wifi_start();
    if (error != ESP_OK) {
        goto fail;
    }
    s_driver_started = true;
    error = esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
    if (error != ESP_OK) {
        goto fail;
    }
    ESP_LOGI(TAG, "Wi-Fi power save: native minimum-modem mode enabled");

    {
        uint8_t mac[6] = {};
        wifi_config_t stored = {};
        error = esp_read_mac(mac, ESP_MAC_WIFI_STA);
        if (error != ESP_OK) {
            ESP_LOGE(TAG, "Reading Wi-Fi MAC failed (%s)", esp_err_to_name(error));
            goto fail;
        }
        std::snprintf(
            s_status.mac_address,
            sizeof(s_status.mac_address),
            "%02X:%02X:%02X:%02X:%02X:%02X",
            mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]
        );
        const esp_err_t stored_result = esp_wifi_get_config(WIFI_IF_STA, &stored);
        if (stored_result != ESP_OK) {
            error = stored_result;
            ESP_LOGE(
                TAG,
                "Reading persisted Wi-Fi profile failed (%s)",
                esp_err_to_name(error)
            );
            goto fail;
        }
        const bool has_profile = stored.sta.ssid[0] != '\0';

        wifi_lock();
        s_initialized = true;
        s_status.initialized = true;
        s_status.connection_state_valid = true;
        s_status.started = true;
        s_status.credentials_configured = has_profile;
        s_status.connect_requested = has_profile;
        s_connect_requested = has_profile;
        s_initialization_result = ESP_OK;
        if (has_profile) {
            copy_ssid(s_status.ssid, sizeof(s_status.ssid), stored.sta.ssid, sizeof(stored.sta.ssid));
        }
        ++s_status.event_sequence;
        wifi_unlock();
        publish_snapshot();

        ESP_LOGI(TAG, "Station lifecycle ready: MAC=%s profile=%s",
                 s_status.mac_address, has_profile ? s_status.ssid : "not-configured");
        if (has_profile) {
            wifi_lock();
            ++s_status.connect_attempt_count;
            wifi_unlock();
            error = start_station_connection();
            if (error != ESP_OK) {
                wifi_lock();
                s_initialization_result = error;
                wifi_unlock();
                record_error(error);
                if (kCodyWifiRetry) {
                    const esp_err_t retry_error = schedule_reconnect(WIFI_RECONNECT_MAX_MS);
                    if (retry_error != ESP_OK) {
                        ESP_LOGE(TAG, "Saved Wi-Fi retry could not be scheduled (%s)", esp_err_to_name(retry_error));
                    }
                }
                return error;
            }
            // Publish the accepted attempt even before an association event arrives.
            return publish_snapshot();
        }
    }
    return ESP_OK;

fail:
    if (s_driver_started) {
        const esp_err_t cleanup_error = esp_wifi_stop();
        if (cleanup_error != ESP_OK) {
            abort_incomplete_cleanup("Wi-Fi driver stop", cleanup_error);
        }
        s_driver_started = false;
    }
    // A successful driver stop is an explicit cancellation boundary for an
    // asynchronous scan. SCAN_DONE may already have claimed the watch; the
    // helper makes ownership single-use across the stop task and event loop.
    const esp_err_t scan_watch_error = finish_scan_watch_if_active(ESP_OK);
    if (scan_watch_error != ESP_OK) {
        abort_incomplete_cleanup("Wi-Fi scan watchdog cleanup", scan_watch_error);
    }
    if (s_ip_event_instance != nullptr) {
        const esp_err_t cleanup_error =
            esp_event_handler_instance_unregister(
                IP_EVENT,
                ESP_EVENT_ANY_ID,
                s_ip_event_instance
            );
        if (cleanup_error == ESP_OK) {
            s_ip_event_instance = nullptr;
        } else {
            abort_incomplete_cleanup(
                "IP event handler cleanup",
                cleanup_error
            );
        }
    }
    if (s_wifi_event_instance != nullptr) {
        const esp_err_t cleanup_error =
            esp_event_handler_instance_unregister(
                WIFI_EVENT,
                ESP_EVENT_ANY_ID,
                s_wifi_event_instance
            );
        if (cleanup_error == ESP_OK) {
            s_wifi_event_instance = nullptr;
        } else {
            abort_incomplete_cleanup(
                "Wi-Fi event handler cleanup",
                cleanup_error
            );
        }
    }
    if (s_driver_initialized) {
        const esp_err_t cleanup_error = esp_wifi_deinit();
        if (cleanup_error == ESP_OK) {
            s_driver_initialized = false;
        } else {
            abort_incomplete_cleanup(
                "Wi-Fi driver cleanup",
                cleanup_error
            );
        }
    }
    if (s_station_netif != nullptr) {
        esp_netif_destroy_default_wifi(s_station_netif);
        s_station_netif = nullptr;
    }
    wifi_lock();
    s_initialized = false;
    s_status.initialized = false;
    s_status.started = false;
    s_status.last_error = error;
    s_initialization_result = error;
    ++s_status.event_sequence;
    wifi_unlock();
    publish_snapshot();
    ESP_LOGE(TAG, "Station lifecycle failed: %s", esp_err_to_name(error));
    return error;
}

// No parameters: ordinary stop cannot consume the initialized driver retained for factory retry.
// Exception: Returns the actual cleanup error or sealed-reset admission failure.
static esp_err_t wifi_stop_impl(void)
{
    if (s_factory_reset_sealed.load(std::memory_order_acquire)) {
        ESP_LOGE(TAG, "Ordinary Wi-Fi stop rejected after factory-reset admission (%s)",
            esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    if (s_provisioning_owns_connection) {
        ESP_LOGE(TAG, "Wi-Fi stop requires provisioning cleanup first (%s)",
                 esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    if (!s_initialized &&
        s_ip_event_instance == nullptr &&
        s_wifi_event_instance == nullptr &&
        !s_driver_initialized &&
        !s_driver_started &&
        s_station_netif == nullptr) {
        return ESP_OK;
    }

    const esp_err_t reconnect_error = cancel_reconnect(true, true);
    if (reconnect_error != ESP_OK) {
        ESP_LOGE(
            TAG,
            "Wi-Fi stop rejected because reconnect cancellation failed (%s)",
            esp_err_to_name(reconnect_error)
        );
        record_error(reconnect_error);
        return reconnect_error;
    }

    if (s_driver_started) {
        const esp_err_t cleanup_error = esp_wifi_stop();
        if (cleanup_error != ESP_OK) {
            abort_incomplete_cleanup("Wi-Fi driver stop", cleanup_error);
        }
        s_driver_started = false;
    }
    // A successful driver stop is an explicit cancellation boundary for an
    // asynchronous scan. SCAN_DONE may already have claimed the watch; the
    // helper makes ownership single-use across the stop task and event loop.
    const esp_err_t scan_watch_error = finish_scan_watch_if_active(ESP_OK);
    if (scan_watch_error != ESP_OK) {
        abort_incomplete_cleanup("Wi-Fi scan watchdog cleanup", scan_watch_error);
    }
    if (s_ip_event_instance != nullptr) {
        const esp_err_t cleanup_error =
            esp_event_handler_instance_unregister(
                IP_EVENT,
                ESP_EVENT_ANY_ID,
                s_ip_event_instance
            );
        if (cleanup_error != ESP_OK) {
            abort_incomplete_cleanup(
                "IP event handler cleanup",
                cleanup_error
            );
        }
        s_ip_event_instance = nullptr;
    }
    if (s_wifi_event_instance != nullptr) {
        const esp_err_t cleanup_error =
            esp_event_handler_instance_unregister(
                WIFI_EVENT,
                ESP_EVENT_ANY_ID,
                s_wifi_event_instance
            );
        if (cleanup_error != ESP_OK) {
            abort_incomplete_cleanup(
                "Wi-Fi event handler cleanup",
                cleanup_error
            );
        }
        s_wifi_event_instance = nullptr;
    }
    if (s_driver_initialized) {
        const esp_err_t cleanup_error = esp_wifi_deinit();
        if (cleanup_error != ESP_OK) {
            abort_incomplete_cleanup("Wi-Fi driver cleanup", cleanup_error);
        }
        s_driver_initialized = false;
    }
    if (s_station_netif != nullptr) {
        esp_netif_destroy_default_wifi(s_station_netif);
        s_station_netif = nullptr;
    }

    wifi_lock();
    const uint32_t next_sequence = s_status.event_sequence + 1U;
    std::memset(&s_status, 0, sizeof(s_status));
    s_status.last_error = ESP_ERR_INVALID_STATE;
    s_status.event_sequence = next_sequence;
    s_initialized = false;
    s_initialization_result = ESP_ERR_INVALID_STATE;
    s_network_count = 0;
    s_scan_snapshot.state = LUNASHELL::WifiScanState::Unavailable;
    s_scan_snapshot.error = ESP_ERR_INVALID_STATE;
    s_scan_snapshot.count = 0;
    s_scan_snapshot.completed_at_us = esp_timer_get_time();
    ++s_scan_snapshot.revision;
    wifi_unlock();
    publish_snapshot();
    (void)publish_scan_snapshot();
    ESP_LOGI(TAG, "Wi-Fi station lifecycle stopped by explicit user action");
    return ESP_OK;
}

// No parameters: retire an old association or in-flight connection attempt.
// Exception: Returns the original disconnect error or an actual event timeout.
static esp_err_t disconnect_for_selected_profile()
{
    wifi_lock();
    const bool idle = s_station_activity == StationActivity::Idle;
    const uint32_t disconnect_baseline = s_status.disconnect_count;
    wifi_unlock();
    if (idle) return ESP_OK;
    const esp_err_t error = esp_wifi_disconnect();
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "Disconnect before selected Wi-Fi profile failed (%s)", esp_err_to_name(error));
        return error;
    }
    const int64_t deadline_us = esp_timer_get_time() + 4000000LL;
    while (esp_timer_get_time() < deadline_us) {
        wifi_lock();
        const bool retired = s_station_activity == StationActivity::Idle &&
            s_status.disconnect_count != disconnect_baseline;
        wifi_unlock();
        if (retired) return ESP_OK;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    ESP_LOGE(TAG, "Disconnect before selected Wi-Fi profile timed out (%s)", esp_err_to_name(ESP_ERR_TIMEOUT));
    return ESP_ERR_TIMEOUT;
}

// ssid: Explicit network name, validated before touching driver configuration.
// password: Network secret; null means an open network, never logged.
// persist: Whether ESP-IDF must write the selected profile to NVS.
// selection: Optional exact scan result; null preserves the existing general connection behavior.
// Exception: Returns original lifecycle/storage/driver errors, including sealed-reset rejection.
static esp_err_t wifi_connect_impl(
    const char *ssid,
    const char *password,
    bool persist,
    const LUNASHELL_wifi_selection_t *selection
)
{
    if (!s_initialized || s_provisioning_owns_connection || s_factory_reset_sealed.load(std::memory_order_acquire)) {
        ESP_LOGE(TAG, "Wi-Fi connect rejected during inactive/provisioning/factory-reset lifecycle (%s)",
                 esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    wifi_lock();
    const bool scanning = s_status.scanning;
    wifi_unlock();
    if (scanning) return ESP_ERR_INVALID_STATE;
    if (ssid == nullptr || ssid[0] == '\0' || std::strlen(ssid) > LUNASHELL_WIFI_SSID_MAX_LEN) {
        return ESP_ERR_INVALID_ARG;
    }
    const char *safe_password = password != nullptr ? password : "";
    const size_t ssid_length = std::strlen(ssid);
    const size_t password_length = std::strlen(safe_password);
    if (password_length > 64) {
        return ESP_ERR_INVALID_ARG;
    }
    wifi_auth_mode_t minimum_auth = safe_password[0] == '\0' ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;
    if (selection != nullptr) {
        bool nonzero_bssid = false;
        for (uint8_t octet : selection->bssid) nonzero_bssid = nonzero_bssid || octet != 0;
        if (!nonzero_bssid || (selection->bssid[0] & 1U) != 0) return ESP_ERR_INVALID_ARG;
        switch (selection->security) {
        case LUNASHELL_WIFI_SELECTED_OPEN:
            if (password_length != 0) return ESP_ERR_INVALID_ARG;
            minimum_auth = WIFI_AUTH_OPEN;
            break;
        case LUNASHELL_WIFI_SELECTED_WPA2:
        case LUNASHELL_WIFI_SELECTED_WPA2_WPA3:
            if (password_length < 8) return ESP_ERR_INVALID_ARG;
            minimum_auth = WIFI_AUTH_WPA2_PSK;
            break;
        case LUNASHELL_WIFI_SELECTED_WPA3:
            if (password_length < 8 || password_length > 63) return ESP_ERR_INVALID_ARG;
            minimum_auth = WIFI_AUTH_WPA3_PSK;
            break;
        default:
            return ESP_ERR_INVALID_ARG;
        }
        if (password_length == 64) {
            for (size_t index = 0; index < password_length; ++index) {
                const char c = safe_password[index];
                if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
                    return ESP_ERR_INVALID_ARG;
            }
        }
    }

    wifi_config_t config = {};
    // SDK fields have exact byte capacities, so strlcpy would silently drop
    // the last byte of a full-length SSID or 64-byte PSK.
    std::memcpy(config.sta.ssid, ssid, ssid_length);
    std::memcpy(config.sta.password, safe_password, password_length);
    config.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;
    config.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
    config.sta.threshold.authmode = minimum_auth;
    if (selection != nullptr) {
        config.sta.bssid_set = true;
        std::memcpy(config.sta.bssid, selection->bssid, sizeof(config.sta.bssid));
    }

    // Clear the old intent until its disconnect event retires; otherwise that
    // event could race the selected profile and schedule an unwanted reconnect.
    esp_err_t error = cancel_reconnect(selection != nullptr, selection != nullptr);
    if (error == ESP_OK && selection != nullptr) error = disconnect_for_selected_profile();
    if (error != ESP_OK) {
        volatile uint8_t *secret = config.sta.password;
        for (size_t index = 0; index < sizeof(config.sta.password); ++index) secret[index] = 0;
        record_error(error);
        return error;
    }
    error = esp_wifi_set_storage(
        persist ? WIFI_STORAGE_FLASH : WIFI_STORAGE_RAM
    );
    if (error == ESP_OK) {
        error = esp_wifi_set_config(WIFI_IF_STA, &config);
    }
    volatile uint8_t *secret = config.sta.password;
    for (size_t index = 0; index < sizeof(config.sta.password); ++index) secret[index] = 0;
    if (error != ESP_OK) {
        record_error(error);
        return error;
    }

    wifi_lock();
    s_connect_requested = true;
    s_status.credentials_configured = true;
    s_status.connect_requested = true;
    s_status.connected = false;
    s_status.ip_acquired = false;
    s_status.bssid_valid = false;
    s_status.last_disconnect_reason = 0;
    strlcpy(s_status.ssid, ssid, sizeof(s_status.ssid));
    ++s_status.connect_attempt_count;
    s_status.last_error = ESP_OK;
    ++s_status.event_sequence;
    wifi_unlock();
    publish_snapshot();

    ESP_LOGI(TAG, "Connecting to SSID=%s, persistence=%s", ssid, persist ? "NVS" : "RAM");
    error = start_station_connection();
    if (error != ESP_OK && (kCodyWifiRetry || error == ESP_ERR_WIFI_STATE)) {
        record_error(error);
        const esp_err_t schedule_error = schedule_reconnect(
            kCodyWifiRetry ? WIFI_RECONNECT_MAX_MS : WIFI_RECONNECT_INITIAL_MS);
        if (schedule_error != ESP_OK) {
            ESP_LOGE(
                TAG,
                "Initial retry could not be scheduled (%s)",
                esp_err_to_name(schedule_error)
            );
        }
        return error;
    }
    record_error(error);
    return error;
}

// Called only after the Wi-Fi lifecycle lock is held by a legitimate owner.
static esp_err_t wifi_disconnect_owned_impl(void)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t aggregate = cancel_reconnect(true, false);
    wifi_lock();
    s_status.connected = false;
    s_status.ip_acquired = false;
    s_status.rssi = 0;
    s_status.rssi_valid = false;
    s_status.channel = 0;
    s_status.ip_address[0] = '\0';
    s_status.netmask[0] = '\0';
    s_status.gateway[0] = '\0';
    ++s_status.event_sequence;
    s_consecutive_disconnects = 0;
    wifi_unlock();
    publish_snapshot();

    const esp_err_t disconnect_error = esp_wifi_disconnect();
    if (aggregate == ESP_OK && disconnect_error != ESP_OK) {
        aggregate = disconnect_error;
    }
    record_error(aggregate);
    return aggregate;
}

// No parameters: scan admission shares provisioning and explicit factory-reset ownership.
// Exception: Returns the actual lifecycle, scan or watchdog failure.
static esp_err_t wifi_start_scan_impl(void)
{
    if (s_provisioning_owns_connection || s_factory_reset_sealed.load(std::memory_order_acquire)) {
        ESP_LOGE(TAG, "Wi-Fi scan rejected during provisioning/factory-reset lifecycle (%s)",
                 esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    wifi_lock();
    if (s_status.scanning) {
        wifi_unlock();
        ESP_LOGE(TAG, "Wi-Fi scan rejected: a scan is already active");
        record_error(ESP_ERR_INVALID_STATE);
        return ESP_ERR_INVALID_STATE;
    }
    s_status.scanning = true;
    ++s_scan_snapshot.generation;
    ++s_scan_snapshot.revision;
    s_scan_snapshot.state = LUNASHELL::WifiScanState::Scanning;
    s_scan_snapshot.error = ESP_OK;
    s_scan_snapshot.completed_at_us = 0;
    s_scan_snapshot.count = 0;
    ++s_status.event_sequence;
    wifi_unlock();
    publish_snapshot();
    (void)publish_scan_snapshot();

    const esp_err_t watch_error = LUNASHELL_liveness_watch_begin(
        LUNASHELL_LIVENESS_WIFI_SCAN
    );
    if (watch_error != ESP_OK) {
        wifi_lock();
        s_status.scanning = false;
        fail_scan_locked(watch_error);
        wifi_unlock();
        record_error(watch_error);
        (void)publish_scan_snapshot();
        return watch_error;
    }
    wifi_lock();
    s_scan_watch_active = true;
    wifi_unlock();

    wifi_scan_config_t config = {};
    config.show_hidden = true;
    log_scan_heap_checkpoint("before-scan");
    const esp_err_t error = esp_wifi_scan_start(&config, false);
    if (error != ESP_OK) {
        (void)finish_scan_watch_if_active(error);
        wifi_lock();
        s_status.scanning = false;
        fail_scan_locked(error);
        wifi_unlock();
        record_error(error);
        (void)publish_scan_snapshot();
    } else {
        ESP_LOGI(TAG, "Asynchronous scan started");
    }
    log_scan_heap_checkpoint(
        error == ESP_OK ? "scan-started" : "scan-start-failed"
    );
    return error;
}

extern "C" size_t LUNASHELL_wifi_get_networks(LUNASHELL_wifi_network_t *networks, size_t capacity)
{
    wifi_lock();
    const size_t count = s_network_count < capacity ? s_network_count : capacity;
    if (networks != nullptr && count > 0) {
        std::memcpy(networks, s_networks, count * sizeof(LUNASHELL_wifi_network_t));
    }
    wifi_unlock();
    return count;
}

// No parameters: only this network owner reads the SDK's associated access point.
// Exception: Returns original lifecycle/read/publication errors; a changed event retires this attempt.
extern "C" esp_err_t LUNASHELL_wifi_refresh_signal(void)
{
    const esp_err_t lock_error = wifi_lifecycle_lock("signal refresh");
    if (lock_error != ESP_OK) {
        wifi_lock();
        s_status.rssi_valid = false;
        s_status.rssi_error = lock_error;
        wifi_unlock();
        // Publication logs any secondary error; the original admission cause wins.
        (void)publish_snapshot();
        return lock_error;
    }
    WifiLifecycleGuard lifecycle_guard;
    wifi_lock();
    const bool online = s_initialized && s_status.started && s_status.connected &&
        s_status.ip_acquired && !s_factory_reset_sealed.load(std::memory_order_acquire);
    const uint32_t observed_sequence = s_status.event_sequence;
    wifi_unlock();
    if (!online) {
        // Connectivity remains event-owned; no synthetic signal sample is published.
        return ESP_OK;
    }
    wifi_ap_record_t access_point{};
    esp_err_t error = esp_wifi_sta_get_ap_info(&access_point);
    const int64_t sampled_at_us = esp_timer_get_time();
    if (error == ESP_OK && access_point.rssi >= 0) {
        error = ESP_ERR_INVALID_RESPONSE;
        ESP_LOGE(TAG, "Wi-Fi signal RSSI=%d rejected (%s)",
            static_cast<int>(access_point.rssi), esp_err_to_name(error));
    }
    wifi_lock();
    if (s_status.event_sequence != observed_sequence || !s_status.connected ||
        !s_status.ip_acquired) {
        // A concurrent disconnect/reassociation owns newer truth than this SDK read.
        wifi_unlock();
        return ESP_ERR_INVALID_STATE;
    }
    s_status.rssi_valid = error == ESP_OK;
    s_status.rssi_error = error;
    if (error == ESP_OK) {
        s_status.rssi = access_point.rssi;
        s_status.channel = access_point.primary;
        s_status.rssi_sampled_at_us = sampled_at_us;
    }
    wifi_unlock();
    const esp_err_t publication_error = publish_snapshot();
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi signal refresh failed (%s)", esp_err_to_name(error));
    }
    return error != ESP_OK ? error : publication_error;
}

// status: Receives the retained network-owner state; this accessor does not read hardware.
extern "C" void LUNASHELL_wifi_get_status(LUNASHELL_wifi_status_t *status)
{
    if (status == nullptr) {
        return;
    }
    wifi_lock();
    *status = s_status;
    status->rssi_valid = status->rssi_valid && status->connected && status->ip_acquired;
    wifi_unlock();
}

// No parameters: caller holds the lifecycle lock on an internal-stack orchestrator.
// Exception: Returns the original stop/storage/restore/readback error; never deinitializes before retry.
static esp_err_t wifi_factory_reset_impl(void)
{
    if (!s_driver_initialized) {
        return ESP_ERR_WIFI_NOT_INIT;
    }
    if (s_provisioning_owns_connection) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_driver_started) {
        const esp_err_t error = esp_wifi_stop();
        if (error != ESP_OK) {
            return error;
        }
        s_driver_started = false;
        wifi_lock();
        s_status.started = false;
        s_status.connected = false;
        s_status.ip_acquired = false;
        s_status.scanning = false;
        s_status.ip_address[0] = '\0';
        s_status.netmask[0] = '\0';
        s_status.gateway[0] = '\0';
        ++s_status.event_sequence;
        wifi_unlock();
        publish_snapshot();
    }
    esp_err_t error = finish_scan_watch_if_active(ESP_OK);
    if (error == ESP_OK) {
        error = esp_wifi_set_storage(WIFI_STORAGE_FLASH);
    }
    if (error == ESP_OK) {
        error = esp_wifi_restore();
    }
    wifi_config_t readback{};
    if (error == ESP_OK) {
        error = esp_wifi_get_config(WIFI_IF_STA, &readback);
    }
    if (error != ESP_OK) {
        std::memset(&readback, 0, sizeof(readback));
        return error;
    }
    bool credentials_empty = true;
    for (uint8_t byte : readback.sta.ssid) {
        credentials_empty = credentials_empty && byte == 0;
    }
    for (uint8_t byte : readback.sta.password) {
        credentials_empty = credentials_empty && byte == 0;
    }
    std::memset(&readback, 0, sizeof(readback));
    if (!credentials_empty) {
        return ESP_ERR_INVALID_RESPONSE;
    }
    wifi_lock();
    s_status.credentials_configured = false;
    s_status.connect_requested = false;
    s_status.ssid[0] = '\0';
    s_status.last_error = ESP_OK;
    s_network_count = 0;
    ++s_status.event_sequence;
    wifi_unlock();
    publish_snapshot();
    ESP_LOGI(TAG, "Factory reset verified empty station credentials after persistent Wi-Fi restore");
    return ESP_OK;
}

static esp_err_t run_watched_wifi_operation(
    const char *operation_name,
    esp_err_t (*operation)(void)
)
{
    const esp_err_t lifecycle_error = wifi_lifecycle_lock(operation_name);
    if (lifecycle_error != ESP_OK) {
        return lifecycle_error;
    }
    WifiLifecycleGuard lifecycle_guard;

    const esp_err_t watch_error = LUNASHELL_liveness_watch_begin(
        LUNASHELL_LIVENESS_WIFI
    );
    if (watch_error != ESP_OK) {
        ESP_LOGE(
            TAG,
            "Wi-Fi %s watchdog start failed (%s)",
            operation_name,
            esp_err_to_name(watch_error)
        );
        return watch_error;
    }
    const esp_err_t operation_result = operation();
    return LUNASHELL_liveness_watch_end(
        LUNASHELL_LIVENESS_WIFI,
        operation_result
    );
}

extern "C" esp_err_t LUNASHELL_wifi_init(void)
{
    return run_watched_wifi_operation("initialization", wifi_init_impl);
}

extern "C" esp_err_t LUNASHELL_wifi_stop(void)
{
    return run_watched_wifi_operation("stop", wifi_stop_impl);
}

// No parameters: wake orchestration requests an earlier existing reconnect.
// Exception: Returns and publishes original lifecycle/timer errors; inactive intent is a no-op.
extern "C" esp_err_t LUNASHELL_wifi_expedite_reconnect(void)
{
    const esp_err_t lock_error = wifi_lifecycle_lock("wake reconnect");
    if (lock_error != ESP_OK) {
        record_error(lock_error);
        return lock_error;
    }
    WifiLifecycleGuard lifecycle_guard;
    wifi_lock();
    if (!s_initialized || !s_driver_started || !s_status.started ||
        !s_connect_requested || s_status.connected || s_status.scanning ||
        s_provisioning_owns_connection ||
        s_factory_reset_sealed.load(std::memory_order_acquire) ||
        !s_status.reconnect_pending) {
        wifi_unlock();
        return ESP_OK;
    }
    const TickType_t now = xTaskGetTickCount();
    const TickType_t elapsed = now - s_reconnect_scheduled_tick;
    const TickType_t period = pdMS_TO_TICKS(s_status.reconnect_delay_ms);
    const TickType_t wake_delay = pdMS_TO_TICKS(WIFI_RECONNECT_INITIAL_MS);
    // Leave imminent or already-expired callbacks alone. In particular, do
    // not restart an expired one-shot while its callback is in flight.
    if (elapsed >= period || period - elapsed <= wake_delay) {
        wifi_unlock();
        return ESP_OK;
    }
    const esp_err_t error = s_reconnect_timer == nullptr
        ? ESP_ERR_INVALID_STATE
        : (xTimerChangePeriod(s_reconnect_timer, wake_delay, 0) == pdPASS
            ? ESP_OK : ESP_ERR_TIMEOUT);
    if (error == ESP_OK) {
        s_reconnect_scheduled_tick = now;
        s_status.reconnect_delay_ms = WIFI_RECONNECT_INITIAL_MS;
    } else {
        // Keep the previous pending deadline after a rejected timer command.
        s_status.last_error = error;
    }
    ++s_status.event_sequence;
    wifi_unlock();
    publish_snapshot();
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "Wake retry failed (%s)", esp_err_to_name(error));
    }
    return error;
}

// No parameters: explicit factory-reset orchestration must call from an internal-stack worker.
// Exception: Returns every original cleanup/driver/readback failure and publishes it canonically.
extern "C" esp_err_t LUNASHELL_wifi_reset_for_factory(void)
{
    esp_err_t error = wifi_lifecycle_lock("factory-reset admission");
    if (error != ESP_OK) {
        record_error(error);
        return error;
    }
    {
        WifiLifecycleGuard lifecycle_guard;
        s_factory_reset_sealed.store(true, std::memory_order_release);
        wifi_lock();
        s_scan_snapshot.state = LUNASHELL::WifiScanState::Unavailable;
        s_scan_snapshot.error = ESP_ERR_INVALID_STATE;
        s_scan_snapshot.count = 0;
        s_scan_snapshot.completed_at_us = esp_timer_get_time();
        ++s_scan_snapshot.revision;
        wifi_unlock();
        (void)publish_scan_snapshot();
        error = s_driver_initialized ? cancel_reconnect(true, false) : ESP_ERR_WIFI_NOT_INIT;
    }
    // Provisioning stop/deinit can synchronously hand ownership back to Wi-Fi.
    // Never hold the Wi-Fi lifecycle lock while the provisioning owner waits.
#if CONFIG_LUNASHELL_BUILD_ENABLE_PROVISIONING
    if (error == ESP_OK && LUNASHELL_provisioning_initialized()) {
        error = LUNASHELL_provisioning_stop();
        if (error == ESP_OK) {
            error = LUNASHELL_provisioning_deinit_for_ble();
        }
    }
#endif
    if (error == ESP_OK) {
        error = run_watched_wifi_operation("factory reset", wifi_factory_reset_impl);
    }
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "Factory reset Wi-Fi cleanup/restore/readback failed; reboot rejected (%s)",
            esp_err_to_name(error));
        record_error(error);
    }
    return error;
}

// ssid: Explicit network name retained by the caller until the operation returns.
// password: Caller-owned secret, never logged.
// persist: Whether the driver should store the profile.
// selection: Optional exact AP identity and minimum security.
// Exception: Preserves lifecycle, watchdog and network-owner errors.
static esp_err_t connect_profile(
    const char *ssid,
    const char *password,
    bool persist,
    const LUNASHELL_wifi_selection_t *selection
)
{
    const esp_err_t lifecycle_error = wifi_lifecycle_lock("connect");
    if (lifecycle_error != ESP_OK) {
        return lifecycle_error;
    }
    WifiLifecycleGuard lifecycle_guard;

    const esp_err_t watch_error = LUNASHELL_liveness_watch_begin(
        LUNASHELL_LIVENESS_WIFI
    );
    if (watch_error != ESP_OK) {
        ESP_LOGE(
            TAG,
            "Wi-Fi connect watchdog start failed (%s)",
            esp_err_to_name(watch_error)
        );
        return watch_error;
    }
    const esp_err_t operation_result =
        wifi_connect_impl(ssid, password, persist, selection);
    return LUNASHELL_liveness_watch_end(
        LUNASHELL_LIVENESS_WIFI,
        operation_result
    );
}

// ssid: Requested network name.
// password: Caller-owned secret, never logged.
// persist: Whether to store the profile in NVS.
// Exception: Preserves the network owner's original operation error.
extern "C" esp_err_t LUNASHELL_wifi_connect(const char *ssid, const char *password, bool persist)
{
    return connect_profile(ssid, password, persist, nullptr);
}

// ssid: Requested network name.
// password: Caller-owned secret, never logged.
// persist: Whether to store the exact selected AP profile in NVS.
// selection: Required BSSID and minimum selected security.
// Exception: Rejects a missing selection and preserves network-owner errors.
extern "C" esp_err_t LUNASHELL_wifi_connect_selected(const char *ssid, const char *password,
    bool persist, const LUNASHELL_wifi_selection_t *selection)
{
    if (selection == nullptr) return ESP_ERR_INVALID_ARG;
    return connect_profile(ssid, password, persist, selection);
}

static esp_err_t wifi_disconnect_impl()
{
    if (s_provisioning_owns_connection) {
        ESP_LOGE(TAG, "Wi-Fi disconnect requires provisioning cancellation first (%s)",
                 esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    return wifi_disconnect_owned_impl();
}

extern "C" esp_err_t LUNASHELL_wifi_disconnect(void)
{
    return run_watched_wifi_operation("disconnect", wifi_disconnect_impl);
}

extern "C" esp_err_t LUNASHELL_wifi_start_scan(void)
{
    return run_watched_wifi_operation("scan", wifi_start_scan_impl);
}

namespace LUNASHELL::wifi_provisioning {

// No parameters: provisioning takes over after any local scan has retired.
// Exception: Returns lifecycle/disconnection errors without allowing new credential writes.
esp_err_t begin()
{
    const esp_err_t lock_error = wifi_lifecycle_lock("provisioning begin");
    if (lock_error != ESP_OK) {
        return lock_error;
    }
    WifiLifecycleGuard lifecycle_guard;
    wifi_lock();
    const bool ready = s_initialized && s_status.started &&
        !s_factory_reset_sealed.load(std::memory_order_acquire);
    const bool already_owned = s_provisioning_owns_connection;
    const bool scanning = s_status.scanning;
    const bool disconnect = s_connect_requested || s_status.connected;
    wifi_unlock();
    if (!ready || already_owned || scanning) {
        ESP_LOGE(TAG, "Provisioning Wi-Fi ownership rejected (ready=%d owned=%d local_scan=%d, %s)",
                 ready, already_owned, scanning, esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    const esp_err_t error = disconnect
        ? wifi_disconnect_owned_impl()
        : cancel_reconnect(true, false);
    if (error != ESP_OK) {
        return error;
    }
    wifi_lock();
    s_provisioning_owns_connection = true;
    wifi_unlock();
    return ESP_OK;
}

// ssid: Credential-event bytes published after the SDK accepted configuration.
// ssid_capacity: Exact source array capacity; an SSID need not be null terminated.
// Exception: Returns original validation/lifecycle errors; reset admission never adopts new credentials.
esp_err_t credentialsReceived(const uint8_t *ssid, size_t ssid_capacity)
{
    if (ssid == nullptr || ssid_capacity != LUNASHELL_WIFI_SSID_MAX_LEN || ssid[0] == 0) {
        ESP_LOGE(TAG, "Provisioning credential event rejected (%s)",
                 esp_err_to_name(ESP_ERR_INVALID_ARG));
        return ESP_ERR_INVALID_ARG;
    }
    wifi_lock();
    if (!s_initialized || !s_status.started || !s_provisioning_owns_connection ||
        s_factory_reset_sealed.load(std::memory_order_acquire)) {
        wifi_unlock();
        ESP_LOGE(TAG, "Provisioning credentials arrived without Wi-Fi ownership (%s)",
                 esp_err_to_name(ESP_ERR_INVALID_STATE));
        return ESP_ERR_INVALID_STATE;
    }
    // The manager already persisted the profile and scheduled its connect.
    // Adopt only the intent so the normal Wi-Fi owner accepts the ensuing IP.
    s_connect_requested = true;
    s_status.connect_requested = true;
    s_status.credentials_configured = true;
    s_station_activity = StationActivity::Connecting;
    s_status.connected = false;
    s_status.ip_acquired = false;
    s_status.ip_address[0] = '\0';
    copy_ssid(s_status.ssid, sizeof(s_status.ssid), ssid, ssid_capacity);
    s_status.last_error = ESP_OK;
    ++s_status.event_sequence;
    wifi_unlock();
    publish_snapshot();
    return ESP_OK;
}

// keep_connection: Preserve the manager's verified successful connection only.
esp_err_t end(bool keep_connection)
{
    const esp_err_t lock_error = wifi_lifecycle_lock("provisioning end");
    if (lock_error != ESP_OK) {
        return lock_error;
    }
    WifiLifecycleGuard lifecycle_guard;
    wifi_lock();
    const bool owned = s_provisioning_owns_connection;
    const bool disconnect = s_connect_requested || s_status.connected;
    const bool online = s_status.ip_acquired && s_status.last_error == ESP_OK;
    const esp_err_t observed_error = s_status.last_error;
    wifi_unlock();
    if (!owned) {
        return ESP_OK;
    }
    if (keep_connection && !online) {
        const esp_err_t error = observed_error == ESP_OK
            ? ESP_ERR_INVALID_STATE : observed_error;
        ESP_LOGE(TAG, "Provisioning handoff has no verified Wi-Fi lease (%s)",
                 esp_err_to_name(error));
        return error;
    }
    if (!keep_connection) {
        const esp_err_t error = disconnect
            ? wifi_disconnect_owned_impl()
            : cancel_reconnect(true, false);
        if (error != ESP_OK) {
            return error;
        }
    }
    wifi_lock();
    s_provisioning_owns_connection = false;
    wifi_unlock();
    publish_snapshot();
    return ESP_OK;
}

}  // namespace LUNASHELL::wifi_provisioning
