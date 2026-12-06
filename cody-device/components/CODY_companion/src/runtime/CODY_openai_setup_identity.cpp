/* Copyright (c) 2026 Umberto Giacobbi */
#include "CODY_openai_setup_identity.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <type_traits>
#include <utility>
#include "CODY_openai_credential.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_settings.hpp"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"
#include "mbedtls/asn1.h"
#include "mbedtls/oid.h"
#include "mbedtls/pk.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

namespace CODY {
namespace {
using namespace std::chrono;
constexpr char kKey[] = "setup_tls_id";
constexpr char kTag[] = "CODY_setup_tls";
constexpr uint32_t kRecordVersion = 1;
constexpr int kLifetimeDays = 365;

struct IdentityRecord {
    uint32_t version = kRecordVersion;
    uint32_t ip = 0;
    int32_t issue_day = 0;
    uint16_t certificate_size = 0;
    uint16_t private_key_size = 0;
    unsigned char certificate[1024]{};
    unsigned char private_key[256]{};
};
static_assert(std::is_trivially_copyable_v<IdentityRecord> && sizeof(IdentityRecord) == 1296);
struct WipeRecord {
    void operator()(IdentityRecord *record) const {
        if (record) mbedtls_platform_zeroize(record->private_key, sizeof(record->private_key));
        delete record;
    }
};
using RecordPtr = std::unique_ptr<IdentityRecord, WipeRecord>;

std::mutex s_identity_mutex;
RecordPtr s_volatile_record;

// result: Receives a UTC day since epoch. Boot-time absence of RTC/NTP uses the firmware's actual build date.
// Exception: A missing or invalid build date is reported instead of inventing the current time.
esp_err_t reference_day(int32_t &result)
{
    LUNASHELL::HardwareStatus hw{};
    auto status = LUNASHELL::DeviceSnapshotService::instance().readHardwareStatus(hw);
    if (status == ESP_OK && LUNASHELL::clock_observation_current(hw.clock) && hw.clock.utc_epoch_seconds > 0) {
        const auto day = hw.clock.utc_epoch_seconds / 86400;
        if (day >= 10957 && day <= 47481) {
            result = static_cast<int32_t>(day);
            return ESP_OK;
        }
    }
    char month_name[4]{};
    unsigned day_num = 0;
    int build_year = 0;
    if (std::sscanf(esp_app_get_description()->date, "%3s %u %d", month_name, &day_num, &build_year) != 3 ||
        build_year < 2000 || build_year > 2099) return ESP_ERR_INVALID_STATE;
    constexpr const char *months[]{"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    unsigned month_num = 1;
    while (month_num <= 12 && std::strcmp(month_name, months[month_num - 1])) ++month_num;
    const year_month_day date{year{build_year}, month{month_num}, day{day_num}};
    if (!date.ok()) return ESP_ERR_INVALID_STATE;
    result = static_cast<int32_t>(sys_days{date}.time_since_epoch().count());
    return ESP_OK;
}

// days_since_epoch: Day in the locally selected validity window.
// dest: Fourteen-digit UTC certificate timestamp with its terminator.
void date_string(int32_t days_since_epoch, char (&dest)[32])
{
    const year_month_day date{sys_days{days{days_since_epoch}}};
    std::snprintf(dest, sizeof(dest), "%04u%02u%02u000000", static_cast<unsigned>(static_cast<int>(date.year())),
        static_cast<unsigned>(date.month()), static_cast<unsigned>(date.day()));
}

// operation: Static operation name, never key material or an endpoint.
// code: Actual PSA/mbedTLS status; diagnostics retain its number.
esp_err_t crypto_failure(const char *operation, int code)
{
    ESP_LOGE(kTag, "%s failed (%d)", operation, code);
    return code == PSA_ERROR_INSUFFICIENT_MEMORY ? ESP_ERR_NO_MEM : ESP_FAIL;
}

// pk: Empty mbedTLS key populated from a volatile, hardware-seeded PSA P-256 key.
// record: Receives bounded DER needed by ESP-IDF's TLS server.
// Exception: Propagates crypto failure and clears the temporary PSA slot on all paths.
esp_err_t generate_key(mbedtls_pk_context &pk, IdentityRecord &record)
{
    psa_key_attributes_t attrs = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attrs, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&attrs, 256);
    psa_set_key_algorithm(&attrs, PSA_ALG_ECDSA(PSA_ALG_SHA_256));
    psa_set_key_usage_flags(&attrs, PSA_KEY_USAGE_SIGN_HASH | PSA_KEY_USAGE_VERIFY_HASH | PSA_KEY_USAGE_EXPORT);
    mbedtls_svc_key_id_t slot = MBEDTLS_SVC_KEY_ID_INIT;
    int code = psa_generate_key(&attrs, &slot);
    psa_reset_key_attributes(&attrs);
    if (code != PSA_SUCCESS) return crypto_failure("generate identity", code);
    code = mbedtls_pk_copy_from_psa(slot, &pk);
    const auto cleanup = psa_destroy_key(slot);
    if (code != 0) return crypto_failure("import identity", code);
    if (cleanup != PSA_SUCCESS) return crypto_failure("release identity slot", cleanup);
    code = mbedtls_pk_write_key_der(&pk, record.private_key, sizeof(record.private_key));
    if (code <= 0) return crypto_failure("encode identity key", code);
    record.private_key_size = static_cast<uint16_t>(code);
    std::memmove(record.private_key, record.private_key + sizeof(record.private_key) - code, code);
    mbedtls_platform_zeroize(record.private_key + code, sizeof(record.private_key) - code);
    return ESP_OK;
}

// record: Validated existing private key or an empty record for the first session.
// address: Exact network-order IPv4 address shown on Cody.
// today: UTC reference day for the one-year certificate.
// Exception: An incomplete certificate never replaces the active cached or persisted record.
esp_err_t issue(IdentityRecord &record, uint32_t address, int32_t today)
{
    mbedtls_pk_context pk;
    mbedtls_pk_init(&pk);
    mbedtls_x509write_cert cert;
    mbedtls_x509write_crt_init(&cert);
    esp_err_t error = ESP_OK;
    int code = 0;
    if (record.private_key_size) {
        code = mbedtls_pk_parse_key(&pk, record.private_key, record.private_key_size, nullptr, 0);
        if (code) error = crypto_failure("read identity key", code);
    } else {
        error = generate_key(pk, record);
    }
    if (error == ESP_OK) {
        mbedtls_x509write_crt_set_version(&cert, MBEDTLS_X509_CRT_VERSION_3);
        mbedtls_x509write_crt_set_subject_key(&cert, &pk);
        mbedtls_x509write_crt_set_issuer_key(&cert, &pk);
        mbedtls_x509write_crt_set_md_alg(&cert, MBEDTLS_MD_SHA256);
        constexpr char name[] = "CN=Cody Local Setup";
        unsigned char serial[16]{};
        code = psa_generate_random(serial, sizeof(serial));
        serial[0] = (serial[0] & 0x3f) | 0x40;
        if (!code) code = mbedtls_x509write_crt_set_serial_raw(&cert, serial, sizeof(serial));
        if (!code) code = mbedtls_x509write_crt_set_subject_name(&cert, name);
        if (!code) code = mbedtls_x509write_crt_set_issuer_name(&cert, name);
        char from[32]{}, until[32]{};
        date_string(today - 1, from);
        date_string(today + kLifetimeDays, until);
        if (!code) code = mbedtls_x509write_crt_set_validity(&cert, from, until);
        if (!code) code = mbedtls_x509write_crt_set_basic_constraints(&cert, 0, -1);
        if (!code) code = mbedtls_x509write_crt_set_key_usage(&cert, MBEDTLS_X509_KU_DIGITAL_SIGNATURE);
        mbedtls_x509_san_list san{};
        san.node.type = MBEDTLS_X509_SAN_IP_ADDRESS;
        san.node.san.unstructured_name.p = reinterpret_cast<unsigned char *>(&address);
        san.node.san.unstructured_name.len = sizeof(address);
        if (!code) code = mbedtls_x509write_crt_set_subject_alternative_name(&cert, &san);
        mbedtls_asn1_sequence eku{};
        unsigned char server_auth[] = MBEDTLS_OID_SERVER_AUTH;
        eku.buf.tag = MBEDTLS_ASN1_OID;
        eku.buf.p = server_auth;
        eku.buf.len = sizeof(server_auth) - 1;
        if (!code) code = mbedtls_x509write_crt_set_ext_key_usage(&cert, &eku);
        if (!code) code = mbedtls_x509write_crt_der(&cert, record.certificate, sizeof(record.certificate));
        if (code <= 0) error = crypto_failure("issue local certificate", code);
        else {
            record.certificate_size = static_cast<uint16_t>(code);
            std::memmove(record.certificate, record.certificate + sizeof(record.certificate) - code, code);
            std::memset(record.certificate + code, 0, sizeof(record.certificate) - code);
            record.ip = address;
            record.issue_day = today;
        }
    }
    mbedtls_x509write_crt_free(&cert);
    mbedtls_pk_free(&pk);
    return error;
}

// record: Bounded DER loaded from encrypted NVS. Check that both halves and the persisted IP agree.
esp_err_t validate_stored_identity(const IdentityRecord &record)
{
    mbedtls_x509_crt cert;
    mbedtls_x509_crt_init(&cert);
    mbedtls_pk_context key;
    mbedtls_pk_init(&key);
    int code = mbedtls_x509_crt_parse_der(&cert, record.certificate, record.certificate_size);
    if (!code) code = mbedtls_pk_parse_key(&key, record.private_key, record.private_key_size, nullptr, 0);
    if (!code) code = mbedtls_pk_check_pair(&cert.pk, &key);
    bool matches_ip = false;
    for (const auto *entry = &cert.subject_alt_names; !code && entry; entry = entry->next) {
        const auto &san = entry->buf;
        if (san.tag == (MBEDTLS_ASN1_CONTEXT_SPECIFIC | MBEDTLS_X509_SAN_IP_ADDRESS) &&
            san.len == sizeof(record.ip) && std::memcmp(san.p, &record.ip, sizeof(record.ip)) == 0) {
            matches_ip = true;
            break;
        }
    }
    mbedtls_pk_free(&key);
    mbedtls_x509_crt_free(&cert);
    if (code) return crypto_failure("validate local identity", code);
    return matches_ip ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}

// record: The exact active certificate and private key. Only the public certificate is fingerprinted.
// out: TLS adapter destination, published only after hashing succeeds.
// Exception: Reports crypto errors without publishing a partial identity.
esp_err_t export_identity(const IdentityRecord &record, OpenAISetupIdentity &out)
{
    unsigned char digest[32]{};
    size_t size = 0;
    const int code = psa_hash_compute(PSA_ALG_SHA_256, record.certificate, record.certificate_size,
        digest, sizeof(digest), &size);
    if (code || size != sizeof(digest)) return crypto_failure("certificate fingerprint", code);
    constexpr char hex[] = "0123456789ABCDEF";
    for (size_t i = 0; i < sizeof(digest); ++i) {
        out.fingerprint[i * 2] = hex[digest[i] >> 4];
        out.fingerprint[i * 2 + 1] = hex[digest[i] & 15];
    }
    out.fingerprint[64] = 0;
    out.certificate_size = record.certificate_size;
    out.private_key_size = record.private_key_size;
    std::memcpy(out.certificate_der, record.certificate, record.certificate_size);
    std::memcpy(out.private_key_der, record.private_key, record.private_key_size);
    return ESP_OK;
}
} // namespace

// ipv4: Actual station address for the displayed URL and authenticated IP subject alternative name.
// out: Owns transient TLS input; caller wipes private key bytes after the listener copies them.
// Exception: Only genuine absence creates a new key. Invalid records and store failures remain visible.
esp_err_t prepare_openai_setup_identity(const char *ipv4, OpenAISetupIdentity &out)
{
    in_addr address{};
    if (!ipv4 || inet_pton(AF_INET, ipv4, &address) != 1 || !address.s_addr) return ESP_ERR_INVALID_ARG;
    std::lock_guard<std::mutex> guard(s_identity_mutex);
    const int init = psa_crypto_init();
    if (init != PSA_SUCCESS) return crypto_failure("crypto initialization", init);
    int32_t today = 0;
    auto error = reference_day(today);
    if (error != ESP_OK) return error;
    RecordPtr working(new (std::nothrow) IdentityRecord{});
    if (!working) return ESP_ERR_NO_MEM;
    const bool persistent = openai_credential_is_persistent();
    auto &store = LUNASHELL::UserSettingsService::instance();
    bool found = false;
    if (persistent) {
        error = store.getBlobExact(kKey, working.get(), sizeof(*working));
        if (error != ESP_OK && error != ESP_ERR_NVS_NOT_FOUND) return error;
        found = error == ESP_OK;
    } else if (s_volatile_record) {
        *working = *s_volatile_record;
        found = true;
    }
    if (found && (working->version != kRecordVersion || !working->ip ||
        working->issue_day < 10957 || working->issue_day > 47481 ||
        !working->certificate_size || working->certificate_size > sizeof(working->certificate) ||
        !working->private_key_size || working->private_key_size > sizeof(working->private_key))) return ESP_ERR_INVALID_RESPONSE;

    if (found && persistent) {
        error = validate_stored_identity(*working);
        if (error != ESP_OK) return error;
    }
    if (!found || working->ip != address.s_addr || today < working->issue_day - 1 ||
        today >= working->issue_day + kLifetimeDays) {
        error = issue(*working, address.s_addr, today);
        if (error != ESP_OK) return error;
        if (persistent) {
            error = store.setBlob(kKey, working.get(), sizeof(*working));
            if (error != ESP_OK) return error;
            RecordPtr verified(new (std::nothrow) IdentityRecord{});
            if (!verified) return ESP_ERR_NO_MEM;
            error = store.getBlobExact(kKey, verified.get(), sizeof(*verified));
            if (error != ESP_OK) return error;
            if (std::memcmp(working.get(), verified.get(), sizeof(*working)) != 0) return ESP_ERR_INVALID_RESPONSE;
        }
    }
    error = export_identity(*working, out);
    if (error == ESP_OK && !persistent) s_volatile_record = std::move(working);
    return error;
}
} // namespace CODY
