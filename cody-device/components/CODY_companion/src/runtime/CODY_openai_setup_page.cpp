/* Copyright (c) 2026 Umberto Giacobbi */
#include "CODY_openai_setup_page.hpp"

#ifdef ESP_PLATFORM
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "CODY_openai_setup_portal.hpp"
#include "esp_random.h"
#include "CODY_settings.hpp"
#include "CODY_settings_view.hpp"

extern const char cody_login_start[] asm("_binary_cody_setup_login_start");
extern const char cody_login_end[] asm("_binary_cody_setup_login_end");
extern const char cody_index_start[] asm("_binary_cody_setup_index_start");
extern const char cody_index_end[] asm("_binary_cody_setup_index_end");
extern const char cody_feedback_start[] asm("_binary_cody_setup_feedback_start");
extern const char cody_feedback_end[] asm("_binary_cody_setup_feedback_end");
extern const char cody_css_start[] asm("_binary_cody_setup_css_start");
extern const char cody_css_end[] asm("_binary_cody_setup_css_end");
extern const char cody_js_start[] asm("_binary_cody_setup_js_start");
extern const char cody_js_end[] asm("_binary_cody_setup_js_end");
extern const char cody_muse_start[] asm("_binary_cody_setup_muse_start");
extern const char cody_muse_end[] asm("_binary_cody_setup_muse_end");

namespace CODY::OpenAISetupWebPage {
namespace {

constexpr size_t kMaximumTemplate = 10 * 1024;
struct Token {
    std::string_view name;
    std::string_view value;
    bool escape = false;
};

struct WebPreference {
    const char *name;
    PreferenceId id;
    unsigned minimum;
    unsigned maximum;
};
constexpr WebPreference kFields[] = {
    {"volume", PreferenceId::PlaybackVolume, 0, 100},
    {"brightness", PreferenceId::Brightness, 10, 100},
    {"sounds", PreferenceId::Sounds, 0, 1},
    {"saver", PreferenceId::Screensaver, 0, 1},
    {"saver-clock", PreferenceId::ScreensaverClock, 0, 1},
    {"saver-delay", PreferenceId::ScreensaverDelaySeconds, kScreensaverMinDelaySeconds, kScreensaverMaxDelaySeconds},
};

// start and end: esp-idf embedded binary symbol boundaries. No trailing NUL is required.
std::string_view asset(const char *start, const char *end)
{
    return {start, reinterpret_cast<uintptr_t>(end) - reinterpret_cast<uintptr_t>(start)};
}

// Empty fragments inside a template must never be sent as HTTP's final zero-size chunk.
esp_err_t write_fragment(httpd_req_t *request, std::string_view fragment)
{
    return fragment.empty() ? ESP_OK : httpd_resp_send_chunk(request, fragment.data(), fragment.size());
}

// text: HTML text content supplied by the HTTP controller, streamed without allocating another body.
esp_err_t write_text(httpd_req_t *request, std::string_view text)
{
    while (!text.empty()) {
        const auto position = text.find_first_of("&<>\"'");
        if (position == std::string_view::npos) return write_fragment(request, text);
        auto error = write_fragment(request, text.substr(0, position));
        if (error != ESP_OK) return error;
        const char *escaped = "";
        switch (text[position]) {
        case '&': escaped = "&amp;"; break;
        case '<': escaped = "&lt;"; break;
        case '>': escaped = "&gt;"; break;
        case '"': escaped = "&quot;"; break;
        case '\'': escaped = "&#39;"; break;
        }
        error = write_fragment(request, escaped);
        if (error != ESP_OK) return error;
        text.remove_prefix(position + 1);
    }
    return ESP_OK;
}

// page: Flash-resident template. tokens: Exact placeholders owned by this one response.
template<size_t Count>
esp_err_t render(httpd_req_t *request, std::string_view page, const Token (&tokens)[Count])
{
    if (page.empty() || page.size() > kMaximumTemplate) return ESP_ERR_INVALID_SIZE;
    // The browser can render the page without opening a second TLS connection for the CSS.
    uint8_t random[16];
    esp_fill_random(random, sizeof(random));
    constexpr char hex[] = "0123456789abcdef";
    char nonce[sizeof(random) * 2 + 1]{};
    for (size_t i = 0; i < sizeof(random); ++i) {
        nonce[2 * i] = hex[random[i] >> 4];
        nonce[2 * i + 1] = hex[random[i] & 15];
    }
    char policy[256];
    std::snprintf(policy, sizeof(policy),
        "default-src 'none'; img-src 'self' data:; script-src 'self'; connect-src 'self'; "
        "style-src 'nonce-%s'; form-action 'self'; base-uri 'none'; frame-ancestors 'none'", nonce);
    const Token style_nonce{"style_nonce", nonce};
    const Token styles{"styles", asset(cody_css_start, cody_css_end)};
    auto error = httpd_resp_set_hdr(request, "Content-Security-Policy", policy);
    if (error == ESP_OK) error = httpd_resp_set_type(request, "text/html; charset=utf-8");
    while (error == ESP_OK && !page.empty()) {
        const auto open = page.find("{{");
        if (open == std::string_view::npos) {
            error = write_fragment(request, page);
            break;
        }
        error = write_fragment(request, page.substr(0, open));
        if (error != ESP_OK) return error;
        page.remove_prefix(open + 2);
        const auto close = page.find("}}");
        if (close == std::string_view::npos) return ESP_ERR_INVALID_RESPONSE;
        const auto name = page.substr(0, close);
        const Token *replacement = nullptr;
        if (name == style_nonce.name) replacement = &style_nonce;
        else if (name == styles.name) replacement = &styles;
        else for (const auto &token : tokens) {
            if (token.name == name) { replacement = &token; break; }
        }
        if (!replacement) return ESP_ERR_INVALID_RESPONSE;
        error = replacement->escape ? write_text(request, replacement->value) : write_fragment(request, replacement->value);
        page.remove_prefix(close + 2);
    }
    return error == ESP_OK ? httpd_resp_send_chunk(request, nullptr, 0) : error;
}

// mime: Browser media type. bytes: Resource borrowed from firmware flash for the duration of the send.
esp_err_t send_asset(httpd_req_t *request, const char *mime, std::string_view bytes)
{
    auto error = httpd_resp_set_type(request, mime);
    return error == ESP_OK ? httpd_resp_send(request, bytes.data(), bytes.size()) : error;
}

} // namespace

// request: Serve the public password form directly from flash before reading any personal settings.
esp_err_t send_login(httpd_req_t *request)
{
    char length[4];
    std::snprintf(length, sizeof(length), "%u", kOpenAISetupPasswordLength);
    const Token tokens[] = {{"password_length", length}};
    return render(request, asset(cody_login_start, cody_login_end), tokens);
}

// request: Authenticated writes are handled separately. This page only projects confirmed values.
esp_err_t send_home(httpd_req_t *request)
{
    SettingsView view{};
    capture_settings_view(view, settings_domain(SettingsDomain::Options));
    auto volume = project_settings_preference(PreferenceId::PlaybackVolume, view);
    volume.available = volume.available && volume.value <= 100;
    const auto brightness = project_settings_preference(PreferenceId::Brightness, view);
    const auto sounds = project_settings_preference(PreferenceId::Sounds, view);
    const auto saver = project_settings_preference(PreferenceId::Screensaver, view);
    const auto saver_clock = project_settings_preference(PreferenceId::ScreensaverClock, view);
    const auto saver_delay = project_settings_preference(PreferenceId::ScreensaverDelaySeconds, view);
    const bool delay_available = saver_delay.available && saver_delay.value >= kScreensaverMinDelaySeconds &&
        saver_delay.value <= kScreensaverMaxDelaySeconds;

    char output[12]{}, light[12]{}, delay[12]{}, delay_min[12]{}, delay_max[12]{};
    std::snprintf(output, sizeof(output), "%u", static_cast<unsigned>(volume.available ? volume.value : 0U));
    std::snprintf(light, sizeof(light), "%u", static_cast<unsigned>(brightness.available ? brightness.value : 10U));
    std::snprintf(delay, sizeof(delay), "%u",
        static_cast<unsigned>(delay_available ? saver_delay.value : kScreensaverDefaultDelaySeconds));
    std::snprintf(delay_min, sizeof(delay_min), "%u", static_cast<unsigned>(kScreensaverMinDelaySeconds));
    std::snprintf(delay_max, sizeof(delay_max), "%u", static_cast<unsigned>(kScreensaverMaxDelaySeconds));
    const Token tokens[] = {
        {"volume", output}, {"brightness", light},
        {"sounds_on", sounds.available && sounds.active ? "checked" : ""},
        {"sounds_off", sounds.available && !sounds.active ? "checked" : ""},
        {"saver_on", saver.available && saver.active ? "checked" : ""},
        {"saver_off", saver.available && !saver.active ? "checked" : ""},
        {"saver_clock_on", saver_clock.available && saver_clock.active ? "checked" : ""},
        {"saver_clock_off", saver_clock.available && !saver_clock.active ? "checked" : ""},
        {"saver_delay", delay},
        {"saver_delay_min", delay_min},
        {"saver_delay_max", delay_max},
        {"volume_disabled", volume.available ? "" : "disabled"},
        {"brightness_disabled", brightness.available ? "" : "disabled"},
        {"sounds_disabled", sounds.available ? "" : "disabled"},
        {"saver_disabled", saver.available ? "" : "disabled"},
        {"saver_clock_disabled", saver_clock.available ? "" : "disabled"},
        {"saver_delay_disabled", delay_available ? "" : "disabled"},
        {"retention", "Dopo la conferma su Cody, la chiave viene salvata cifrata e resta disponibile al riavvio."},
    };
    return render(request, asset(cody_index_start, cody_index_end), tokens);
}

esp_err_t send_styles(httpd_req_t *request)
{
    return send_asset(request, "text/css; charset=utf-8", asset(cody_css_start, cody_css_end));
}
esp_err_t send_script(httpd_req_t *request)
{
    return send_asset(request, "text/javascript; charset=utf-8", asset(cody_js_start, cody_js_end));
}
esp_err_t send_muse(httpd_req_t *request)
{
    return send_asset(request, "image/png", asset(cody_muse_start, cody_muse_end));
}

// status: HTTP status line. title and message: Plain text. retry: Offer a same-origin return link.
esp_err_t send_feedback(httpd_req_t *request, const char *status, const char *title,
                        const char *message, bool retry)
{
    if (!status || !title || !message) return ESP_ERR_INVALID_ARG;
    auto error = httpd_resp_set_status(request, status);
    if (error != ESP_OK) return error;
    const Token tokens[] = {
        {"title", title, true}, {"message", message, true},
        {"return", retry ? "<a href='/'>Torna alle impostazioni</a>" : ""},
    };
    return render(request, asset(cody_feedback_start, cody_feedback_end), tokens);
}

// setting and value: One authenticated form pair. Use the same settings writer as the physical menu.
esp_err_t apply_preferences(const char *setting, const char *value)
{
    if (!setting || !value) return ESP_ERR_INVALID_ARG;
    const WebPreference *field = nullptr;
    for (const auto &candidate : kFields) {
        if (std::strcmp(setting, candidate.name) == 0) { field = &candidate; break; }
    }
    if (!field) return ESP_ERR_INVALID_ARG;
    const auto length = strnlen(value, 4);
    if (!length || length > 3 || (field->maximum == 1 && length != 1)) return ESP_ERR_INVALID_ARG;
    unsigned number = 0;
    for (size_t i = 0; i < length; ++i) {
        if (value[i] < '0' || value[i] > '9') return ESP_ERR_INVALID_ARG;
        number = number * 10 + static_cast<unsigned>(value[i] - '0');
    }
    if (number < field->minimum || number > field->maximum) return ESP_ERR_INVALID_ARG;
    SettingsView view{};
    capture_settings_view(view, settings_domain(SettingsDomain::Options));
    const auto current = project_settings_preference(field->id, view);
    if (!current.available || (field->id == PreferenceId::PlaybackVolume && current.value > 100))
        return current.error == ESP_OK ? ESP_ERR_INVALID_STATE : current.error;
    const unsigned previous = field->maximum == 1 ? static_cast<unsigned>(current.active) : current.value;
    return previous == number ? ESP_OK : persist_companion_preference(field->id, number);
}

} // namespace CODY::OpenAISetupWebPage
#endif
