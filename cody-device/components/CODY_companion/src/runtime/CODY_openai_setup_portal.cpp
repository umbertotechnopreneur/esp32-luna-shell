/* Copyright (c) 2026 Umberto Giacobbi */
#include "CODY_openai_setup_portal.hpp"

#ifdef ESP_PLATFORM
#include <cstdio>
#include <cstring>
#include <memory>
#include <initializer_list>
#include <strings.h>
#include <mutex>
#include <new>

#include "CODY_openai_credential.hpp"
#include "CODY_openai_setup_identity.hpp"
#include "CODY_openai_setup_page.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "esp_https_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/inet.h"
#include "lwip/sockets.h"

namespace CODY {
namespace {
using State = OpenAISetupPortalState;
constexpr int64_t kLifetimeUs = 5LL * 60 * 1000000;
constexpr unsigned kAttemptLimit = 5;
constexpr char kCookieName[] = "__Host-cody_setup=";
constexpr size_t kTokenChars = 64;
constexpr size_t kKeyCapacity = kOpenAICredentialCapacity;
constexpr size_t kMaxBodyBytes = 3 * kKeyCapacity + 100;

struct Network {
    uint32_t ip = 0;
    uint32_t mask = 0;
    uint32_t associations = 0;
    uint32_t disconnects = 0;
    char address[16]{};
};

// Lifecycle mutex serializes server allocation/destruction. HTTP callbacks never take it.
// The mutation gate excludes close/confirm while an authenticated settings write is admitted.
// The snapshot mutex never covers TLS, NVS, HTTP writes or Wi-Fi queries.
std::mutex s_lifecycle;
std::mutex s_mutation;
std::mutex s_view_mutex;
OpenAISetupPortalSnapshot s_view{};
Network s_net{};
char s_candidate[kKeyCapacity]{};
char s_token[kTokenChars + 1]{};
unsigned s_wrong_passwords = 0;
uint32_t s_generation = 0;
httpd_handle_t s_http = nullptr;

// The IDF parser logs raw Cookie headers and discarded form bytes at DEBUG.
// Apply a temporary cap to the affected tags for the lifetime of the TLS listener.
struct LogCap { const char *tag; esp_log_level_t cap; esp_log_level_t previous = ESP_LOG_NONE; };
LogCap s_log_caps[]{{"httpd_parse", ESP_LOG_INFO}, {"httpd_txrx", ESP_LOG_INFO}};
bool s_log_caps_active = false;

void restore_log_caps()
{
    if (!s_log_caps_active) return;
    for (auto &limit : s_log_caps) {
        if (limit.previous > limit.cap && esp_log_level_get(limit.tag) == limit.cap)
            esp_log_level_set(limit.tag, limit.previous);
    }
    s_log_caps_active = false;
}

bool cap_sensitive_logs()
{
    for (auto &limit : s_log_caps) limit.previous = esp_log_level_get(limit.tag);
    s_log_caps_active = true;
    for (auto &limit : s_log_caps) {
        if (limit.previous > limit.cap) esp_log_level_set(limit.tag, limit.cap);
        if (esp_log_level_get(limit.tag) > limit.cap) {
            restore_log_caps();
            return false;
        }
    }
    return true;
}

// data: Writable secret-bearing memory.
// size: Entire allocated region, including bytes beyond a decoded terminator.
void wipe(void *data, size_t size)
{
    volatile auto *bytes = static_cast<volatile uint8_t *>(data);
    while (size--) *bytes++ = 0;
}

// net: Socket routing identity, cross-checked against the canonical station observation.
// Exception: Preserves the observation/driver error; unused and lost routes have no usable address.
esp_err_t read_network(Network &net)
{
    LUNASHELL::HardwareStatus hardware{};
    auto error = LUNASHELL::DeviceSnapshotService::instance().readHardwareStatus(hardware);
    if (error != ESP_OK) return error;
    const auto &wifi = hardware.wifi;
    if (!wifi.connection_state_valid || !wifi.connected || !wifi.ip_acquired) return ESP_ERR_INVALID_STATE;
    auto *station = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (!station || !esp_netif_is_netif_up(station)) return ESP_ERR_INVALID_STATE;
    esp_netif_ip_info_t route{};
    error = esp_netif_get_ip_info(station, &route);
    if (error != ESP_OK) return error;
    in_addr advertised{};
    if (route.ip.addr == 0 || route.netmask.addr == 0 ||
        inet_pton(AF_INET, wifi.ip_address, &advertised) != 1 || advertised.s_addr != route.ip.addr)
        return ESP_ERR_INVALID_STATE;
    net.ip = advertised.s_addr;
    net.mask = route.netmask.addr;
    net.associations = wifi.association_count;
    net.disconnects = wifi.disconnect_count;
    std::snprintf(net.address, sizeof(net.address), "%s", wifi.ip_address);
    return ESP_OK;
}

// a: Current Wi-Fi route.
// b: Route bound to the session. Even a reconnect to the same IP invalidates its password.
bool same_network(const Network &a, const Network &b)
{
    return a.ip == b.ip && a.mask == b.mask && a.associations == b.associations && a.disconnects == b.disconnects;
}

// state: Public terminal outcome. Caller holds s_view_mutex.
// error: Original failure, or ESP_OK on an explicit close/success.
void retire(State state, esp_err_t error)
{
    wipe(s_candidate, sizeof(s_candidate));
    wipe(s_view.password, sizeof(s_view.password));
    wipe(s_token, sizeof(s_token));
    s_view.url[0] = s_view.ip[0] = s_view.fingerprint[0] = 0;
    s_view.state = state;
    s_view.error = error;
    s_view.expires_at_us = 0;
}

// state: Public session phase.
bool open(State state)
{
    return state == State::Listening || state == State::AwaitingConfirmation;
}

// id: Session carried by this listener or the physical confirmation.
// now: Current station binding. Caller holds s_view_mutex.
bool live(uint32_t id, const Network &now)
{
    return s_view.session_id == id && open(s_view.state) &&
        esp_timer_get_time() < s_view.expires_at_us && same_network(now, s_net);
}

// req: ESP-IDF handler with the secure status/headers provided by this component.
// Exception: Returns the first header registration failure.
esp_err_t headers(httpd_req_t *req)
{
    struct Header { const char *name; const char *value; };
    constexpr Header fields[]{
        {"Cache-Control", "no-store, max-age=0"}, {"Referrer-Policy", "same-origin"},
        {"X-Content-Type-Options", "nosniff"}, {"X-Frame-Options", "DENY"}, {"Connection", "close"},
        {"Content-Security-Policy", "default-src 'none'; img-src 'self' data:; script-src 'self'; connect-src 'self'; style-src 'self'; form-action 'self'; base-uri 'none'; frame-ancestors 'none'"},
    };
    for (const auto &field : fields) {
        const auto error = httpd_resp_set_hdr(req, field.name, field.value);
        if (error != ESP_OK) return error;
    }
    return ESP_OK;
}

// address: Local destination or peer returned by the socket, including IPv4-mapped IPv6.
// out: Network-byte-order IPv4 address when supported.
bool socket_ipv4(const sockaddr_storage &address, uint32_t &out)
{
    if (address.ss_family == AF_INET) {
        out = reinterpret_cast<const sockaddr_in *>(&address)->sin_addr.s_addr;
        return true;
    }
#if CONFIG_LWIP_IPV6
    if (address.ss_family == AF_INET6) {
        const auto &v6 = reinterpret_cast<const sockaddr_in6 *>(&address)->sin6_addr;
        if (IN6_IS_ADDR_V4MAPPED(&v6)) {
            std::memcpy(&out, &v6.s6_addr[12], sizeof(out));
            return true;
        }
    }
#endif
    return false;
}

// req: Browser request, admitted only on Cody's displayed station IP.
// net: Current station subnet. SDK HTTPD listens on wildcard addresses.
bool local_socket(httpd_req_t *req, const Network &net)
{
    const int fd = httpd_req_to_sockfd(req);
    sockaddr_storage local{}, peer{};
    socklen_t local_size = sizeof(local), peer_size = sizeof(peer);
    uint32_t destination = 0, source = 0;
    return fd >= 0 && getsockname(fd, reinterpret_cast<sockaddr *>(&local), &local_size) == 0 &&
        getpeername(fd, reinterpret_cast<sockaddr *>(&peer), &peer_size) == 0 &&
        socket_ipv4(local, destination) && socket_ipv4(peer, source) && destination == net.ip &&
        (source & net.mask) == (net.ip & net.mask);
}

// req: Incoming request.
// name: Required header, Host or Origin.
// expected: Canonical displayed authority, without its implicit HTTPS port.
bool same_authority(httpd_req_t *req, const char *name, const char *expected)
{
    char value[56]{}, explicit_port[48]{};
    std::snprintf(explicit_port, sizeof(explicit_port), "%s:443", expected);
    return httpd_req_get_hdr_value_str(req, name, value, sizeof(value)) == ESP_OK &&
        (std::strcmp(value, expected) == 0 || std::strcmp(value, explicit_port) == 0);
}

// value: One ASCII hex digit in an HTML form value; negative means malformed.
int hex_digit(char value)
{
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    return -1;
}

// text: Bounded null-terminated field inside the mutable request buffer.
bool decode_field(char *text)
{
    char *out = text;
    for (const char *p = text; *p; ++p) {
        int c = static_cast<unsigned char>(*p);
        if (*p == '%') {
            if (!p[1] || !p[2]) return false;
            const int hi = hex_digit(p[1]), lo = hex_digit(p[2]);
            if (hi < 0 || lo < 0) return false;
            c = 16 * hi + lo;
            p += 2;
        } else if (*p == '+') {
            c = ' ';
        }
        if (c < 32 || c > 126) return false;
        *out++ = static_cast<char>(c);
    }
    *out = 0;
    return true;
}

struct Form {
    char bytes[kMaxBodyBytes + 1]{};
    char *password = nullptr;
    char *key = nullptr;
    char *setting = nullptr;
    char *value = nullptr;
    ~Form() { wipe(bytes, sizeof(bytes)); }
};

// req: Secure browser POST. Only a bounded, single form body is admitted.
// form: Owns decoded values and wipes the raw and decoded secret on all exits.
// kind: Selects the exact fields for login, a key proposal or a settings change.
enum class FormKind { Login, Key, Preference };
bool read_form(httpd_req_t *req, Form &form, FormKind kind)
{
    char type[56]{};
    if (httpd_req_get_hdr_value_str(req, "Content-Type", type, sizeof(type)) != ESP_OK ||
        !req->content_len || req->content_len > kMaxBodyBytes) return false;
    if (char *charset = std::strchr(type, ';')) {
        *charset++ = 0;
        while (*charset == ' ') ++charset;
        if (strcasecmp(charset, "charset=UTF-8") != 0) return false;
    }
    if (strcasecmp(type, "application/x-www-form-urlencoded") != 0) return false;
    const int64_t deadline = esp_timer_get_time() + 4000000;
    size_t used = 0;
    while (used < req->content_len && esp_timer_get_time() < deadline) {
        const int n = httpd_req_recv(req, form.bytes + used, req->content_len - used);
        if (n <= 0) return false;
        used += static_cast<size_t>(n);
    }
    if (used != req->content_len || std::memchr(form.bytes, 0, used)) return false;
    for (char *field = form.bytes; field;) {
        char *next = std::strchr(field, '&');
        if (next) *next++ = 0;
        char *value = std::strchr(field, '=');
        if (!value) return false;
        *value++ = 0;
        char **slot = nullptr;
        if (kind == FormKind::Login && std::strcmp(field, "password") == 0) slot = &form.password;
        if (kind == FormKind::Key && std::strcmp(field, "key") == 0) slot = &form.key;
        if (kind == FormKind::Preference && std::strcmp(field, "setting") == 0) slot = &form.setting;
        if (kind == FormKind::Preference && std::strcmp(field, "value") == 0) slot = &form.value;
        if (!slot || *slot || !decode_field(value)) return false;
        *slot = value;
        field = next;
    }
    if (kind == FormKind::Login) return form.password != nullptr;
    if (kind == FormKind::Key) return form.key != nullptr;
    return form.setting && form.value;
}

// bytes: Constant-length password or token with an already validated public length.
bool equal_secret(const char *a, const char *b, size_t bytes)
{
    volatile unsigned diff = 0;
    for (size_t i = 0; i < bytes; ++i) diff = diff | static_cast<unsigned>(a[i] ^ b[i]);
    return diff == 0;
}

template <size_t N> struct SecretBuffer {
    char bytes[N]{};
    ~SecretBuffer() { wipe(bytes, sizeof(bytes)); }
};

// req: The exact browser cookie. Duplicates and oversized headers fail closed.
bool browser_authenticated(httpd_req_t *req)
{
    if (!s_token[0]) return false;
    SecretBuffer<512> cookies;
    if (httpd_req_get_hdr_value_str(req, "Cookie", cookies.bytes, sizeof(cookies.bytes)) != ESP_OK) return false;
    bool found = false;
    for (char *field = cookies.bytes; field;) {
        char *next = std::strchr(field, ';');
        if (next) *next++ = 0;
        while (*field == ' ' || *field == '\t') ++field;
        constexpr size_t prefix = sizeof(kCookieName) - 1;
        if (std::strncmp(field, kCookieName, prefix) == 0) {
            const char *token = field + prefix;
            if (found || std::strlen(token) != kTokenChars || !equal_secret(token, s_token, kTokenChars)) return false;
            found = true;
        }
        field = next;
    }
    return found;
}

enum class Submission { Expired, Denied, WrongPassword, Login, Busy, Invalid, Candidate, Updated, Failed };

// form: Only called under the session mutex for POST /login.
// cookie: Response header value, retained only through httpd_resp_send.
Submission login(const Form &form, SecretBuffer<160> &cookie)
{
    constexpr size_t password_len = sizeof(s_view.password) - 1;
    if (std::strlen(form.password) != password_len || !equal_secret(form.password, s_view.password, password_len)) {
        if (++s_wrong_passwords >= kAttemptLimit) retire(State::Failed, ESP_ERR_INVALID_STATE);
        return Submission::WrongPassword;
    }
    if (!s_token[0]) {
        constexpr char hex[] = "0123456789abcdef";
        uint8_t random[kTokenChars / 2];
        esp_fill_random(random, sizeof(random));
        for (size_t i = 0; i < sizeof(random); ++i) {
            s_token[2 * i] = hex[random[i] >> 4];
            s_token[2 * i + 1] = hex[random[i] & 15];
        }
        wipe(random, sizeof(random));
    }
    std::snprintf(cookie.bytes, sizeof(cookie.bytes), "%s%s; Path=/; HttpOnly; Secure; SameSite=Strict; Max-Age=300",
        kCookieName, s_token);
    return Submission::Login;
}

// id: Listener generation for this POST.
// form: Parsed browser data, wiped by the request owner.
// kind: Exactly one authenticated settings action or the password login.
// cookie: Transient response data for a successful login only.
Submission submit(httpd_req_t *req, uint32_t id, const Form &form, FormKind kind, SecretBuffer<160> &cookie)
{
    std::lock_guard<std::mutex> gate(s_mutation);
    Network now{};
    if (read_network(now) != ESP_OK) return Submission::Expired;
    {
        std::lock_guard<std::mutex> view(s_view_mutex);
        if (!live(id, now)) return Submission::Expired;
        if (kind == FormKind::Login) return login(form, cookie);
        if (!browser_authenticated(req)) return Submission::Denied;
        if (s_view.state != State::Listening) return Submission::Busy;
        if (kind == FormKind::Key) {
            if (!valid_openai_credential(form.key)) return Submission::Invalid;
            std::memcpy(s_candidate, form.key, std::strlen(form.key) + 1);
            s_view.state = State::AwaitingConfirmation;
            return Submission::Candidate;
        }
    }
    const auto error = OpenAISetupWebPage::apply_preferences(form.setting, form.value);
    if (error == ESP_OK) return Submission::Updated;
    return error == ESP_ERR_INVALID_ARG ? Submission::Invalid : Submission::Failed;
}

// req: TLS browser request. This handler never includes user input in any response or log.
esp_err_t serve(httpd_req_t *req)
{
    auto error = headers(req);
    if (error != ESP_OK) return error;
    const auto id = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(req->user_ctx));
    Network now{};
    char origin[40]{};
    const bool routed = read_network(now) == ESP_OK && local_socket(req, now);
    std::snprintf(origin, sizeof(origin), "https://%s", now.address);
    bool active, authenticated;
    {
        std::lock_guard<std::mutex> view(s_view_mutex);
        active = live(id, now);
        authenticated = active && browser_authenticated(req);
    }
    using OpenAISetupWebPage::send_feedback;
    if (!active || !routed || !same_authority(req, "Host", now.address))
        return send_feedback(req, "403 Forbidden", "Sessione non disponibile", "Apri l'indirizzo mostrato su Cody.", false);
    if (req->method == HTTP_GET) {
        if (std::strcmp(req->uri, "/") == 0)
            return authenticated ? OpenAISetupWebPage::send_home(req) : OpenAISetupWebPage::send_login(req);
        if (std::strcmp(req->uri, "/muse.png") == 0) return OpenAISetupWebPage::send_muse(req);
        if (std::strcmp(req->uri, "/setup.js") == 0) return OpenAISetupWebPage::send_script(req);
        if (std::strcmp(req->uri, "/setup.css") == 0) return OpenAISetupWebPage::send_styles(req);
    }
    const bool is_login = std::strcmp(req->uri, "/login") == 0;
    const bool is_key = std::strcmp(req->uri, "/configure") == 0;
    if (req->method != HTTP_POST || (!is_login && !is_key && std::strcmp(req->uri, "/preferences") != 0))
        return send_feedback(req, "404 Not Found", "Pagina non disponibile", "Apri la pagina di configurazione di Cody.", true);
    if (!same_authority(req, "Origin", origin))
        return send_feedback(req, "403 Forbidden", "Richiesta rifiutata", "Invia il modulo dalla pagina di Cody.", true);
    if (!is_login && !authenticated)
        return send_feedback(req, "401 Unauthorized", "Accedi a Cody", "Inserisci la password mostrata sul display.", true);
    const auto kind = is_login ? FormKind::Login : is_key ? FormKind::Key : FormKind::Preference;
    Form form{};
    if (!read_form(req, form, kind))
        return send_feedback(req, "400 Bad Request", "Modulo non valido", "Riapri la configurazione e riprova.", true);
    SecretBuffer<160> cookie;
    switch (submit(req, id, form, kind, cookie)) {
    case Submission::Login:
        error = httpd_resp_set_status(req, "303 See Other");
        if (error == ESP_OK) error = httpd_resp_set_hdr(req, "Set-Cookie", cookie.bytes);
        if (error == ESP_OK) error = httpd_resp_set_hdr(req, "Location", "/");
        return error == ESP_OK ? httpd_resp_send(req, "", 0) : error;
    case Submission::Candidate:
        return send_feedback(req, "202 Accepted", "Conferma su Cody", "Tocca Approve sul dispositivo per usare questa chiave.", false);
    case Submission::Updated:
        return send_feedback(req, "200 OK", "Impostazione applicata", "Cody ha salvato la modifica.", true);
    case Submission::Denied:
        return send_feedback(req, "401 Unauthorized", "Accedi a Cody", "Inserisci la password mostrata sul display.", true);
    case Submission::WrongPassword:
        return send_feedback(req, "401 Unauthorized", "Password errata", "Leggi la password della sessione sul display di Cody.", true);
    case Submission::Busy:
        return send_feedback(req, "409 Conflict", "In attesa di conferma", "Completa la richiesta sul dispositivo.", false);
    case Submission::Invalid:
        return send_feedback(req, "400 Bad Request", "Valore non valido", "Controlla il valore e riprova.", true);
    case Submission::Expired:
        return send_feedback(req, "410 Gone", "Sessione terminata", "Apri una nuova sessione su Cody.", false);
    case Submission::Failed:
        return send_feedback(req, "503 Service Unavailable", "Impostazione non disponibile", "Cody non ha potuto applicare la modifica.", true);
    }
    return ESP_FAIL;
}

// No parameters. Caller holds s_lifecycle but never holds s_mutation or s_view_mutex.
// Exception: Keep the handle for another shutdown attempt if ESP-IDF still owns it.
esp_err_t stop_listener()
{
    const auto error = s_http ? httpd_ssl_stop(s_http) : ESP_OK;
    if (error == ESP_OK) {
        s_http = nullptr;
        restore_log_caps();
    }
    return error;
}

// id: Generation of this independent timeout and disconnect watcher.
bool watch_tick(uint32_t id)
{
    std::lock_guard<std::mutex> lifecycle(s_lifecycle);
    if (!s_http || s_generation != id) return false;
    {
        std::lock_guard<std::mutex> gate(s_mutation);
        Network now{};
        const auto error = read_network(now);
        std::lock_guard<std::mutex> view(s_view_mutex);
        if (open(s_view.state)) {
            if (error == ESP_OK && live(id, now)) return true;
            const auto reason = !same_network(now, s_net) ? ESP_ERR_INVALID_STATE : ESP_ERR_TIMEOUT;
            retire(State::Expired, error != ESP_OK ? error : reason);
        }
    }
    return stop_listener() != ESP_OK;
}

// context: Session ID, never a pointer to unowned session storage.
void session_watcher(void *context)
{
    const auto id = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(context));
    do { vTaskDelay(pdMS_TO_TICKS(500)); } while (watch_tick(id));
    vTaskDelete(nullptr);
}

// id: Generation carried by every HTTP request until stop.
// identity: Buffers copied by the HTTPS adapter during startup.
// Exception: Returns the original listener, route registration or worker allocation error.
esp_err_t start_listener(uint32_t id, const OpenAISetupIdentity &identity)
{
    httpd_ssl_config_t cfg = HTTPD_SSL_CONFIG_DEFAULT();
    cfg.servercert = identity.certificate_der;
    cfg.servercert_len = identity.certificate_size;
    cfg.prvtkey_pem = identity.private_key_der;
    cfg.prvtkey_len = identity.private_key_size;
    cfg.tls_handshake_timeout_ms = 3500;
    cfg.httpd.max_open_sockets = 2;
    cfg.httpd.ctrl_port = ESP_HTTPD_DEF_CTRL_PORT + 1;
    cfg.httpd.max_req_hdr_len = 2048;
    cfg.httpd.max_resp_headers = 9;
    cfg.httpd.max_uri_handlers = 7;
    cfg.httpd.recv_wait_timeout = 2;
    cfg.httpd.send_wait_timeout = 2;
#ifdef CONFIG_MBEDTLS_DEBUG
    // IDF enables plaintext TLS tracing on each handshake in this diagnostic-only build.
    return ESP_ERR_NOT_SUPPORTED;
#endif
    if (!cap_sensitive_logs()) return ESP_ERR_INVALID_STATE;
    auto error = httpd_ssl_start(&s_http, &cfg);
    if (error != ESP_OK) return error;
    for (const char *path : {"/", "/muse.png", "/setup.js", "/setup.css", "/login", "/configure", "/preferences"}) {
        httpd_uri_t route{};
        route.uri = path;
        route.method = (!std::strcmp(path, "/login") || !std::strcmp(path, "/configure") || !std::strcmp(path, "/preferences")) ? HTTP_POST : HTTP_GET;
        route.handler = serve;
        route.user_ctx = reinterpret_cast<void *>(static_cast<uintptr_t>(id));
        error = httpd_register_uri_handler(s_http, &route);
        if (error != ESP_OK) return error;
    }
    return xTaskCreate(session_watcher, "CodySetupWatch", 4096, reinterpret_cast<void *>(static_cast<uintptr_t>(id)),
        tskIDLE_PRIORITY + 1, nullptr) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
} // namespace

// No parameters. The settings worker owns certificate creation and listener startup.
// Exception: On failure no password or candidate remains visible.
esp_err_t start_openai_setup_portal()
{
    std::lock_guard<std::mutex> lifecycle(s_lifecycle);
    {
        std::lock_guard<std::mutex> view(s_view_mutex);
        if (open(s_view.state)) return ESP_ERR_INVALID_STATE;
    }
    auto error = stop_listener();
    if (error != ESP_OK) return error;
    if (++s_generation == 0) ++s_generation;
    Network net{};
    error = read_network(net);
    std::unique_ptr<OpenAISetupIdentity> identity;
    if (error == ESP_OK) {
        identity.reset(new (std::nothrow) OpenAISetupIdentity{});
        error = identity ? prepare_openai_setup_identity(net.address, *identity) : ESP_ERR_NO_MEM;
    }
    if (error == ESP_OK) error = start_listener(s_generation, *identity);
    if (identity) wipe(identity->private_key_der, sizeof(identity->private_key_der));
    Network after{};
    if (error == ESP_OK) {
        error = read_network(after);
        if (error == ESP_OK && !same_network(net, after)) error = ESP_ERR_INVALID_STATE;
    }
    {
        std::lock_guard<std::mutex> view(s_view_mutex);
        s_view = {};
        s_view.session_id = s_generation;
        s_wrong_passwords = 0;
        if (error == ESP_OK) {
            s_net = net;
            s_view.state = State::Listening;
            s_view.expires_at_us = esp_timer_get_time() + kLifetimeUs;
            std::snprintf(s_view.ip, sizeof(s_view.ip), "%s", net.address);
            std::snprintf(s_view.url, sizeof(s_view.url), "https://%s", net.address);
            std::memcpy(s_view.fingerprint, identity->fingerprint, sizeof(s_view.fingerprint));
            constexpr char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
            static_assert(sizeof(alphabet) == 33);
            uint8_t random[12];
            esp_fill_random(random, sizeof(random));
            for (size_t i = 0; i < sizeof(random); ++i) s_view.password[i] = alphabet[random[i] & 31];
            wipe(random, sizeof(random));
        } else {
            retire(State::Failed, error);
        }
    }
    if (error != ESP_OK) (void)stop_listener();
    return error;
}

// out: Borrowed display destination; copying never waits for network or NVS.
void read_openai_setup_portal(OpenAISetupPortalSnapshot &out)
{
    std::lock_guard<std::mutex> view(s_view_mutex);
    out = s_view;
}

// id: Generation of the physical confirmation. Pending keys are never accepted through HTTP.
// Exception: Storage sees only the single accepted candidate while close/replacement is excluded.
esp_err_t confirm_openai_setup_portal(uint32_t id)
{
    std::lock_guard<std::mutex> lifecycle(s_lifecycle);
    esp_err_t error;
    {
        std::lock_guard<std::mutex> gate(s_mutation);
        Network now{};
        error = read_network(now);
        if (error != ESP_OK) return error;
        {
            std::lock_guard<std::mutex> view(s_view_mutex);
            if (!live(id, now) || s_view.state != State::AwaitingConfirmation) return ESP_ERR_INVALID_STATE;
        }
        error = store_openai_credential(s_candidate);
        std::lock_guard<std::mutex> view(s_view_mutex);
        retire(error == ESP_OK ? State::Saved : State::Failed, error);
    }
    const auto shutdown = stop_listener();
    return error != ESP_OK ? error : shutdown;
}

// id: Session identity or zero to cancel the serialized worker's current session.
// Exception: A superseded close cannot affect a newer session.
esp_err_t stop_openai_setup_portal(uint32_t id)
{
    std::lock_guard<std::mutex> lifecycle(s_lifecycle);
    {
        std::lock_guard<std::mutex> gate(s_mutation);
        std::lock_guard<std::mutex> view(s_view_mutex);
        if (id && id != s_view.session_id) return ESP_ERR_INVALID_STATE;
        retire(State::Closed, ESP_OK);
    }
    return stop_listener();
}
} // namespace CODY

#else
namespace CODY {
// The native simulator does not open a host network listener or use host credentials.
esp_err_t start_openai_setup_portal() { return ESP_ERR_NOT_SUPPORTED; }
void read_openai_setup_portal(OpenAISetupPortalSnapshot &out) { out = {}; }
esp_err_t confirm_openai_setup_portal(uint32_t) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t stop_openai_setup_portal(uint32_t) { return ESP_OK; }
}
#endif
