/* Copyright (c) 2026 Umberto Giacobbi */
#pragma once
#include <cstddef>
#include "esp_err.h"

namespace CODY {
inline constexpr std::size_t kOpenAICredentialCapacity = 257;
bool valid_openai_credential(const char *key);
esp_err_t store_openai_credential(const char *key);
// For the local voice client. The caller clears this buffer immediately after use.
esp_err_t read_openai_credential(char (&key)[kOpenAICredentialCapacity]);

inline constexpr std::size_t kCodexRefreshCapacity = 2048;
// token: NUL-terminated refresh token in the worker's private, wiped storage.
esp_err_t store_codex_refresh(const char (&token)[kCodexRefreshCapacity]);
// token: Receives the unwrapped refresh token. The caller wipes it after use.
esp_err_t read_codex_refresh(char (&token)[kCodexRefreshCapacity]);
} // namespace CODY
