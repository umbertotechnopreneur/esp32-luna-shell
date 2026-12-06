/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once
#include <cstdint>
#include <cstddef>
#include "esp_err.h"

namespace CODY {
struct OpenAISetupIdentity {
    uint8_t certificate_der[1024]{};
    std::size_t certificate_size{};
    uint8_t private_key_der[256]{};
    std::size_t private_key_size{};
    char fingerprint[65]{};
};
// Worker only. The certificate covers the actual address encoded in the setup QR.
esp_err_t prepare_openai_setup_identity(const char *ipv4, OpenAISetupIdentity &out);
} // namespace CODY
