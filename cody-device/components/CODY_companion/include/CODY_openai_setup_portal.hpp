/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once

#include <cstdint>
#include "esp_err.h"

namespace CODY {
inline constexpr unsigned kOpenAISetupPasswordLength = 6;
enum class OpenAISetupPortalState : uint8_t { Closed, Listening, AwaitingConfirmation, Saved, Expired, Failed };

struct OpenAISetupPortalSnapshot {
    OpenAISetupPortalState state = OpenAISetupPortalState::Closed;
    uint32_t session_id = 0;
    int64_t expires_at_us = 0;
    esp_err_t error = ESP_OK;
    char ip[16]{};
    char url[48]{};
    char password[kOpenAISetupPasswordLength + 1]{};
    char fingerprint[65]{};
};

// No parameters. Starts one owner-requested HTTPS session on the current Wi-Fi station address.
// Exception: Returns network, TLS identity, listener or worker admission errors.
esp_err_t start_openai_setup_portal();

// out: Nonblocking-with-respect-to-I/O copy for the physical display; no candidate credential is exposed.
void read_openai_setup_portal(OpenAISetupPortalSnapshot &out);

// session_id: Active session displayed when the physical owner pressed Confirm.
// Exception: Rejects missing, expired, replaced or disconnected sessions and propagates storage errors.
esp_err_t confirm_openai_setup_portal(uint32_t session_id);

// session_id: Session being left, or zero for the serialized UI worker cancelling its own outstanding start.
// Exception: Returns the original shutdown error. Repeated closure of the same session is harmless.
esp_err_t stop_openai_setup_portal(uint32_t session_id);
} // namespace CODY
