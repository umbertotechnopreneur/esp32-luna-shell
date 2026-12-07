/* Copyright (c) 2026 Umberto Giacobbi */
#include "CODY_openai_setup_view.hpp"

#include "sdkconfig.h"

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
#include <array>
#include <cstdio>
#include <cstring>
#include "CODY_typography.hpp"
#include "CODY_ui_components.hpp"

namespace CODY {
namespace {

using Page = OpenAISetupPage;
using Control = OpenAISetupControl;
using Tone = UI::ButtonTone;

// A narrower top and bottom chord leave room for the round bezel.
// The QR rasterizer centers whole modules and its four-module quiet zone inside this tile.
constexpr DamageRect kBands[] = {{108, 43, 358, 94}, {79, 94, 387, 365}, {114, 365, 352, 418}};
constexpr CODY2D::Rect kQrTile{99, 95, 268, 268};
constexpr CODY2D::Rect kLeft{119, 367, 110, 44};
constexpr CODY2D::Rect kRight{237, 367, 110, 44};
constexpr CODY2D::Rect kSingle{158, 367, 150, 44};
constexpr CODY2D::Rect kMiddle{128, 294, 210, 44};

struct Button {
    Control action = Control::None;
    CODY2D::Rect bounds{};
    const char *caption = nullptr;
    Tone tone = Tone::Secondary;
};

using Buttons = std::array<Button, 3>;

// page: Input and rasterization share its action slots, including on terminal pages.
Buttons page_buttons(Page page)
{
    const Button cancel{Control::Back, kLeft, "Cancel"};
    const Button done{Control::Done, kRight, "Done", Tone::Primary};
    const Button compare{Control::Fingerprint, kMiddle, "View fingerprint"};
    switch (page) {
    case Page::Starting:
        return {{{Control::Back, kSingle, "Cancel"}}};
    case Page::Scan:
        return {{cancel, {Control::Details, kRight, "Details", Tone::Primary}}};
    case Page::Connection:
        return {{cancel, {Control::Scan, kRight, "QR code", Tone::Primary}, compare}};
    case Page::Fingerprint:
        return {{{Control::Back, kSingle, "Back"}}};
    case Page::Review:
        return {{{Control::Reject, kLeft, "Reject"}, {Control::Approve, kRight, "Approve", Tone::Positive}, compare}};
    case Page::Failed:
        return {{{Control::Retry, kLeft, "Retry"}, done, {Control::Wifi, kMiddle, "Set up Wi-Fi"}}};
    case Page::Expired:
    case Page::Rejected:
        return {{{Control::Retry, kLeft, "Restart"}, done}};
    case Page::Saved:
        return {{{Control::Done, kSingle, "Done", Tone::Primary}}};
    case Page::Saving:
        return {};
    }
    return {};
}

struct PreparedPage {
    Page page = Page::Starting;
    std::array<CODY2D::TextLine, 12> lines{};
    std::array<CODY2D::CapsuleControl, 3> buttons{};
    uint8_t line_count = 0;
    uint8_t button_count = 0;
    char url[48]{};
    char ip_line[20]{};
    char password[kOpenAISetupPasswordLength + 1]{};
    char fingerprint_rows[4][20]{};
    char timer[24]{};
};

// A prepared text line borrows its source until the display retires that frame.
std::array<PreparedPage, 2> s_views{};
unsigned s_next_view = 0;

// memory: Owned address, password or formatted fingerprint buffer.
// length: Buffer size in bytes.
void wipe(void *memory, size_t length)
{
    auto *bytes = static_cast<volatile uint8_t *>(memory);
    while (length-- != 0) *bytes++ = 0;
}

// out: Retained field borrowed by the renderer until frame retirement.
// in: Bounded portal field, never a submitted OpenAI credential.
template<size_t N>
bool copy_field(char (&out)[N], const char (&in)[N])
{
    const auto *end = static_cast<const char *>(std::memchr(in, '\0', N));
    if (end == nullptr || end == in) return false;
    std::memcpy(out, in, static_cast<size_t>(end - in) + 1);
    return true;
}

// view: Receives all four grouped rows when the certificate digest is complete.
// fingerprint: Exactly 64 hexadecimal digits and the trailing terminator.
bool format_fingerprint(PreparedPage &view, const char (&fingerprint)[65])
{
    if (fingerprint[64] != '\0') return false;
    for (size_t i = 0; i < 64; ++i) {
        const char c = fingerprint[i];
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))) return false;
    }
    for (size_t row = 0; row < 4; ++row) {
        char *out = view.fingerprint_rows[row];
        for (size_t group = 0; group < 4; ++group) {
            if (group != 0) *out++ = ' ';
            std::memcpy(out, fingerprint + row * 16 + group * 4, 4);
            out += 4;
        }
        *out = '\0';
    }
    return true;
}

// view: Owned text buffers and native controls for a single frame.
// model: Captured portal state with the display owner's current page.
// Exception: Propagates text errors or a value exceeding the admitted slots.
esp_err_t prepare_page(PreparedPage &view, const OpenAISetupViewModel &model)
{
    view.page = model.page;
    const auto &heading = Typography::system();
    const auto &small = Typography::secondary();
    const auto &mono = Typography::monospace();
    auto error = ESP_OK;
    auto line = [&](const char *text, const CODY2D::MonoFont &font, uint16_t top,
                    uint16_t color = Theme::text_bright, uint16_t width = 304, uint16_t height = 27) {
        if (error != ESP_OK) return;
        if (view.line_count == view.lines.size()) {
            error = ESP_ERR_INVALID_SIZE;
            return;
        }
        const CODY2D::Rect bounds{static_cast<uint16_t>((466U - width) / 2U), top, width, height};
        error = UI::prepare_text(font, text, bounds, color, view.lines[view.line_count], 47);
        if (error == ESP_OK) ++view.line_count;
    };
    auto heading_line = [&](const char *text) { line(text, heading, 45, Theme::text_bright, 244); };
    auto subtitle = [&](const char *text) { line(text, small, 73, Theme::accent_cyan, 246, 20); };
    auto time_left = [&](uint16_t y) {
        const unsigned seconds = model.remaining_seconds;
        std::snprintf(view.timer, sizeof(view.timer), "Time left %u:%02u", seconds / 60U, seconds % 60U);
        line(view.timer, small, y, Theme::primary_muted);
    };

    switch (model.page) {
    case Page::Starting:
        heading_line("Web setup");
        line("Opening secure setup", heading, 165);
        line("Keep your phone on the", small, 213);
        line("same Wi-Fi as Cody.", small, 241);
        break;
    case Page::Scan:
        heading_line("Web setup");
        subtitle("Scan, then tap Details");
        break;
    case Page::Connection:
        heading_line("Web setup");
        subtitle("Use the same Wi-Fi");
        line("Open this address", small, 96, Theme::primary_muted);
        line(copy_field(view.url, model.portal.url) ? view.url : "Unavailable", mono, 124);
        std::snprintf(view.ip_line, sizeof(view.ip_line), "IP %.15s",
                      model.portal.ip[0] ? model.portal.ip : "unavailable");
        line(view.ip_line, small, 155, Theme::primary_muted);
        line("Web password", small, 184, Theme::primary_muted);
        line(copy_field(view.password, model.portal.password) ? view.password : "Unavailable", mono, 211);
        line("Before signing in, check", small, 247);
        line("the certificate fingerprint.", small, 269);
        time_left(339);
        break;
    case Page::Fingerprint:
        heading_line("Certificate");
        subtitle("SHA-256 fingerprint");
        line("Open the certificate on your phone.", small, 116);
        line("Compare all four rows.", small, 143);
        if (format_fingerprint(view, model.portal.fingerprint)) {
            for (uint16_t row = 0; row < 4; ++row) {
                line(view.fingerprint_rows[row], mono, static_cast<uint16_t>(187 + 35 * row));
            }
        } else {
            line("Fingerprint unavailable", small, 218, Theme::status_error);
        }
        break;
    case Page::Review:
        heading_line("Web setup");
        subtitle("Device approval");
        line("Allow OpenAI key?", heading, 139);
        line("A phone submitted a key.", small, 188);
        line("Allow only if you just sent it.", small, 216);
        time_left(256);
        break;
    case Page::Saving:
        heading_line("Web setup");
        line("Applying OpenAI key", heading, 192);
        break;
    case Page::Saved:
        heading_line("Web setup");
        line("OpenAI key ready", heading, 149);
        line(model.persistent ? "Stored on this Cody." : "Available until Cody restarts.", small, 208);
        break;
    case Page::Rejected:
        heading_line("Web setup");
        line("Request rejected", heading, 149);
        line("The submitted key was discarded.", small, 208);
        break;
    case Page::Expired:
        heading_line("Web setup");
        line("Session expired", heading, 149);
        line("Restart for a new password.", small, 208);
        break;
    case Page::Failed:
        heading_line("Web setup");
        if (model.portal.error == ESP_ERR_INVALID_STATE) {
            line("Check Wi-Fi", heading, 147);
            line("Connect Cody, then try again.", small, 201);
        } else {
            line("Secure setup unavailable", heading, 147);
            line("Check your network and try again.", small, 201);
        }
        break;
    }
    if (error != ESP_OK) return error;
    for (const Button &button : page_buttons(model.page)) {
        if (button.action == Control::None) continue;
        auto &face = view.buttons[view.button_count];
        face = {};
        face.bounds = button.bounds;
        error = UI::prepare_text(small, button.caption, button.bounds, UI::raised_button_ink(button.tone),
                                 face.caption, 24);
        if (error != ESP_OK) return error;
        UI::style_raised_button(face, button.tone);
        ++view.button_count;
    }
    return ESP_OK;
}

// state: Prepared page retained by the display owner.
// strip: Borrowed tile already clipped to an admitted band.
// row: First logical tile row.
// column: First logical tile column.
// Exception: Propagates the original QR, caption or control raster error.
esp_err_t draw_page(const void *state, CODY2D::Surface strip, uint16_t row, uint16_t column)
{
    const auto &view = *static_cast<const PreparedPage *>(state);
    auto error = view.page == Page::Scan ? draw_openai_setup_qr(kQrTile, strip, row, column) : ESP_OK;
    for (uint8_t i = 0; i < view.line_count && error == ESP_OK; ++i) {
        const auto &line = view.lines[i];
        error = CODY2D::draw_text_rows(line, line.text.length, strip, row, column);
    }
    for (uint8_t i = 0; i < view.button_count && error == ESP_OK; ++i) {
        error = UI::draw_text_action(view.buttons[i], strip, row, column);
    }
    return error;
}

} // namespace

// scene: Current setup route with native title hidden.
// model: Snapshot associated with this content revision.
// Exception: Propagates text preparation and round-layout admission failures.
esp_err_t attach_openai_setup_view(SceneFrame &scene, const OpenAISetupViewModel &model)
{
    auto &view = s_views[s_next_view];
    view.line_count = 0;
    view.button_count = 0;
    const auto error = prepare_page(view, model);
    if (error != ESP_OK) return error;
    SceneContent content{};
    content.bounds = {79, 43, 387, 418};
    content.body_bands = kBands;
    content.body_band_count = std::size(kBands);
    content.state = &view;
    content.draw_rows = draw_page;
    content.revision = model.revision;
    content.control_revision = model.revision;
    content.text_generation = model.revision;
    const auto attached = set_scene_content(scene, content);
    if (attached == ESP_OK) s_next_view ^= 1U;
    return attached;
}

// model: Captured setup page that owns the input.
// x: Logical touch column.
// y: Logical touch row.
OpenAISetupControl openai_setup_control_at(const OpenAISetupViewModel &model, int x, int y)
{
    if (model.page == Page::Scan && x >= kQrTile.x && x < kQrTile.x + kQrTile.width &&
        y >= kQrTile.y && y < kQrTile.y + kQrTile.height) {
        return Control::Details;
    }
    for (const Button &button : page_buttons(model.page)) {
        const auto &b = button.bounds;
        if (button.action != Control::None && x >= b.x && x < b.x + b.width && y >= b.y && y < b.y + b.height) {
            return button.action;
        }
    }
    return Control::None;
}

// No parameters. Called when a setup session exits or is cancelled.
void clear_openai_setup_view()
{
    for (auto &view : s_views) {
        wipe(view.password, sizeof(view.password));
        wipe(view.fingerprint_rows, sizeof(view.fingerprint_rows));
        wipe(view.url, sizeof(view.url));
        wipe(view.ip_line, sizeof(view.ip_line));
        view.line_count = 0;
        view.button_count = 0;
    }
    s_next_view = 0;
}

} // namespace CODY
#endif
