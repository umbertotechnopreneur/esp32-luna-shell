/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once
#include <cstddef>
#include "esp_err.h"

namespace CODY {
inline constexpr std::size_t kOpenAICredentialCapacity = 257;
bool valid_openai_credential(const char *key);
bool openai_credential_is_persistent();
esp_err_t store_openai_credential(const char *key);
// For the local voice client. The caller clears this buffer immediately after use.
esp_err_t read_openai_credential(char (&key)[kOpenAICredentialCapacity]);
} // namespace CODY
