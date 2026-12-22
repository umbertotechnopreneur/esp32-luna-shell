#include "CODY_device_view.hpp"
#include "CODY_button_group.hpp"
#include "CODY_screen_content.hpp"
#include "CODY_screen_resources.hpp"
#include "CODY_title_style.hpp"
#include "CODY_typography.hpp"
#include "CODY_theme_generated.hpp"
#include "CODY_ui_components.hpp"
#include "CODY_home_dashboard.hpp"
#include "CODY_voice_waveform.hpp"
#include "CODY_onboarding.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <limits>

#include "esp_log.h"
#include "home_dashboard_fonts.hpp"
#include "scene_data.hpp"
#include "sdkconfig.h"

namespace CODY {
namespace {

constexpr char kTag[] = "CODY_device_view";
constexpr DamageRect kMessageBounds{73, 84, 393, 382};
constexpr CODY2D::Rect kPairingQrBounds{73, 73, 320, 320};
constexpr CODY2D::Rect kPairingTimer{143, 397, 180, 30};
static_assert(kPairingTimer.y >= kPairingQrBounds.y + kPairingQrBounds.height);
constexpr CODY2D::Rect kHeading{73, 88, 320, 58};
constexpr CODY2D::Rect kStatus{73, 155, 320, 40};
constexpr CODY2D::Rect kDetail{73, 202, 320, 28};
constexpr CODY2D::Rect kVoiceHeading{73, 84, 320, 42};
constexpr CODY2D::Rect kVoiceStatus{73, 127, 320, 25};
constexpr CODY2D::Rect kVoiceDetail{73, 152, 320, 25};
constexpr CODY2D::Rect kVoiceCountdownDigit{185, 176, 96, 74};
constexpr CODY2D::Rect kVoiceResultStatus{73, 250, 320, 40};
constexpr CODY2D::Rect kVoiceResultDetail{73, 294, 320, 28};
static_assert(kVoiceDetail.y + kVoiceDetail.height <= kVoiceRibbonDamageTop,
    "Dictation captions must stay above the animation band");
constexpr CODY2D::Rect kSingleAction{103, 269, 260, 50};
constexpr auto kFooterActions = UI::footer_action_row(330);
constexpr CODY2D::Rect kDashboardSingleAction{113, 288, 240, 72};
constexpr auto kDashboardActions = UI::footer_action_row(260, 104);
constexpr uint16_t kWhite = UI::Palette::text;
constexpr uint16_t kAccent = UI::Palette::cyan;
constexpr uint16_t kMuted = UI::Palette::muted;
constexpr uint16_t kOnline = Theme::dashboard_positive;
constexpr uint16_t kAttention = Theme::status_warning_content;
constexpr uint16_t kDivider = Theme::dashboard_track;
constexpr DamageRect kOverviewBounds{73, 79, 393, 380};
constexpr CODY2D::Rect kOverviewHeading{73, 79, 320, 58};
constexpr CODY2D::Rect kOverviewChat{73, 291, 320, 28};

struct OverviewRowLayout {
    const char *label;
    uint16_t center_y;
};
constexpr std::array<OverviewRowLayout, 3> kOverviewRows{{
    {"Codex", 164}, {"Wi-Fi", 216}, {"Battery", 268},
}};

using TextAlignment = UI::TextAlignment;

bool current(const LUNASHELL::ComponentSnapshot &observation)
{
    return observation.health == LUNASHELL::DeviceHealth::Ready && observation.last_error == ESP_OK &&
        observation.data_valid && !observation.data_stale;
}

// text: Bounded caption stored by the presentation owner.
// font: Preferred native font.
// bounds: Full admitted logical text slot.
// color: Native foreground color.
// line: Receives prepared text backed by the caller's buffer.
// alignment: Alignment within the admitted caption slot.
// Exception: Returns the original glyph error or a layout overflow.
esp_err_t prepare_line(const char *text, const CODY2D::MonoFont &font, CODY2D::Rect bounds,
    uint16_t color, CODY2D::TextLine &line, TextAlignment alignment = TextAlignment::Center)
{
    return UI::prepare_text_with_fallback(font, text, bounds, color, line, 64,
        &SceneData::body_font, alignment, true);
}

// text: Bounded action caption.
// bounds: Admitted capsule and hit bounds.
// tone: Selects the shared raised button material.
// action: Receives the prepared control.
// Exception: Returns the original caption preparation error.
esp_err_t prepare_action(const char *text, CODY2D::Rect bounds, UI::ButtonTone tone, CODY2D::CapsuleControl &action)
{
    action.enabled = text[0] != '\0';
    if (!action.enabled) {
        return ESP_OK;
    }
    action.bounds = bounds;
    action.corner_radius = bounds.height < 34 ? bounds.height / 2U : 17;
    const auto accent = standalone_ui_accent();
    UI::style_themed_button(action, tone, accent);
    return prepare_line(text, SceneData::body_font, bounds,
        accent ? UI::ElectricBlue::ink : UI::raised_button_ink(tone), action.caption);
}

// state: Immutable message presentation borrowed until the frame retires.
// strip: Borrowed display tile.
// first_row: Logical y of the tile.
// first_column: Logical x of the tile.
// Exception: Returns the first original glyph or control raster error.
esp_err_t draw_message_rows(const void *state, CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    if (state == nullptr || !static_cast<const PlainView *>(state)->valid) {
        return ESP_ERR_INVALID_STATE;
    }
    const auto &plain = *static_cast<const PlainView *>(state);

#if CONFIG_LUNA_SHELL_CODY_STANDALONE
    if (plain.layout == DeviceMessageLayout::CodexPairingQr && first_row < kPairingTimer.y) {
        const auto error = draw_codex_pairing_qr(kPairingQrBounds, strip, first_row, first_column);
        if (error != ESP_OK) return error;
    }
#endif
    const auto captions = ScreenContent::draw_lines(plain.captions, strip, first_row, first_column);
    if (captions != ESP_OK) return captions;
    for (const auto &action : plain.actions) {
        if (action.enabled) {
            const esp_err_t error = UI::draw_text_action(action, strip, first_row, first_column);
            if (error != ESP_OK) {
                return error;
            }
        }
    }
    return ESP_OK;
}

// plain: Prepared owner storage whose lifetime covers rendering.
// frame: Receives the borrowed message renderer and damage bounds.
// Exception: None.
void attach_message(const PlainView &plain, DeviceFrameContent &frame)
{
    const bool qr = plain.layout == DeviceMessageLayout::CodexPairingQr;
    const auto bounds = qr ? DamageRect{kPairingQrBounds.x, kPairingQrBounds.y, 393, 393} : kMessageBounds;
    ScreenContent::bind(frame.content, bounds, &plain, plain.revision, draw_message_rows, plain.title);
    if (qr) frame.content.bottom_action_bounds = {kPairingTimer.x, kPairingTimer.y,
        kPairingTimer.x + kPairingTimer.width, kPairingTimer.y + kPairingTimer.height};
}

// plain: Retains the original device code, including any separators, until frame retirement.
// Exception: Preserves the first layout failure. Never truncate the code to fit the display.
esp_err_t prepare_pairing_step(PlainView &plain)
{
    const auto &text = plain.text;
    if (plain.layout == DeviceMessageLayout::CodexPairingQr) {
        return UI::prepare_text(Typography::monospace(), text[1].data(), kPairingTimer,
            UI::ElectricBlue::ink, plain.captions[0], 16);
    }

    const auto accent = standalone_ui_accent();
    const bool code = plain.layout == DeviceMessageLayout::CodexPairingCode;
    const bool first = text[3][0] != '\0';
    const bool second = text[4][0] != '\0';
    const bool two_actions = first && second && !code;
    const auto &action_font = two_actions ? Typography::secondary() : Typography::system();
    const auto &prominent = code ? Typography::monospace_large() : Typography::system();
    auto error = UI::prepare_text_with_fallback(prominent, text[1].data(), {73, 149, 320, 50},
        code ? UI::ElectricBlue::ink : accent, plain.captions[0], 31, &Typography::monospace());
    if (error == ESP_OK && text[2][0]) error = UI::prepare_text(Typography::secondary(), text[2].data(),
        {73, 209, 320, 28}, UI::ElectricBlue::ink, plain.captions[1], 31);
    if (error == ESP_OK && text[5][0]) error = UI::prepare_text(Typography::secondary(), text[5].data(),
        {73, 237, 320, 28}, UI::ElectricBlue::ink, plain.captions[2], 31);
    if (error == ESP_OK && first)
        error = UI::prepare_filled_button(plain.actions[0], action_font, text[3].data(),
            two_actions ? kFooterActions[0] : CODY2D::Rect{103, static_cast<uint16_t>(code ? 276 : 298), 260, 52},
            UI::ButtonTone::Primary, accent, true);
    if (error == ESP_OK && second)
        error = UI::prepare_filled_button(plain.actions[1], action_font, text[4].data(),
            code ? CODY2D::Rect{85, 330, 190, 50} :
                two_actions ? kFooterActions[1] : CODY2D::Rect{123, 330, 220, 50},
            UI::ButtonTone::Secondary, accent, true);
    if (error == ESP_OK && code)
        error = UI::prepare_filled_button(plain.actions[2], Typography::system(), "Menu", {281, 330, 100, 50},
            UI::ButtonTone::Secondary, accent, true);
    return error;
}

// data: Canonical observation whose authenticated app presence is aged by its owner.
const char *connection_caption(const DeviceDashboardData &data)
{
    if (data.codex_presence_error != ESP_OK) return "Status unavailable";
    const auto &status = data.codex_presence;
    if (status.codex_app_open) return "Codex connected";
    if (current(status.codex_link) && status.codex_link_state == LUNASHELL::CodexLinkState::Connected) {
        return "PC linked";
    }
    const auto &wifi = data.hardware.wifi;
    if (data.hardware_error == ESP_OK && wifi.connection_state_valid && !wifi.data_stale &&
        (!wifi.connected || !wifi.ip_acquired)) {
        return "Wi-Fi offline";
    }
    if (status.codex_link_state == LUNASHELL::CodexLinkState::Discovering) return "Looking for Codex";
    return "Codex disconnected";
}

struct OverviewStatus {
    const char *text;
    CODY2D::ActionIcon icon;
    uint16_t color;
};

// data: Canonical authenticated app presence and separate PC-link observation.
OverviewStatus overview_codex_status(const DeviceDashboardData &data)
{
    using Icon = CODY2D::ActionIcon;
    using Link = LUNASHELL::CodexLinkState;
    const auto &status = data.codex_presence;
    if (data.codex_presence_error != ESP_OK || status.codex_link.data_stale ||
        (!status.codex_link.data_valid && status.codex_link.last_attempt_at_us <= 0)) {
        return {"Unavailable", Icon::Link, kMuted};
    }
    if (status.codex_app_open) return {"Connected", Icon::Link, kOnline};
    switch (status.codex_link_state) {
    case Link::Connected:
        return current(status.codex_link) ? OverviewStatus{"PC linked", Icon::Link, kAttention} :
            OverviewStatus{"Unavailable", Icon::Link, kMuted};
    case Link::Discovering: return {"Connecting", Icon::Link, kAttention};
    case Link::StartingPairing:
    case Link::Pairing:
    case Link::AwaitingConfirmation: return {"Pairing", Icon::Link, kAttention};
    default: return {"Not connected", Icon::Link, kAttention};
    }
}

// data: Canonical station association, IP acquisition and saved credential state.
OverviewStatus overview_wifi_status(const DeviceDashboardData &data)
{
    using Icon = CODY2D::ActionIcon;
    const auto &wifi = data.hardware.wifi;
    if (data.hardware_error != ESP_OK || !wifi.connection_state_valid || wifi.data_stale) {
        return {"Unavailable", Icon::Wifi, kMuted};
    }
    if (wifi.started && wifi.connected && wifi.ip_acquired && wifi.ip_address[0] != '\0') {
        return {"Connected", Icon::Wifi, kOnline};
    }
    if (!wifi.credentials_configured) return {"Not set up", Icon::WifiOff, kMuted};
    if (wifi.started && (wifi.connected || (wifi.connect_requested && wifi.last_error == ESP_OK))) {
        return {"Connecting", Icon::Wifi, kAttention};
    }
    return {"Offline", Icon::WifiOff, kAttention};
}

// strip: Borrowed display tile, with its absolute origin supplied separately.
// first_row: Tile's first logical y coordinate.
// first_column: Tile's first logical x coordinate.
// bounds: Rectangle in the complete display's logical coordinates.
// color: Native RGB565 fill color.
// Exception: Preserves the native fill error if the clipped rectangle intersects the tile.
esp_err_t fill_overview_rows(CODY2D::Surface strip, uint16_t first_row, uint16_t first_column,
    CODY2D::Rect bounds, uint16_t color)
{
    const int left = std::max<int>(bounds.x, first_column);
    const int right = std::min<int>(bounds.x + bounds.width, first_column + strip.width);
    const int top = std::max<int>(bounds.y, first_row);
    const int bottom = std::min<int>(bounds.y + bounds.height, first_row + strip.height);
    if (left >= right || top >= bottom) return ESP_OK;
    return CODY2D::fill_rect(strip, {static_cast<uint16_t>(left - first_column),
        static_cast<uint16_t>(top - first_row), static_cast<uint16_t>(right - left),
        static_cast<uint16_t>(bottom - top)}, color);
}

// state: Persistent overview preparation, borrowed until the completed frame retires.
// strip: Borrowed display tile retaining its native storage order.
// first_row: Tile's first logical y coordinate.
// first_column: Tile's first logical x coordinate.
// Exception: Returns the first original caption, outline or action draw error.
esp_err_t draw_overview_rows(const void *state, CODY2D::Surface strip, uint16_t first_row, uint16_t first_column)
{
    const auto *overview = static_cast<const DeviceOverviewView *>(state);
    if (overview == nullptr || !overview->valid) return ESP_ERR_INVALID_STATE;
    const auto draw_line = [&](const CODY2D::TextLine &line) {
        return line.valid ? CODY2D::draw_text_rows(line, line.text.length, strip, first_row, first_column) : ESP_OK;
    };
    const auto fill = [&](CODY2D::Rect bounds, uint16_t color) {
        return fill_overview_rows(strip, first_row, first_column, bounds, color);
    };
    auto error = ESP_OK;
    if (error == ESP_OK) error = fill({95, 190, 277, 1}, kDivider);
    if (error == ESP_OK) error = fill({95, 242, 277, 1}, kDivider);
    for (size_t index = 0; error == ESP_OK && index < overview->rows.size(); ++index) {
        const auto &row = overview->rows[index];
        if (row.icon != CODY2D::ActionIcon::None) {
            error = CODY2D::draw_action_icon_rows(row.icon,
                {98, static_cast<uint16_t>(kOverviewRows[index].center_y - 14U), 28, 28},
                row.color, strip, first_row, first_column);
        }
        if (error == ESP_OK) error = draw_line(row.label);
        if (error == ESP_OK) error = draw_line(row.status);
    }
    // Thin outline and terminal remain meaningful even without an admitted level.
    constexpr CODY2D::Rect battery_outline[]{{99, 261, 24, 2}, {99, 273, 24, 2},
        {99, 263, 2, 10}, {121, 263, 2, 10}, {123, 265, 4, 6}};
    const uint16_t battery_color = overview->rows.back().color;
    for (const auto &stroke : battery_outline) {
        if (error != ESP_OK) break;
        error = fill(stroke, battery_color);
    }
    if (error == ESP_OK && overview->battery_level > 0) {
        const auto width = static_cast<uint16_t>(16U * overview->battery_level / 100U);
        if (width != 0) error = fill({103, 265, width, 6}, battery_color);
    }
    if (error == ESP_OK) error = draw_line(overview->chat_line);
    if (error == ESP_OK && overview->record.enabled) {
        error = UI::draw_text_action(overview->record, strip, first_row, first_column);
    }
    return error;
}

// overview: Fully prepared display-owned glyphs, held until frame retirement.
// frame: Receives the flat dashboard renderer and its stable damage envelope.
esp_err_t attach_overview(const DeviceOverviewView &overview, DeviceFrameContent &frame)
{
    frame.content.bounds = kOverviewBounds;
    frame.content.revision = overview.revision;
    frame.content.state = &overview;
    frame.content.draw_rows = draw_overview_rows;
    static constexpr char heading[] = "Device";
    return prepare_styled_title({heading, sizeof(heading) - 1U}, kOverviewHeading, frame.content.heading);
}

// view: Display-owned native text and button layouts.
// frame: Receives the prepared status page.
// data: Current canonical connection, power and voice admission.
// now_us: Monotonic time used to expire received chat metadata.
// Exception: Returns the first original formatting or native geometry failure.
esp_err_t prepare_device_home(DeviceView &view, DeviceFrameContent &frame, const DeviceDashboardData &data,
    int64_t now_us)
{
    view.plain.valid = false;
    auto &overview = view.overview;
    const auto &battery = data.hardware.battery;
    const bool battery_current = data.hardware_error == ESP_OK && current(battery);
    const bool level_valid = battery_current && battery.level_percent_valid &&
        battery.level_percent >= 0 && battery.level_percent <= 100;
    const int16_t level = level_valid ? static_cast<int16_t>(battery.level_percent) : -1;
    char battery_value[16] = "Unavailable";
    if (level_valid) std::snprintf(battery_value, sizeof(battery_value), "%d%%", static_cast<int>(level));
    else if (battery_current && !battery.battery_present) std::snprintf(battery_value, sizeof(battery_value), "Not detected");

    const std::array<OverviewStatus, 3> statuses{{overview_codex_status(data), overview_wifi_status(data),
        {battery_value, CODY2D::ActionIcon::None, !level_valid ? kMuted : level <= 20 ? kAttention : kAccent}}};
    decltype(overview.chat) chat{};
    const auto &activity = data.context.link.activity;
    if (data.codex_presence_error == ESP_OK && data.codex_presence.codex_app_open && current(activity)) {
        const char *title = codex_chat_title_caption(activity, now_us);
        // The existing freshness helper returns the actual buffer only for a current title.
        if (title == activity.title) {
            if (std::strlen(title) < chat.size()) std::snprintf(chat.data(), chat.size(), "%s", title);
            else std::snprintf(chat.data(), chat.size(), "%.26s...", title);
        }
    }

    bool same = overview.valid && overview.battery_level == level && overview.chat == chat &&
        !overview.record.enabled;
    for (size_t index = 0; same && index < overview.rows.size(); ++index) {
        const auto &row = overview.rows[index];
        same = row.icon == statuses[index].icon && row.color == statuses[index].color &&
            std::strcmp(row.value.data(), statuses[index].text) == 0;
    }
    if (same) {
        return attach_overview(overview, frame);
    }
    if (overview.revision == std::numeric_limits<uint32_t>::max()) return ESP_ERR_INVALID_STATE;
    overview.valid = false;
    overview.battery_level = level;
    overview.chat = chat;
    overview.chat_line = {};
    overview.record = {};
    esp_err_t error = ESP_OK;
    for (size_t index = 0; error == ESP_OK && index < overview.rows.size(); ++index) {
        auto &row = overview.rows[index];
        const auto &status = statuses[index];
        const auto &layout = kOverviewRows[index];
        const int written = std::snprintf(row.value.data(), row.value.size(), "%s", status.text);
        if (written < 0 || static_cast<size_t>(written) >= row.value.size()) {
            error = ESP_ERR_INVALID_SIZE;
            break;
        }
        row.icon = status.icon;
        row.color = status.color;
        const auto top = static_cast<uint16_t>(layout.center_y - 20U);
        const CODY2D::Rect label_bounds{140, top, 80, 40};
        const CODY2D::MonoFont *label_face = nullptr;
        error = Typography::label_font(layout.label, label_bounds, Typography::monospace(), label_face);
        if (error == ESP_OK) error = prepare_line(layout.label, *label_face, label_bounds,
            kWhite, row.label, TextAlignment::Left);
        if (error == ESP_OK) {
            error = prepare_line(row.value.data(), Typography::monospace(), {221, top, 151, 40},
                row.color, row.status, TextAlignment::Right);
        }
    }
    if (error == ESP_OK) error = prepare_line(overview.chat.data(), SceneData::body_font,
        kOverviewChat, kMuted, overview.chat_line);
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "Device overview layout failed (%s)", esp_err_to_name(error));
        return error;
    }
    ++overview.revision;
    overview.valid = true;
    return attach_overview(overview, frame);
}

} // namespace

// chrome: Display-owned prepared caption.
// data: Canonical connection state.
// show_connection: Show connection problems; a healthy connected badge is omitted.
// saved_epoch: The last observed UTC timestamp of this disconnected page's saved data.
// Exception: Returns original glyph preparation error.
esp_err_t prepare_device_chrome(DeviceChrome &chrome, const DeviceDashboardData &data,
    bool show_connection, int64_t saved_epoch)
{
    const bool show_problem = show_connection &&
        (data.codex_presence_error != ESP_OK || !data.codex_presence.codex_app_open);
    const char *connection = show_problem && saved_epoch == 0 ? connection_caption(data) : nullptr;
    if (connection != chrome.connection_text || saved_epoch != chrome.saved_epoch) {
        chrome.connection = {};
        const char *caption = connection;
        if (saved_epoch > 0) {
            const auto time = static_cast<std::time_t>(saved_epoch);
            std::tm calendar{};
            if (static_cast<int64_t>(time) != saved_epoch || gmtime_r(&time, &calendar) == nullptr ||
                std::strftime(chrome.saved_text.data(), chrome.saved_text.size(),
                    "Saved %Y-%m-%d %H:%MZ", &calendar) == 0) return ESP_ERR_INVALID_RESPONSE;
            caption = chrome.saved_text.data();
        }
        if (caption != nullptr) {
            const auto error = prepare_status_caption(caption,
                saved_epoch > 0 ? Theme::status_warning_content : kMuted, chrome.connection);
            if (error != ESP_OK) return error;
        }
        chrome.connection_text = connection;
        chrome.saved_epoch = saved_epoch;
        ++chrome.connection_revision;
    }
    return ESP_OK;
}

// chrome: Prepared status caption whose backing string remains live.
// strip: Borrowed display tile.
// first_row: Logical y of the tile.
// first_column: Logical x of the tile.
// status_override: Optional storage failure replacing the shared connection caption, never controls.
// Exception: Returns the original caption raster error.
esp_err_t draw_device_chrome(const DeviceChrome &chrome, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column, const StatusCaption *status_override)
{
    const auto &caption = status_override != nullptr ? *status_override : chrome.connection;
    return caption.valid ? draw_status_caption_rows(caption, strip, first_row, first_column) : ESP_OK;
}

// notice: Persistent presentation retained between display frames.
// battery: Exact threshold warning admitted by the display owner, or none.
// charging: True only during the measured charging edge's short display window.
// home: True on the full-size character surface.
// character_theme: Confirmed stable palette selection.
// appearance: The pet's confirmed palette, including monochrome, for the warning portrait.
// Exception: Propagates the first native preparation error.
esp_err_t prepare_device_power_notice(DevicePowerNotice &notice, const BatteryAlertNotice &battery,
    bool charging, bool home, uint8_t character_theme, const MuseAppearance &appearance)
{
    using namespace ScreenLayout::BatteryNotice;
    if (battery.sequence == notice.sequence && charging == notice.charging &&
        home == notice.home && character_theme == notice.character_theme && notice.appearance == appearance) return ESP_OK;
    if (battery.sequence != 0 || charging) {
        MuseVisualStyle style{};
        style.character_theme = character_theme;
        style.appearance = appearance;
        style.particles.count = 0;
        style.pose.motion = 0;
        style.pose_transition_seconds = 0;
        if (charging) {
            style.face.left_eye = style.face.right_eye = MuseEyeStyle::Happy;
            style.face.mouth = MuseMouthStyle::Smile;
            style.symbol.symbol = MuseSymbol::Heart;
        } else {
            style.pose.eye_openness = 0.38f;
            style.pose.body_y = 3;
            style.face.mouth = MuseMouthStyle::Frown;
        }
        const auto pose = charging ? PixelAvatarPose::Reply : PixelAvatarPose::Idle;
        if (compose_muse_frame(notice.portrait, {pose, 0, 0, kPixelAvatarReactionMs, 0.0f, false, style}) !=
            PixelAvatarComposeStatus::Ok) return ESP_ERR_INVALID_STATE;
        const uint16_t surface = home ? 0 : Theme::surface_pairing;
        notice.portrait.palette[0] = notice.portrait.dim_palette[0] = surface;
        const auto level_bounds = home ? kHomeLevel : kPanelLevel;
        const auto hint_bounds = home ? kHomeHint : kPanelHint;
        notice.level = {};
        if (!charging) {
            std::snprintf(notice.level_text.data(), notice.level_text.size(), ScreenText::kBatteryLevel,
                static_cast<unsigned>(battery.level_percent));
            const auto error = prepare_line(notice.level_text.data(), Typography::system(), level_bounds,
                kAttention, notice.level);
            if (error != ESP_OK) return error;
        }
        const auto error = prepare_line(charging ? ScreenText::kBatteryChargingThanks : ScreenText::kBatteryPlugIn,
            Typography::secondary(), charging ? level_bounds : hint_bounds,
            charging ? kOnline : kWhite, notice.hint);
        if (error != ESP_OK) return error;
    }
    notice.sequence = battery.sequence;
    notice.charging = charging;
    notice.home = home;
    notice.character_theme = character_theme;
    notice.appearance = appearance;
    return ESP_OK;
}

// notice: Prepared overlay, borrowed until display retirement.
// strip: Native writable tile.
// first_row: Tile's logical y origin.
// first_column: Tile's logical x origin.
// Exception: Returns the first original native fill or render error.
esp_err_t draw_device_power_notice(const DevicePowerNotice &notice, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column)
{
    using namespace ScreenLayout::BatteryNotice;
    if (notice.sequence == 0 && !notice.charging) return ESP_OK;
    const bool clear_background =
#if CONFIG_LUNA_SHELL_CODY_STANDALONE
        !notice.home;
#else
        true;
#endif
    auto error = clear_background ? fill_overview_rows(strip, first_row, first_column,
        notice.home ? kHomeArea : kPanel, notice.home ? 0 : Theme::surface_pairing) : ESP_OK;
    if (error == ESP_OK) error = draw_pixel_avatar_rows(notice.portrait,
        notice.home ? kHomePortrait : kPanelPortrait, strip, first_row, first_column);
    if (error == ESP_OK && notice.level.text.length != 0)
        error = CODY2D::draw_text_rows(notice.level, notice.level.text.length, strip, first_row, first_column);
    if (error == ESP_OK)
        error = CODY2D::draw_text_rows(notice.hint, notice.hint.text.length, strip, first_row, first_column);
    return error;
}

// view: Display-owned caption and action storage.
// frame: Receives borrowed layout.
// heading: Main heading.
// status: Primary caption.
// detail: Secondary caption.
// first: Optional primary action.
// second: Optional secondary action.
// extra: Optional third status line.
// layout: Selects compact, dashboard, voice or Codex pairing slots.
// Exception: Returns the original bounded text or preparation error.
esp_err_t prepare_device_message(DeviceView &view, DeviceFrameContent &frame,
    const char *heading, const char *status, const char *detail, const char *first, const char *second,
    const char *extra, DeviceMessageLayout layout)
{
    frame = {};
    view.overview.valid = false;
    auto &plain = view.plain;
    decltype(plain.text) text{};
    const char *const requested[]{heading, status, detail, first, second, extra};
    for (size_t index = 0; index < text.size(); ++index) {
        if (requested[index] == nullptr) {
            continue;
        }
        const int written = std::snprintf(text[index].data(), text[index].size(), "%s", requested[index]);
        if (written < 0 || static_cast<size_t>(written) >= text[index].size()) {
            ESP_LOGE(kTag, "Message caption %u exceeds its storage", static_cast<unsigned>(index));
            return ESP_ERR_INVALID_SIZE;
        }
    }
    if (plain.valid && plain.text == text && plain.layout == layout) {
        attach_message(plain, frame);
        return ESP_OK;
    }
    if (plain.revision == std::numeric_limits<uint32_t>::max()) {
        return ESP_ERR_INVALID_STATE;
    }
    plain.valid = false;
    plain.text = text;
    plain.layout = layout;
    plain.title = {};
    plain.captions = {};
    plain.actions = {};
    for (auto &action : plain.actions) action.enabled = false;

    const bool voice_layout = layout == DeviceMessageLayout::Voice || layout == DeviceMessageLayout::VoiceCountdown;
    const bool voice_failure = layout == DeviceMessageLayout::VoiceFailure;
    const bool voice_result = voice_failure || layout == DeviceMessageLayout::VoiceDelivered;
    const bool pairing_status = layout == DeviceMessageLayout::CodexPairingStatus;
    esp_err_t error = ESP_OK;
    const auto *heading_text = plain.text[0].data();
    if (heading_text[0] != '\0') {
        error = prepare_styled_title({heading_text, static_cast<uint16_t>(std::strlen(heading_text))},
            pairing_status ? CODY2D::Rect{73, 84, 320, 43} :
            voice_layout || voice_result ? kVoiceHeading : kHeading, plain.title, 3, true);
    }
    if (layout == DeviceMessageLayout::CodexPairingIntro || layout == DeviceMessageLayout::CodexPairingCode ||
        layout == DeviceMessageLayout::CodexPairingQr || layout == DeviceMessageLayout::CodexChoice ||
        layout == DeviceMessageLayout::MeterStatus) {
        if (error == ESP_OK) error = prepare_pairing_step(plain);
        if (error != ESP_OK) return error;
        ++plain.revision;
        plain.valid = true;
        attach_message(plain, frame);
        return ESP_OK;
    }
    if (error == ESP_OK) {
        error = prepare_line(plain.text[1].data(), SceneData::body_font,
            pairing_status ? CODY2D::Rect{73, 322, 320, 28} :
            voice_result ? kVoiceResultStatus : voice_layout ? kVoiceStatus : kStatus,
            voice_failure ? kAttention : voice_result ? kOnline : kAccent, plain.captions[0]);
    }
    if (error == ESP_OK) {
        error = prepare_line(plain.text[2].data(), SceneData::body_font,
            pairing_status ? CODY2D::Rect{73, 354, 320, 26} :
            voice_result ? kVoiceResultDetail : voice_layout ? kVoiceDetail : kDetail,
            kMuted, plain.captions[1]);
    }
    if (error == ESP_OK && layout == DeviceMessageLayout::VoiceCountdown) {
        error = prepare_line(plain.text[5].data(), HomeFonts::value_font, kVoiceCountdownDigit, kWhite, plain.captions[2]);
    } else if (error == ESP_OK) {
        const uint16_t top = voice_result ? 326 : layout == DeviceMessageLayout::Dashboard ? 230 : 234;
        error = prepare_line(plain.text[5].data(), SceneData::body_font, {73, top, 320, 27},
            voice_result ? kMuted : kWhite, plain.captions[2]);
    }
    const bool two_actions = plain.text[3][0] != '\0' && plain.text[4][0] != '\0';
    const bool dashboard_actions = layout == DeviceMessageLayout::Dashboard;
    const auto single_bounds = dashboard_actions ? kDashboardSingleAction : kSingleAction;
    const auto &footer = dashboard_actions ? kDashboardActions : kFooterActions;
    const auto primary = voice_layout ? UI::ButtonTone::Positive : UI::ButtonTone::Primary;
    const auto secondary = voice_layout ? UI::ButtonTone::Attention : UI::ButtonTone::Secondary;
    if (error == ESP_OK) {
        error = prepare_action(plain.text[3].data(), two_actions ? footer[0] : single_bounds, primary, plain.actions[0]);
    }
    if (error == ESP_OK) {
        error = prepare_action(plain.text[4].data(), two_actions ? footer[1] : single_bounds, secondary, plain.actions[1]);
    }
    if (dashboard_actions && !two_actions) {
        for (auto &action : plain.actions) {
            if (action.enabled) action.corner_radius = action.bounds.height / 2U;
        }
    }
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "Message layout failed (%s)", esp_err_to_name(error));
        return error;
    }
    ++plain.revision;
    plain.valid = true;
    attach_message(plain, frame);
    return ESP_OK;
}

// view: Stable glyph and action buffers whose lifetime covers native frame retirement.
// frame: Receives the live-only warning with bounded native controls.
// model: Current warned expiry; no saved snapshot is consulted.
// Exception: Preserves UTC conversion, bounded formatting and native preparation errors.
esp_err_t prepare_device_voucher_warning(DeviceView &view, DeviceFrameContent &frame, const DeviceModel &model)
{
    const auto expiry = model.vouchers.warning_expiry;
    if (expiry == 0 || pending_device_voucher_warning(model) != expiry) return ESP_ERR_INVALID_STATE;
    char date[32]{};
    char time[32]{};
    const auto instant = static_cast<time_t>(expiry);
    std::tm calendar{};
    if (static_cast<uint64_t>(instant) != expiry || gmtime_r(&instant, &calendar) == nullptr) {
        return ESP_ERR_INVALID_STATE;
    }
    if (std::strftime(date, sizeof(date), "%Y-%m-%d", &calendar) == 0 ||
        std::strftime(time, sizeof(time), "%H:%M:%S UTC", &calendar) == 0) {
        return ESP_ERR_INVALID_SIZE;
    }
    return prepare_device_message(view, frame, "Reset voucher expiring", date, time,
        "Dismiss", nullptr, "Expires within 24 hours",
        DeviceMessageLayout::Dashboard);
}

// view: Presentation matching the last retired frame.
// point: Logical input position.
int device_action_at(const DeviceView &view, CODY2D::Point point)
{
    if (view.overview.valid) return CODY2D::capsule_contains(view.overview.record, point) ? 1 : 0;
    if (!view.plain.valid) {
        return 0;
    }
    for (size_t index = 0; index < view.plain.actions.size(); ++index) {
        if (CODY2D::capsule_contains(view.plain.actions[index], point)) {
            return static_cast<int>(index + 1U);
        }
    }
    return 0;
}

// view: Retained presentation state.
// frame: Receives prepared content.
// screen: Selected dashboard route.
// interval: Selected token history time window.
// data: Current read-only device model projection.
// now_us: Monotonic time for countdown and title freshness.
// vouchers: Live expiry viewport for Credits, empty on other routes.
// quota_hidden: Off phase of the Meter percentage alert.
// Exception: Returns the original preparation or unsupported screen error.
esp_err_t prepare_device_dashboard(DeviceView &view, DeviceFrameContent &frame,
    WidgetScreen screen, TokenHistoryInterval interval, const DeviceDashboardData &data, int64_t now_us,
    const VoucherList &vouchers, bool quota_hidden)
{
    frame = {};
    if (screen == WidgetScreen::Device) {
        return prepare_device_home(view, frame, data, now_us);
    }
    view.overview.valid = false;
    view.plain.valid = false;
    const auto &title_font = SceneData::title_font;
    const auto &body_font = SceneData::body_font;
    if (screen == WidgetScreen::TokenHistory) {
        return prepare_token_history(interval, data.intervals, title_font, body_font, view.history, frame.content, &data.history_local);
    }
    if (screen == WidgetScreen::Reset) {
        const bool saved = device_saved_page_epoch(data, screen) > 0;
        return view.countdown.prepare(saved ? data.saved.weekly : data.weekly, data.clock, now_us,
            title_font, body_font, frame.content, &data.reset_local, saved, false, quota_hidden);
    }

    if (screen == WidgetScreen::Context) {
        return prepare_context_dashboard(data.context, title_font, body_font, view.account, frame.content);
    }

    using Page = AccountDashboardPage;
    Page page;
    switch (screen) {
    case WidgetScreen::Limits: page = Page::QuotaWindows; break;
    case WidgetScreen::Today: page = Page::Today; break;
    case WidgetScreen::LastSevenDays: page = Page::LastSevenDays; break;
    case WidgetScreen::Credits: page = Page::Credits; break;
    case WidgetScreen::Account: page = Page::Account; break;
    default: return ESP_ERR_INVALID_ARG;
    }
    return prepare_account_dashboard(page, data.details, data.weekly, data.clock, title_font, body_font,
        view.account, frame.content, device_saved_page_epoch(data, screen) > 0 ? &data.saved : nullptr, vouchers);
}

// view: Persistent information presentation, changed after the previous frame retires.
// frame: Receives native content only; navigation belongs to the display owner.
// model: Canonical diagnostics and build identity supplied by the device owner.
// page: Selected information page supplied separately by navigation.
// Exception: Preserves original formatting and native geometry failures.
esp_err_t prepare_device_info(DeviceView &view, DeviceFrameContent &frame, const DeviceModel &model, InfoPage page)
{
    frame = {};
    view.overview.valid = false;
    view.plain.valid = false;
    SystemInfoInput input{};
    input.page = page;
    input.diagnostics = &model.diagnostics;
    input.diagnostics_error = model.diagnostics_error;
    input.build = model.dashboard.build;
    input.image_version = model.dashboard.build_version;
    input.uptime_seconds = model.dashboard.uptime_seconds;
    input.previous_uptime_seconds = model.dashboard.previous_uptime_seconds;
    input.previous_uptime_valid = model.dashboard.previous_uptime_valid;
    return prepare_system_info(input, SceneData::title_font, SceneData::body_font, view.info, frame.content);
}

// view: Retained presentation state.
// frame: Receives prepared content.
// voice: Canonical recording state.
// Exception: Returns the original caption or geometry error.
esp_err_t prepare_device_voice(DeviceView &view, DeviceFrameContent &frame,
    const LUNASHELL::VoiceInputObservation &voice)
{
    using Phase = LUNASHELL::VoiceInputPhase;
    // status: Current voice phase caption.
    // detail: Optional instruction or original error.
    // first: Optional Send action.
    // second: Optional Cancel action.
    // Exception: Preserves the native layout error.
    const auto prepare = [&](const char *status, const char *detail = "", const char *first = nullptr,
                             const char *second = nullptr) {
        const bool has_destination = voice.destination_title[0] != '\0';
        using Mode = LUNASHELL::VoiceInputMode;
        const char *title = voice.mode == Mode::Ask ? "Ask Cody" : voice.mode == Mode::Live ? "Live conversation" :
            has_destination ? "Dictation to" : "Dictation";
        return prepare_device_message(view, frame, title, status,
            has_destination ? voice.destination_title : detail, first, second, has_destination ? detail : "",
            DeviceMessageLayout::Voice);
    };
    char detail[32]{};
    switch (voice.phase) {
    case Phase::Idle:
        return prepare("Recording unavailable");
    case Phase::Preparing:
        return prepare("Preparing", voice.destination_title[0] == '\0' ? "Finding destination" : "", nullptr, "Cancel");
    case Phase::StartCountdown:
    case Phase::SendCountdown: {
        if (voice.countdown_seconds < 1 || voice.countdown_seconds > 3) return ESP_ERR_INVALID_RESPONSE;
        const char digit[]{static_cast<char>('0' + voice.countdown_seconds), '\0'};
        return prepare_device_message(view, frame, "Voice recording",
            voice.phase == Phase::StartCountdown ? "Recording starts in" : "Sending in",
            voice.destination_title, nullptr, "Cancel", digit, DeviceMessageLayout::VoiceCountdown);
    }
    case Phase::AwaitingPc:
        return prepare("Waiting for PC", "", nullptr, "Cancel");
    case Phase::Listening:
        // The capture owner checks for PCM on release. Its public observation
        // does not publish the private buffer size for every incoming block.
        if (voice.mode == LUNASHELL::VoiceInputMode::Live)
            return prepare(voice.reply_playing ? "Cody is speaking" : "Listening", "", "Finish",
                voice.reply_playing ? "Interrupt" : "Cancel");
        if (voice.mode == LUNASHELL::VoiceInputMode::Ask) return prepare("Listening", "Hold + release BOOT", "Send", "Cancel");
        return prepare("Listening", "", "Send", "Cancel");
    case Phase::Sending:
        if (voice.mode == LUNASHELL::VoiceInputMode::Live) return prepare("Finishing");
        if (voice.mode == LUNASHELL::VoiceInputMode::Ask) return prepare("Sending audio", "", nullptr, "Stop");
        return prepare("Sending audio");
    case Phase::Cancelling:
        return prepare("Cancelling");
    case Phase::Received:
        if (voice.mode == LUNASHELL::VoiceInputMode::Live) return prepare("Finishing");
        if (voice.mode == LUNASHELL::VoiceInputMode::Ask)
            return prepare(voice.reply_playing ? "Cody is speaking" : "Waiting for reply", "", nullptr, "Stop");
        return prepare("On your PC", "Waiting for Codex");
    case Phase::Delivered:
        if (voice.mode != LUNASHELL::VoiceInputMode::Dictation) return prepare("Finished");
        return prepare_device_message(view, frame, "Dictation", "Sent to Codex", voice.destination_title,
            nullptr, nullptr, "", DeviceMessageLayout::VoiceDelivered);
    case Phase::Cancelled:
        return prepare("Discarded");
    case Phase::Unconfirmed:
        return prepare("Delivery unconfirmed", "Check on your PC");
    case Phase::Failed: {
        std::snprintf(detail, sizeof(detail), "Error 0x%lx", static_cast<unsigned long>(voice.error));
        // The owner already returns after three seconds. A terminal failure has
        // no retry/dismiss capability; do not expose a button that cancels again.
        const bool rejected = voice.failure == LUNASHELL::VoiceInputFailure::PcRejected;
        const bool reply_failed = voice.failure == LUNASHELL::VoiceInputFailure::PcReply;
        const bool destination = voice.failure == LUNASHELL::VoiceInputFailure::Destination;
        const char *destination_status = voice.error == ESP_ERR_NOT_SUPPORTED ? "Chat title unsupported" : "Chat unavailable";
        const char *status = destination ? destination_status : rejected ? "PC rejected audio" :
            voice.failure == LUNASHELL::VoiceInputFailure::Microphone ? "Microphone failed" :
            reply_failed ? "Voice reply failed" :
            voice.failure == LUNASHELL::VoiceInputFailure::Playback ? "Playback failed" :
            voice.failure == LUNASHELL::VoiceInputFailure::Transport ? "Audio link failed" : "Audio failed";
        using Mode = LUNASHELL::VoiceInputMode;
        const char *title = voice.mode == Mode::Ask ? "Ask Cody" :
            voice.mode == Mode::Live ? "Live conversation" : "Dictation";
        return prepare_device_message(view, frame, title, status,
            destination ? "Check Codex chat on PC" :
            reply_failed ? "Check OpenAI on PC" : rejected ? "Check audio on PC" : "Returning to your screen",
            nullptr, nullptr, detail, DeviceMessageLayout::VoiceFailure);
    }
    }
    return ESP_ERR_INVALID_ARG;
}

// view: Retained presentation state.
// frame: Receives prepared content.
// observed: Canonical diagnostics projection.
// available: True when the projection was read successfully.
// Exception: Returns the original caption or geometry error.
esp_err_t prepare_device_diagnostics(DeviceView &view, DeviceFrameContent &frame,
    const LUNASHELL::DiagnosticsObservation &observed, bool available)
{
    if (!available) {
        return prepare_device_message(view, frame, "Diagnostics", "System data unavailable", "", "OK");
    }

    char cpu[32] = "CPU unavailable";
    const auto &processor = observed.processor;
    if (current(processor) && processor.cores[0].utilization_available) {
        const unsigned first = processor.cores[0].utilization_percent;
        if (processor.core_count > 1 && processor.cores[1].utilization_available) {
            std::snprintf(cpu, sizeof(cpu), "CPU1 %u%%  /  CPU2 %u%%", first,
                static_cast<unsigned>(processor.cores[1].utilization_percent));
        } else {
            std::snprintf(cpu, sizeof(cpu), "CPU1 %u%%", first);
        }
    }
    char memory[32] = "Memory unavailable";
    if (current(observed.memory)) {
        std::snprintf(memory, sizeof(memory), "Free heap %lu KiB",
            static_cast<unsigned long>(observed.memory.heap_free_bytes / 1024U));
    }
    return prepare_device_message(view, frame, "Diagnostics", cpu, memory, "OK");
}

} // namespace CODY
