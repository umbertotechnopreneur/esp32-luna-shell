#include "CODY_codex_pairing.hpp"

#include "CODY_openai_credential.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/base64.h"
#include "mbedtls/platform_util.h"
#include "mbedtls/x509.h"
#include "nvs.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <memory>
#include <initializer_list>
#include <mutex>
#include <new>

namespace CODY {
namespace {
// Personal prototype using the device-code contract in openai/codex login.
constexpr char kClient[] = "app_EMoamEEZ73f0CkXaXp7hrann";
constexpr char kRequestUrl[] = "https://auth.openai.com/api/accounts/deviceauth/usercode";
constexpr char kPollUrl[] = "https://auth.openai.com/api/accounts/deviceauth/token";
constexpr char kTokenUrl[] = "https://auth.openai.com/oauth/token";
constexpr char kUsageUrl[] = "https://chatgpt.com/backend-api/wham/usage";
extern const char kUsageRoots[] asm("_binary_cody_meter_trusted_roots_start");
constexpr int64_t kPairingDurationUs = 900'000'000;
constexpr char kTag[] = "CODY_codex_meter";

std::mutex s_lock;
TaskHandle_t s_task = nullptr;
CodexPairingView s_view{};
std::atomic<uint32_t> s_round{0};
std::atomic<bool> s_requested{false};
std::atomic<bool> s_refresh_requested{false};

// node: A parsed response. Values may contain temporary authorization credentials.
void wipe_json_values(cJSON *node)
{
    for (; node != nullptr; node = node->next) {
        if (node->valuestring != nullptr) {
            mbedtls_platform_zeroize(node->valuestring, std::strlen(node->valuestring));
        }
        wipe_json_values(node->child);
    }
}

struct DeleteJson {
    void operator()(cJSON *value) const
    {
        wipe_json_values(value);
        cJSON_Delete(value);
    }
};
using Json = std::unique_ptr<cJSON, DeleteJson>;

struct Credentials {
    char authorization[8192]{};
    char refresh[kCodexRefreshCapacity]{};
    char account[100]{};
    ~Credentials() { mbedtls_platform_zeroize(this, sizeof(*this)); }
};

struct Workspace {
    Credentials &credentials;
    char response[24576]{};
    size_t received = 0;
    bool overflow = false;
    char request[8192]{};
    char device_id[256]{};
    char code[20]{};

    ~Workspace()
    {
        mbedtls_platform_zeroize(response, sizeof(response));
        mbedtls_platform_zeroize(request, sizeof(request));
        mbedtls_platform_zeroize(device_id, sizeof(device_id));
        mbedtls_platform_zeroize(code, sizeof(code));
    }
};

// phase: Latest public pairing state.
// error: Original protocol or local error; no HTTP body is rendered or logged.
// code: Only the short user code displayed by the pairing screen.
// Exception: None. Keep the independent meter state across pairing attempts.
void publish(CodexPairingPhase phase, esp_err_t error = ESP_OK, const char *code = "")
{
    std::lock_guard lock(s_lock);
    s_view.phase = phase;
    s_view.error = error;
    std::memset(s_view.code, 0, sizeof(s_view.code));
    std::snprintf(s_view.code, sizeof(s_view.code), "%s", code);
}

// phase: Usage read state owned by the single network worker.
// Exception: None. UI readers get the phase without any credentials.
void set_meter_phase(CodexMeterPhase phase)
{
    std::lock_guard lock(s_lock);
    s_view.meter = phase;
    if (phase != CodexMeterPhase::Refreshing) s_view.connection = {};
}

// event: Bounded response chunk owned by esp_http_client for this callback.
esp_err_t receive(esp_http_client_event_t *event)
{
    if (event->event_id != HTTP_EVENT_ON_DATA || event->data_len == 0) return ESP_OK;
    auto &work = *static_cast<Workspace *>(event->user_data);
    const auto size = static_cast<size_t>(event->data_len);
    if (work.overflow || size >= sizeof(work.response) - work.received) {
        work.overflow = true;
        return ESP_ERR_INVALID_SIZE;
    }
    std::memcpy(work.response + work.received, event->data, size);
    work.received += size;
    work.response[work.received] = '\0';
    return ESP_OK;
}

// work: Holds request/response data and the private credentials for usage calls.
// url: Fixed HTTPS endpoint. Redirects are disabled so credentials cannot leave it.
// body_type: POST content type, or null for the authenticated usage GET.
// status: Receives HTTP status after a complete transport operation.
// ca_pem: Optional trusted CA certificates for the request, using the SDK bundle when null.
// verify_flags: Optional TLS verification flags on a transport error.
// Exception: Returns the original HTTP client or response-bound error.
esp_err_t request(Workspace &work, const char *url, const char *body_type, int &status,
    const char *ca_pem = nullptr, int *verify_flags = nullptr)
{
    mbedtls_platform_zeroize(work.response, sizeof(work.response));
    work.received = 0;
    work.overflow = false;
    status = 0;
    esp_http_client_config_t config{};
    config.url = url;
    config.timeout_ms = 8000;
    config.disable_auto_redirect = true;
    config.cert_pem = ca_pem;
    if (ca_pem == nullptr) config.crt_bundle_attach = esp_crt_bundle_attach;
    if (body_type == nullptr) {
        // ESP-IDF cannot split a single header across its transmit buffers.
        // Reserve room for the bearer and account alongside the fixed request headers.
        config.buffer_size_tx = static_cast<int>(DEFAULT_HTTP_BUF_SIZE +
            std::strlen(work.credentials.authorization) + std::strlen(work.credentials.account));
    }
    config.event_handler = receive;
    config.user_data = &work;
    const auto client = esp_http_client_init(&config);
    if (client == nullptr) return ESP_ERR_NO_MEM;
    auto error = ESP_OK;
    if (body_type != nullptr) {
        error = esp_http_client_set_method(client, HTTP_METHOD_POST);
        if (error == ESP_OK) error = esp_http_client_set_header(client, "Content-Type", body_type);
        if (error == ESP_OK) error = esp_http_client_set_post_field(client, work.request, std::strlen(work.request));
    } else {
        const auto &credentials = work.credentials;
        error = esp_http_client_set_header(client, "Authorization", credentials.authorization);
        if (error == ESP_OK && credentials.account[0] != '\0') {
            error = esp_http_client_set_header(client, "ChatGPT-Account-Id", credentials.account);
        }
    }
    if (error == ESP_OK) error = esp_http_client_perform(client);
    if (error == ESP_OK && work.overflow) error = ESP_ERR_INVALID_SIZE;
    if (error == ESP_OK) status = esp_http_client_get_status_code(client);
    else if (verify_flags != nullptr)
        (void)esp_http_client_get_and_clear_last_tls_error(client, nullptr, verify_flags);
    esp_http_client_cleanup(client);
    mbedtls_platform_zeroize(work.request, sizeof(work.request));
    return error;
}

// body: Complete NUL-terminated document returned by the fixed HTTPS endpoint.
Json parse(const char *body)
{
    return Json(cJSON_ParseWithOpts(body, nullptr, true));
}

// object: Expected JSON object from the current request.
// key: Name of a string field whose lifetime is bounded by the JSON document.
const char *text(const cJSON *object, const char *key)
{
    return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(object, key));
}

// value: A provider-generated field inserted into JSON, URL form or HTTPS header.
// capacity: Destination capacity including the NUL terminator.
bool safe_identifier(const char *value, size_t capacity)
{
    if (value == nullptr || value[0] == '\0' || std::strlen(value) >= capacity) return false;
    return std::strspn(value, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz._~-") == std::strlen(value);
}

// work: Owns the token decoding buffers and references the account destination.
// token: Trusted HTTPS response token, decoded solely for optional routing metadata.
// Exception: None. A missing or invalid claim leaves the previous account unchanged.
bool set_account(Workspace &work, const char *token)
{
    auto &account_id = work.credentials.account;
    if (token == nullptr) return false;
    const char *first = std::strchr(token, '.');
    if (first == nullptr) return false;
    const char *last = std::strchr(++first, '.');
    if (last == nullptr) return false;
    const size_t length = last - first;
    if (length == 0 || length + 4 >= sizeof(work.request)) return false;
    for (size_t i = 0; i < length; ++i) {
        work.request[i] = first[i] == '-' ? '+' : first[i] == '_' ? '/' : first[i];
    }
    const size_t padded = (length + 3U) & ~3U;
    std::memset(work.request + length, '=', padded - length);
    size_t decoded = 0;
    bool found = false;
    // The TLS response can be discarded after the JSON tree owns all its strings.
    if (mbedtls_base64_decode(reinterpret_cast<unsigned char *>(work.response), sizeof(work.response) - 1,
        &decoded, reinterpret_cast<unsigned char *>(work.request), padded) == 0) {
        work.response[decoded] = '\0';
        const auto jwt = parse(work.response);
        const auto *claims = cJSON_GetObjectItemCaseSensitive(jwt.get(), "https://api.openai.com/auth");
        const auto *account = text(claims, "chatgpt_account_id");
        found = safe_identifier(account, sizeof(account_id));
        if (found) std::strcpy(account_id, account);
    }
    mbedtls_platform_zeroize(work.request, sizeof(work.request));
    mbedtls_platform_zeroize(work.response, sizeof(work.response));
    return found;
}

// work: Current refresh credential and buffers for authorization-code or refresh exchange.
// rotating: True for renewal, which may return the same refresh token or omit a replacement.
// round: Pending pairing generation, or zero when renewing the linked account.
// Exception: Returns the original transport, validation or storage error.
esp_err_t exchange(Workspace &work, bool rotating, uint32_t round = 0)
{
    auto &credentials = work.credentials;
    int status = 0;
    const auto error = request(work, kTokenUrl, "application/x-www-form-urlencoded", status);
    if (rotating) ESP_LOGI(kTag, "OAuth renewal: HTTP %d (%s)", status, esp_err_to_name(error));
    if (error != ESP_OK) return error;
    if (status == 400 || status == 401) return ESP_ERR_NOT_ALLOWED;
    if (status != 200) return ESP_ERR_INVALID_RESPONSE;
    const auto reply = parse(work.response);
    const auto *access = text(reply.get(), "access_token");
    const auto *refresh = text(reply.get(), "refresh_token");
    if (!safe_identifier(access, sizeof(credentials.authorization) - 7) ||
        (refresh != nullptr && !safe_identifier(refresh, sizeof(credentials.refresh))) ||
        (refresh == nullptr && (!rotating || credentials.refresh[0] == '\0'))) return ESP_ERR_INVALID_RESPONSE;
    if (round != 0 && s_round.load() != round) return ESP_ERR_INVALID_STATE;
    if (refresh != nullptr && std::strcmp(credentials.refresh, refresh) != 0) {
        char candidate[kCodexRefreshCapacity]{};
        std::strcpy(candidate, refresh);
        const auto store_error = store_codex_refresh(candidate);
        if (store_error == ESP_OK) std::memcpy(credentials.refresh, candidate, sizeof(credentials.refresh));
        mbedtls_platform_zeroize(candidate, sizeof(candidate));
        if (store_error != ESP_OK) return store_error;
    }
    std::snprintf(credentials.authorization, sizeof(credentials.authorization), "Bearer %s", access);
    if (!rotating) mbedtls_platform_zeroize(credentials.account, sizeof(credentials.account));
    if (!set_account(work, text(reply.get(), "id_token"))) (void)set_account(work, access);
    return ESP_OK;
}

// work: Private worker buffers for the pending phone login.
// round: Current generation; cancellation invalidates the pending exchange.
// Exception: Preserve the transport cause and report HTTP failures without logging any response data.
esp_err_t authorize(Workspace &work, uint32_t round)
{
    std::snprintf(work.request, sizeof(work.request), "{\"client_id\":\"%s\"}", kClient);
    int status = 0;
    auto error = request(work, kRequestUrl, "application/json", status);
    if (error != ESP_OK || status != 200) {
        ESP_LOGW(kTag, "Device code request failed: HTTP %d (%s)", status, esp_err_to_name(error));
        if (error != ESP_OK) return error;
        return status == 401 || status == 403 ? ESP_ERR_NOT_ALLOWED : ESP_ERR_INVALID_RESPONSE;
    }

    uint32_t interval = 5;
    {
        const auto reply = parse(work.response);
        const auto *device = text(reply.get(), "device_auth_id");
        const auto *code = text(reply.get(), "user_code");
        if (code == nullptr) code = text(reply.get(), "usercode");
        if (!safe_identifier(device, sizeof(work.device_id)) || !safe_identifier(code, sizeof(work.code))) {
            return ESP_ERR_INVALID_RESPONSE;
        }
        std::strcpy(work.device_id, device);
        std::strcpy(work.code, code);
        const auto *poll_interval = text(reply.get(), "interval");
        if (poll_interval != nullptr && std::strlen(poll_interval) <= 2) {
            unsigned parsed = 0;
            if (std::sscanf(poll_interval, "%u", &parsed) == 1 && parsed >= 1 && parsed <= 60) interval = parsed;
        }
    }
    if (s_round.load() != round) return ESP_ERR_INVALID_STATE;
    publish(CodexPairingPhase::AwaitingPhone, ESP_OK, work.code);
    ESP_LOGI(kTag, "Device code accepted; waiting for phone approval");
    const auto deadline = esp_timer_get_time() + kPairingDurationUs;
    while (esp_timer_get_time() < deadline && s_round.load() == round) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(interval * 1000U));
        if (s_round.load() != round) break;
        std::snprintf(work.request, sizeof(work.request), "{\"device_auth_id\":\"%s\",\"user_code\":\"%s\"}",
            work.device_id, work.code);
        error = request(work, kPollUrl, "application/json", status);
        if (error != ESP_OK || status == 403 || status == 404) continue;
        if (status != 200) return ESP_ERR_INVALID_RESPONSE;
        const auto reply = parse(work.response);
        const auto *code = text(reply.get(), "authorization_code");
        const auto *verifier = text(reply.get(), "code_verifier");
        if (!safe_identifier(code, 2048) || !safe_identifier(verifier, 512)) return ESP_ERR_INVALID_RESPONSE;
        if (s_round.load() != round) return ESP_ERR_INVALID_STATE;
        std::snprintf(work.request, sizeof(work.request),
            "grant_type=authorization_code&client_id=%s&redirect_uri=https%%3A%%2F%%2Fauth.openai.com%%2Fdeviceauth%%2Fcallback"
            "&code=%s&code_verifier=%s", kClient, code, verifier);
        return exchange(work, false, round);
    }
    return s_round.load() == round ? ESP_ERR_TIMEOUT : ESP_ERR_INVALID_STATE;
}

// object: Account usage object.
// key: Requested metric. Non-finite and non-numeric values are unavailable.
double number(const cJSON *object, const char *key)
{
    const auto *field = cJSON_GetObjectItemCaseSensitive(object, key);
    return cJSON_IsNumber(field) && std::isfinite(field->valuedouble) ? field->valuedouble : -1;
}

// projection: Sample received through the device's own authenticated HTTPS session.
// now: Monotonic receipt time, never retained across device restarts.
void measured(LUNASHELL::ComponentSnapshot &projection, int64_t now)
{
    projection.health = LUNASHELL::DeviceHealth::Ready;
    projection.data_valid = true;
    projection.last_error = ESP_OK;
    projection.last_attempt_at_us = now;
    projection.last_success_at_us = now;
}

// sequence: Receives the event sequence of a currently usable station route.
// Exception: Preserves the original snapshot read error or rejects an unusable route.
esp_err_t read_wifi_route_sequence(uint32_t &sequence)
{
    LUNASHELL::HardwareStatus hardware{};
    const auto error = LUNASHELL::DeviceSnapshotService::instance().readHardwareStatus(hardware);
    if (error != ESP_OK) return error;
    if (!codex_wifi_route_available(hardware.wifi)) return ESP_ERR_INVALID_STATE;
    sequence = hardware.wifi.event_sequence;
    return ESP_OK;
}

// work: Active ChatGPT session; the request reads quota and credits only.
// verified: Receives proof only after the authenticated result is parsed and published.
// Exception: Preserves transport, observation and validation errors; route changes reject the result.
esp_err_t fetch_usage(Workspace &work, CodexConnectionProof &verified)
{
    uint32_t route_before = 0;
    auto error = read_wifi_route_sequence(route_before);
    if (error != ESP_OK) {
        ESP_LOGI(kTag, "Usage waiting for a Wi-Fi route (%s)", esp_err_to_name(error));
        return error;
    }
    int status = 0;
    int verify_flags = 0;
    // ESP-IDF 6.0.2's compact bundle cannot always build the alternate chain
    // through a cross-signed root. The PEM store uses native mbedTLS chain validation.
    error = request(work, kUsageUrl, nullptr, status, kUsageRoots, &verify_flags);
    if (error != ESP_OK && verify_flags == MBEDTLS_X509_BADCERT_NOT_TRUSTED) {
        // A different CA can be valid after a server certificate rotation.
        ESP_LOGI(kTag, "Usage certificate uses a different root, retrying with the SDK bundle");
        error = request(work, kUsageUrl, nullptr, status);
    }
    ESP_LOGI(kTag, "Usage request: HTTP %d (%s)", status, esp_err_to_name(error));
    if (error != ESP_OK) return error;
    uint32_t route_after = 0;
    error = read_wifi_route_sequence(route_after);
    if (error != ESP_OK || route_before != route_after) {
        ESP_LOGI(kTag, "Wi-Fi route changed during usage request");
        return error == ESP_OK ? ESP_ERR_INVALID_STATE : error;
    }
    if (status == 401) return ESP_ERR_NOT_ALLOWED;
    if (status != 200) return ESP_ERR_INVALID_RESPONSE;
    const auto body = parse(work.response);
    if (!cJSON_IsObject(body.get())) {
        ESP_LOGI(kTag, "Usage payload was not a JSON object");
        return ESP_ERR_INVALID_RESPONSE;
    }
    LUNASHELL::CodexWeeklyLimitSnapshot weekly{};
    LUNASHELL::CodexAccountSnapshot account{};
    const auto *limits = cJSON_GetObjectItemCaseSensitive(body.get(), "rate_limit");
    const auto now = esp_timer_get_time();
    for (const char *key : {"primary_window", "secondary_window"}) {
        const auto *window = cJSON_GetObjectItemCaseSensitive(limits, key);
        const double reset = number(window, "reset_at");
        const double used = number(window, "used_percent");
        if (number(window, "limit_window_seconds") != 604800 || reset <= 0 ||
            reset > 4102444799.0 || std::floor(reset) != reset || used < 0 || used > 100) continue;
        measured(weekly, now);
        weekly.reset_unix_seconds = static_cast<int64_t>(reset);
        weekly.remaining_basis_points = static_cast<uint16_t>(std::lround((100.0 - used) * 100.0));
        break;
    }
    const auto *credits = cJSON_GetObjectItemCaseSensitive(body.get(), "credits");
    double balance = number(credits, "balance");
    if (const auto *value = text(credits, "balance")) {
        char *end = nullptr;
        balance = std::strtod(value, &end);
        if (end == value || *end != '\0') balance = -1;
    }
    if (!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(credits, "unlimited")) &&
        std::isfinite(balance) && balance >= 0 && balance < 1e12) {
        measured(account, now);
        account.credits_kind = LUNASHELL::CodexCreditKind::Finite;
        account.credit_milliunits = static_cast<uint64_t>(std::llround(balance * 1000.0));
    }
    error = LUNASHELL::DeviceSnapshotService::instance().reportDirectCodexMeter(weekly, account);
    if (error == ESP_OK) {
        verified = {now, route_after};
        ESP_LOGI(kTag, "Usage published: weekly quota=%s, credits=%s",
            weekly.data_valid ? "present" : "absent", account.data_valid ? "present" : "absent");
    }
    return error;
}

// No parameters. Use the conservative battery interval when power is uncertain.
int64_t usage_interval_us()
{
    LUNASHELL::BatterySnapshot battery{};
    const bool external = LUNASHELL::DeviceSnapshotService::instance().readBatteryObservation(battery) == ESP_OK &&
        battery.data_valid && !battery.data_stale && battery.last_error == ESP_OK &&
        (battery.usb_present || battery.vbus_good);
    return external ? LUNASHELL::kCodexMeterExternalIntervalUs : LUNASHELL::kCodexMeterBatteryIntervalUs;
}

// context: Credentials whose ownership transfers to this persistent worker.
// Exception: Publishes pairing failures and retries quota allocation at the next deadline.
void worker(void *context)
{
    const std::unique_ptr<Credentials> credentials(static_cast<Credentials *>(context));
    const auto load_error = read_codex_refresh(credentials->refresh);
    if (load_error != ESP_OK && load_error != ESP_ERR_NVS_NOT_FOUND) publish(CodexPairingPhase::Error, load_error);
    set_meter_phase(load_error == ESP_OK ? CodexMeterPhase::Loading : CodexMeterPhase::Unlinked);
    int64_t last_read = 0;
    for (;;) {
        const bool pairing_requested = s_requested.exchange(false);
        const bool refresh_requested = s_refresh_requested.exchange(false);
        const int64_t interval = credentials->refresh[0] != '\0' ? usage_interval_us() : 0;
        const bool meter_due = interval != 0 &&
            (refresh_requested || last_read == 0 || esp_timer_get_time() - last_read >= interval);
        if (pairing_requested || meter_due) {
            const std::unique_ptr<Workspace> work(new (std::nothrow) Workspace{*credentials});
            if (pairing_requested) {
                const auto round = s_round.load();
                const auto error = work ? authorize(*work, round) : ESP_ERR_NO_MEM;
                if (error == ESP_OK) {
                    // The committed credentials replaced the account even if the caller closed the pairing screen.
                    // Retire the former account's verification and allowance before loading the new one.
                    set_meter_phase(CodexMeterPhase::Loading);
                    const auto cleared = LUNASHELL::DeviceSnapshotService::instance().reportDirectCodexMeter({}, {});
                    if (cleared != ESP_OK) ESP_LOGW(kTag, "Meter reset failed (%s)", esp_err_to_name(cleared));
                }
                if (s_round.load() == round) {
                    if (error != ESP_OK) ESP_LOGW(kTag, "Phone login failed (%s)", esp_err_to_name(error));
                    publish(error == ESP_OK ? CodexPairingPhase::Linked : CodexPairingPhase::Error, error);
                }
            }
            if (credentials->refresh[0] != '\0') {
                if (read_codex_pairing().meter != CodexMeterPhase::Loading)
                    set_meter_phase(CodexMeterPhase::Refreshing);
                auto error = ESP_ERR_NO_MEM;
                bool renewal_rejected = false;
                CodexConnectionProof verified{};
                if (work) {
                    error = credentials->authorization[0] == '\0' ? ESP_ERR_NOT_ALLOWED : fetch_usage(*work, verified);
                    if (error == ESP_ERR_NOT_ALLOWED) {
                        std::snprintf(work->request, sizeof(work->request),
                            "grant_type=refresh_token&client_id=%s&refresh_token=%s", kClient, credentials->refresh);
                        error = exchange(*work, true);
                        renewal_rejected = error == ESP_ERR_NOT_ALLOWED;
                        if (error == ESP_OK) error = fetch_usage(*work, verified);
                    }
                }
                if (error == ESP_ERR_NOT_ALLOWED)
                    mbedtls_platform_zeroize(credentials->authorization, sizeof(credentials->authorization));
                if (renewal_rejected) {
                    mbedtls_platform_zeroize(credentials->refresh, sizeof(credentials->refresh));
                    (void)LUNASHELL::DeviceSnapshotService::instance().reportDirectCodexMeter({}, {});
                }
                // A usage poll cannot cancel a newer request or hide a failed replacement.
                {
                    std::lock_guard lock(s_lock);
                    s_view.meter = error == ESP_OK ? CodexMeterPhase::Ready :
                        renewal_rejected ? CodexMeterPhase::Unlinked : CodexMeterPhase::Failed;
                    s_view.connection = verified;
                    if (!s_view.pairing_pending() && renewal_rejected) {
                        s_view.phase = CodexPairingPhase::Error;
                        s_view.error = error;
                    } else if (error == ESP_OK && s_view.phase == CodexPairingPhase::Idle) {
                        s_view.phase = CodexPairingPhase::Linked;
                    }
                }
                if (error != ESP_OK)
                    ESP_LOGW(kTag, "Quota refresh failed (%s)", esp_err_to_name(error));
                last_read = esp_timer_get_time();
            }
        }

        if (credentials->refresh[0] == '\0') {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        } else {
            const auto remaining_us = last_read + usage_interval_us() - esp_timer_get_time();
            if (remaining_us > 0) {
                // Recheck the cached power source within a minute after plugging in.
                // This wake never admits an HTTPS read before the active interval is due.
                const auto wait_us = std::min(remaining_us, LUNASHELL::kCodexMeterExternalIntervalUs);
                const auto ticks = pdMS_TO_TICKS((wait_us + 999) / 1000);
                ulTaskNotifyTake(pdTRUE, ticks > 0 ? ticks : 1);
            }
        }
    }
}
} // namespace

// No parameters. Start the sole worker after reserving its persistent credentials.
// Exception: An allocation failure leaves the starter available for retry.
esp_err_t start_codex_meter()
{
    std::lock_guard lock(s_lock);
    if (s_task != nullptr) return ESP_OK;
    auto *credentials = new (std::nothrow) Credentials{};
    if (!credentials) return ESP_ERR_NO_MEM;
    TaskHandle_t task = nullptr;
    if (xTaskCreate(worker, "CODY_codex_meter", 12288, credentials, 2, &task) != pdPASS) {
        delete credentials;
        return ESP_ERR_NO_MEM;
    }
    s_task = task;
    s_view.meter = CodexMeterPhase::Restoring;
    return ESP_OK;
}

// replace_existing: Requires a user decision before replacing a stored login.
// Exception: Propagates worker startup errors and refuses a second pending login.
esp_err_t start_codex_pairing(bool replace_existing)
{
    const auto error = start_codex_meter();
    if (error != ESP_OK) return error;
    std::lock_guard lock(s_lock);
    if (s_requested.load() || s_view.pairing_pending() || s_view.meter == CodexMeterPhase::Restoring ||
        (s_view.has_login() && !replace_existing)) return ESP_ERR_INVALID_STATE;
    s_view.phase = CodexPairingPhase::Requesting;
    s_view.error = ESP_OK;
    s_round.fetch_add(1);
    s_requested.store(true);
    xTaskNotifyGive(s_task);
    return ESP_OK;
}

// No parameters. Wake the existing quota reader without starting a login or touching the network on the UI task.
// Exception: Rejects missing credentials and coalesces requests while a read is active.
esp_err_t refresh_codex_meter()
{
    std::lock_guard lock(s_lock);
    if (!s_task || !s_view.has_login() || s_view.pairing_pending()) return ESP_ERR_INVALID_STATE;
    if (s_view.meter == CodexMeterPhase::Loading || s_view.meter == CodexMeterPhase::Refreshing) return ESP_OK;
    s_view.meter = CodexMeterPhase::Refreshing;
    s_refresh_requested.store(true);
    xTaskNotifyGive(s_task);
    return ESP_OK;
}

void cancel_codex_pairing()
{
    const auto phase = read_codex_pairing().phase;
    if (phase != CodexPairingPhase::Requesting && phase != CodexPairingPhase::AwaitingPhone) return;
    s_round.fetch_add(1);
    s_requested.store(false);
    publish(CodexPairingPhase::Idle);
    if (s_task != nullptr) xTaskNotifyGive(s_task);
}

CodexPairingView read_codex_pairing()
{
    std::lock_guard lock(s_lock);
    return s_view;
}

} // namespace CODY
