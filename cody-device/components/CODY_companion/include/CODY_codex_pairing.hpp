#pragma once

#include "esp_err.h"

namespace CODY {

enum class CodexPairingPhase { Idle, Requesting, AwaitingPhone, Linked, Error };

struct CodexPairingView {
    CodexPairingPhase phase = CodexPairingPhase::Idle;
    char code[20]{};
    esp_err_t error = ESP_OK;
};

#ifdef ESP_PLATFORM
// Opens the pairing worker; requests a device code only after the user chooses to connect.
esp_err_t start_codex_pairing();
// Cancels the current pending authorization. It preserves a previously linked account.
void cancel_codex_pairing();
// Starts periodic authenticated quota reads, including restoration of a persisted token.
esp_err_t start_codex_meter();
// Returns only display data. Credentials stay with the worker.
CodexPairingView read_codex_pairing();
#else
inline esp_err_t start_codex_pairing() { return ESP_ERR_NOT_SUPPORTED; }
inline void cancel_codex_pairing() {}
inline esp_err_t start_codex_meter() { return ESP_OK; }
inline CodexPairingView read_codex_pairing() { return {}; }
#endif

} // namespace CODY
