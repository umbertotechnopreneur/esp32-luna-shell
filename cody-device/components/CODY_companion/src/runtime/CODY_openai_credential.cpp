/* Copyright (c) 2026 Umberto Giacobbi */
#include "CODY_openai_credential.hpp"
#include "LUNASHELL_settings.hpp"
#include "mbedtls/platform_util.h"
#include "nvs.h"
#include "psa/crypto.h"

#include <cstdint>
#include <cstring>
#include <mutex>

namespace CODY {
namespace {
constexpr char kStorageKey[] = "voice_key_v1";
constexpr char kWrappingKey[] = "voice_wrap_key";
constexpr char kCodexRefreshKey[] = "codex_refresh";

struct CredentialRecord {
    uint8_t nonce[12]{};
    uint8_t encrypted[kOpenAICredentialCapacity + 16]{};
};
std::mutex s_key_lock;

// usage: One operation allowed for the imported in-memory key.
// create: A confirmed save may create the wrapping key once.
// Returns the NVS or crypto error and wipes the temporary key bytes.
esp_err_t import_wrapping_key(psa_key_usage_t usage, bool create, mbedtls_svc_key_id_t &id)
{
    if (psa_crypto_init() != PSA_SUCCESS) return ESP_FAIL;
    auto &settings = LUNASHELL::UserSettingsService::instance();
    uint8_t wrapping_key[32]{};
    auto error = settings.getBlobExact(kWrappingKey, wrapping_key, sizeof(wrapping_key));
    if (error == ESP_ERR_NVS_NOT_FOUND && create) {
        error = psa_generate_random(wrapping_key, sizeof(wrapping_key)) == PSA_SUCCESS
            ? settings.setBlob(kWrappingKey, wrapping_key, sizeof(wrapping_key))
            : ESP_FAIL;
    }
    if (error == ESP_OK) {
        auto attributes = psa_key_attributes_init();
        psa_set_key_type(&attributes, PSA_KEY_TYPE_AES);
        psa_set_key_bits(&attributes, sizeof(wrapping_key) * 8);
        psa_set_key_usage_flags(&attributes, usage);
        psa_set_key_algorithm(&attributes, PSA_ALG_GCM);
        if (psa_import_key(&attributes, wrapping_key, sizeof(wrapping_key), &id) != PSA_SUCCESS) {
            error = ESP_FAIL;
        }
        psa_reset_key_attributes(&attributes);
    }
    mbedtls_platform_zeroize(wrapping_key, sizeof(wrapping_key));
    return error;
}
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

esp_err_t store_openai_credential(const char *key)
{
    if (!valid_openai_credential(key)) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> lock(s_key_lock);
    mbedtls_svc_key_id_t id = MBEDTLS_SVC_KEY_ID_INIT;
    auto error = import_wrapping_key(PSA_KEY_USAGE_ENCRYPT, true, id);
    if (error != ESP_OK) return error;

    CredentialRecord record{};
    size_t encrypted_size = 0;
    auto status = psa_generate_random(record.nonce, sizeof(record.nonce));
    if (status == PSA_SUCCESS) {
        uint8_t clear[kOpenAICredentialCapacity]{};
        std::memcpy(clear, key, std::strlen(key) + 1);
        status = psa_aead_encrypt(id, PSA_ALG_GCM, record.nonce, sizeof(record.nonce), nullptr, 0,
            clear, sizeof(clear), record.encrypted, sizeof(record.encrypted), &encrypted_size);
        mbedtls_platform_zeroize(clear, sizeof(clear));
    }
    psa_destroy_key(id);
    if (status != PSA_SUCCESS || encrypted_size != sizeof(record.encrypted)) return ESP_FAIL;
    return LUNASHELL::UserSettingsService::instance().setBlob(kStorageKey, &record, sizeof(record));
}

esp_err_t read_openai_credential(char (&key)[kOpenAICredentialCapacity])
{
    std::lock_guard<std::mutex> lock(s_key_lock);
    mbedtls_platform_zeroize(key, sizeof(key));
    CredentialRecord record{};
    auto error = LUNASHELL::UserSettingsService::instance().getBlobExact(kStorageKey, &record, sizeof(record));
    if (error != ESP_OK) return error;
    mbedtls_svc_key_id_t id = MBEDTLS_SVC_KEY_ID_INIT;
    error = import_wrapping_key(PSA_KEY_USAGE_DECRYPT, false, id);
    if (error != ESP_OK) return error;
    size_t clear_size = 0;
    const auto status = psa_aead_decrypt(id, PSA_ALG_GCM, record.nonce, sizeof(record.nonce), nullptr, 0,
        record.encrypted, sizeof(record.encrypted), reinterpret_cast<uint8_t *>(key), sizeof(key), &clear_size);
    psa_destroy_key(id);
    if (status == PSA_SUCCESS && clear_size == sizeof(key) && valid_openai_credential(key)) return ESP_OK;
    mbedtls_platform_zeroize(key, sizeof(key));
    return ESP_ERR_INVALID_RESPONSE;
}

// token: Bounded refresh token. Stored separately from the voice project key.
// Exception: Preserves storage and key errors; invalid tokens are rejected before writing.
esp_err_t store_codex_refresh(const char (&token)[kCodexRefreshCapacity])
{
    if (token[0] == '\0' || std::memchr(token, '\0', sizeof(token)) == nullptr) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> lock(s_key_lock);
    mbedtls_svc_key_id_t id = MBEDTLS_SVC_KEY_ID_INIT;
    auto error = import_wrapping_key(PSA_KEY_USAGE_ENCRYPT, true, id);
    if (error != ESP_OK) return error;

    uint8_t record[12 + kCodexRefreshCapacity + 16]{};
    size_t count = 0;
    auto status = psa_generate_random(record, 12);
    if (status == PSA_SUCCESS) {
        status = psa_aead_encrypt(id, PSA_ALG_GCM, record, 12,
            reinterpret_cast<const uint8_t *>(kCodexRefreshKey), sizeof(kCodexRefreshKey),
            reinterpret_cast<const uint8_t *>(token), sizeof(token), record + 12, sizeof(record) - 12, &count);
    }
    psa_destroy_key(id);
    if (status != PSA_SUCCESS || count != sizeof(record) - 12) return ESP_FAIL;
    return LUNASHELL::UserSettingsService::instance().setBlob(kCodexRefreshKey, record, sizeof(record));
}

// token: Caller-owned destination. Cleared on any failure.
// Exception: Preserves original read errors and rejects unauthenticated or incomplete storage.
esp_err_t read_codex_refresh(char (&token)[kCodexRefreshCapacity])
{
    std::lock_guard<std::mutex> lock(s_key_lock);
    mbedtls_platform_zeroize(token, sizeof(token));
    uint8_t record[12 + kCodexRefreshCapacity + 16]{};
    auto error = LUNASHELL::UserSettingsService::instance().getBlobExact(kCodexRefreshKey, record, sizeof(record));
    if (error != ESP_OK) return error;
    mbedtls_svc_key_id_t id = MBEDTLS_SVC_KEY_ID_INIT;
    error = import_wrapping_key(PSA_KEY_USAGE_DECRYPT, false, id);
    if (error != ESP_OK) return error;

    size_t count = 0;
    const auto status = psa_aead_decrypt(id, PSA_ALG_GCM, record, 12,
        reinterpret_cast<const uint8_t *>(kCodexRefreshKey), sizeof(kCodexRefreshKey),
        record + 12, sizeof(record) - 12, reinterpret_cast<uint8_t *>(token), sizeof(token), &count);
    psa_destroy_key(id);
    if (status == PSA_SUCCESS && count == sizeof(token) && token[0] != '\0' &&
        std::memchr(token, '\0', sizeof(token)) != nullptr) return ESP_OK;
    mbedtls_platform_zeroize(token, sizeof(token));
    return ESP_ERR_INVALID_RESPONSE;
}
} // namespace CODY
