/* Copyright (c) 2026 Umberto Giacobbi */
#include "CODY_openai_setup_view.hpp"
#include "CODY_screen_content.hpp"
#include "CODY_button_group.hpp"

#include "sdkconfig.h"

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
#include <array>
#include <cstdio>
#include <cstring>
#include "CODY_typography.hpp"
#include "CODY_onboarding.hpp"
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
constexpr CODY2D::Rect kLeft{119, 367, 110, 49};
constexpr CODY2D::Rect kRight{237, 367, 110, 49};
constexpr CODY2D::Rect kSingle{158, 367, 150, 49};
constexpr CODY2D::Rect kMiddle{128, 294, 210, 49};

using Button = UI::ActionButton<Control>;

using Buttons = std::array<Button, 3>;

// page: Input and rasterization share its action slots, including on terminal pages.
Buttons page_buttons(Page page)
{
    const Button cancel{Control::Back, "Cancel", kLeft};
    const Button done{Control::Done, "Done", kRight, Tone::Primary};
    switch (page) {
    case Page::Starting:
        return {{{Control::Back, "Cancel", kSingle}}};
    case Page::Scan:
        return {{cancel, {Control::Details, "Details", kRight, Tone::Primary}}};
    case Page::Connection:
        return {{cancel, {Control::Scan, "QR code", kRight, Tone::Primary}}};
    case Page::Review:
        return {{{Control::Reject, "Reject", kLeft}, {Control::Approve, "Approve", kRight, Tone::Positive}}};
    case Page::Failed:
        return {{{Control::Retry, "Retry", kLeft}, done, {Control::Wifi, "Set up Wi-Fi", kMiddle}}};
    case Page::Expired:
    case Page::Rejected:
        return {{{Control::Retry, "Restart", kLeft}, done}};
    case Page::Saved:
        return {{{Control::Done, "Done", kSingle, Tone::Primary}}};
    case Page::Saving:
        return {};
    }
    return {};
}

struct PreparedPage {
    Page page = Page::Starting;
    std::array<CODY2D::TextLine, 12> lines{};
    UI::ButtonGroup<Control, 3> buttons{};
    uint8_t line_count = 0;
    char url[48]{};
    char ip_line[20]{};
    char password[kOpenAISetupPasswordLength + 1]{};
    char timer[24]{};
};

// A prepared text line borrows its source until the display retires that frame.
std::array<PreparedPage, 2> s_views{};
unsigned s_next_view = 0;

// memory: Owned address or password buffer.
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
        line("Opening web setup", heading, 165);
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
        line("Type the address in your browser.", small, 251);
        time_left(339);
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
        line("Stored on this Cody.", small, 208);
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
            line("Web setup unavailable", heading, 147);
            line("Check your network and try again.", small, 201);
        }
        break;
    }
    if (error != ESP_OK) return error;
    const auto accent = standalone_ui_accent();
    for (const Button &button : page_buttons(model.page)) {
        error = view.buttons.add(button, Typography::system(), accent);
        if (error != ESP_OK) return error;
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
    if (error == ESP_OK)
        error = ScreenContent::draw_lines({view.lines.data(), view.line_count}, strip, row, column);
    return error == ESP_OK ? view.buttons.draw(strip, row, column) : error;
}

} // namespace

// scene: Current setup route with native title hidden.
// model: Snapshot associated with this content revision.
// Exception: Propagates text preparation and round-layout admission failures.
esp_err_t attach_openai_setup_view(SceneFrame &scene, const OpenAISetupViewModel &model)
{
    auto &view = s_views[s_next_view];
    view.line_count = 0;
    view.buttons.clear();
    const auto error = prepare_page(view, model);
    if (error != ESP_OK) return error;
    SceneContent content{};
    ScreenContent::bind(content, {79, 43, 387, 418}, &view, model.revision, draw_page);
    content.body_bands = kBands;
    content.body_band_count = std::size(kBands);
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
    if (x < 0 || y < 0 || x >= 466 || y >= 466) return Control::None;
    const CODY2D::Point point{static_cast<int16_t>(x), static_cast<int16_t>(y)};
    if (model.page == Page::Scan && UI::rect_contains(kQrTile, point)) return Control::Details;
    return UI::action_at(page_buttons(model.page), point);
}

// No parameters. Called when a setup session exits or is cancelled.
void clear_openai_setup_view()
{
    for (auto &view : s_views) {
        wipe(view.password, sizeof(view.password));
        wipe(view.url, sizeof(view.url));
        wipe(view.ip_line, sizeof(view.ip_line));
        view.line_count = 0;
        view.buttons.clear();
    }
    s_next_view = 0;
}

} // namespace CODY
#endif
