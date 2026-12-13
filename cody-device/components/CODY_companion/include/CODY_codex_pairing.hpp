#pragma once

#include "esp_err.h"

namespace CODY {

enum class CodexPairingPhase { Idle, Requesting, AwaitingPhone, Linked, Error };
// Login attempts and usage reads have separate lifetimes. A failed replacement
// does not invalidate the previous account.
enum class CodexMeterPhase { Unlinked, Restoring, Loading, Ready, Refreshing, Failed };

struct CodexPairingView {
    CodexPairingPhase phase = CodexPairingPhase::Idle;
    char code[20]{};
    esp_err_t error = ESP_OK;
    CodexMeterPhase meter = CodexMeterPhase::Unlinked;

    // No parameters. Exception: None. Includes a saved login during a transient quota failure.
    bool has_login() const
    {
        return meter != CodexMeterPhase::Unlinked && meter != CodexMeterPhase::Restoring;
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
