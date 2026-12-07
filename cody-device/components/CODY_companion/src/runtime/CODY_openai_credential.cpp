/* Copyright (c) 2026 Umberto Giacobbi */
#include "CODY_openai_credential.hpp"
#include "LUNASHELL_settings.hpp"
#include "mbedtls/platform_util.h"
#include "sdkconfig.h"

#ifdef CONFIG_NVS_SEC_KEY_PROTECT_USING_FLASH_ENC
#include "esp_efuse.h"
#endif

#include <cstring>
#include <mutex>

namespace CODY {
namespace {
constexpr char kStorageKey[] = "voice_api_key";
char s_volatile_key[kOpenAICredentialCapacity]{};
std::mutex s_key_lock;
}

bool valid_openai_credential(const char *key)
{
    if (!key) return false;
    // Allow provider key formats to evolve. A local format check does not verify an account.
    for (std::size_t i = 0; i < kOpenAICredentialCapacity; ++i) {
        const unsigned char byte = key[i];
        if (!byte) return i > 0;
        if (byte < 33 || byte > 126) return false;
    }
    return false;
}

bool openai_credential_is_persistent()
{
#ifdef CONFIG_NVS_SEC_KEY_PROTECT_USING_FLASH_ENC
    return esp_efuse_is_flash_encryption_enabled();
#else
    return false;
#endif
}

esp_err_t store_openai_credential(const char *key)
{
    if (!valid_openai_credential(key)) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> lock(s_key_lock);
    if (!openai_credential_is_persistent()) {
        mbedtls_platform_zeroize(s_volatile_key, sizeof(s_volatile_key));
        std::memcpy(s_volatile_key, key, std::strlen(key) + 1);
        return ESP_OK;
    }
    char record[kOpenAICredentialCapacity]{};
    std::memcpy(record, key, std::strlen(key) + 1);
    const auto result = LUNASHELL::UserSettingsService::instance().setBlob(kStorageKey, record, sizeof(record));
    mbedtls_platform_zeroize(record, sizeof(record));
    return result;
}

esp_err_t read_openai_credential(char (&key)[kOpenAICredentialCapacity])
{
    std::lock_guard<std::mutex> lock(s_key_lock);
    mbedtls_platform_zeroize(key, sizeof(key));
    if (!openai_credential_is_persistent()) {
        if (!s_volatile_key[0]) return ESP_ERR_NOT_FOUND;
        std::memcpy(key, s_volatile_key, sizeof(key));
        return ESP_OK;
    }
    const auto result = LUNASHELL::UserSettingsService::instance().getBlobExact(kStorageKey, key, sizeof(key));
    if (result == ESP_OK && valid_openai_credential(key)) return ESP_OK;
    mbedtls_platform_zeroize(key, sizeof(key));
    return result == ESP_OK ? ESP_ERR_INVALID_RESPONSE : result;
}
} // namespace CODY
