#pragma once

#include "LUNASHELL_device_snapshot.hpp"
#include "esp_err.h"

namespace CODY {

enum class CodexPairingPhase { Idle, Requesting, AwaitingPhone, Linked, Error };
// Login attempts and usage reads have separate lifetimes. A failed replacement
// does not invalidate the previous account.
enum class CodexMeterPhase { Unlinked, Restoring, Loading, Ready, Refreshing, Failed };

struct CodexConnectionProof {
    int64_t verified_at_us = 0;
    uint32_t wifi_event_sequence = 0;
};

// wifi: Canonical station observation from DeviceSnapshotService.
// Exception: None. A signal measurement is independent of the current route.
inline bool codex_wifi_route_available(const LUNASHELL::WifiSnapshot &wifi)
{
    return wifi.health == LUNASHELL::DeviceHealth::Ready && wifi.data_valid && !wifi.data_stale &&
        wifi.last_error == ESP_OK && wifi.connection_state_valid && wifi.connected && wifi.ip_acquired &&
        wifi.ip_address[0] != '\0';
}

struct CodexPairingView {
    CodexPairingPhase phase = CodexPairingPhase::Idle;
    char code[20]{};
    esp_err_t error = ESP_OK;
    CodexMeterPhase meter = CodexMeterPhase::Unlinked;
    CodexConnectionProof connection{};

    // No parameters. Exception: None. Includes a saved login during a transient quota failure.
    bool has_login() const
    {
        return meter != CodexMeterPhase::Unlinked && meter != CodexMeterPhase::Restoring;
    }

    // wifi: Current station observation for the same route used by the HTTPS request.
    // now_us: Monotonic time after reading the view and the station observation.
    // Exception: None. A refresh may reuse only a recent verification on the same route.
    bool has_verified_connection(const LUNASHELL::WifiSnapshot &wifi, int64_t now_us) const
    {
        constexpr int64_t kConnectionLeaseUs = 70'000'000;
        return (meter == CodexMeterPhase::Ready || meter == CodexMeterPhase::Refreshing) &&
            codex_wifi_route_available(wifi) && wifi.event_sequence == connection.wifi_event_sequence &&
            connection.verified_at_us > 0 && now_us >= connection.verified_at_us &&
            now_us - connection.verified_at_us < kConnectionLeaseUs;
    }

    // No parameters. Exception: None. Reopening an active request must not issue another code.
    bool pairing_pending() const
    {
        return phase == CodexPairingPhase::Requesting || phase == CodexPairingPhase::AwaitingPhone;
    }
};

#if defined(ESP_PLATFORM) || (defined(CODY_HOST_DEVICE_RUNTIME) && CONFIG_LUNA_SHELL_CODY_STANDALONE)
// replace_existing: True only after explicit confirmation on Cody.
// Exception: Rejects an unconfirmed replacement or overlapping login.
esp_err_t start_codex_pairing(bool replace_existing);
// No parameters. Exception: Rejects an unavailable or busy session.
esp_err_t refresh_codex_meter();
// Cancels the current pending authorization. It preserves a previously linked account.
void cancel_codex_pairing();
// Starts periodic authenticated quota reads, including restoration of a persisted token.
esp_err_t start_codex_meter();
// Returns only display data. Credentials stay with the worker.
CodexPairingView read_codex_pairing();
#else
inline esp_err_t start_codex_pairing(bool) { return ESP_ERR_NOT_SUPPORTED; }
inline esp_err_t refresh_codex_meter() { return ESP_ERR_NOT_SUPPORTED; }
inline void cancel_codex_pairing() {}
inline esp_err_t start_codex_meter() { return ESP_OK; }
inline CodexPairingView read_codex_pairing() { return {}; }
#endif

} // namespace CODY
