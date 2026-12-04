#pragma once

#include <array>
#include <cstdint>

#include "CODY_account_dashboard.hpp"
#include "CODY_reset_countdown_screen.hpp"
#include "CODY_token_history.hpp"
#include "CODY_widget_state.hpp"
#include "CODY_device_model.hpp"
#include "CODY_status_overlay.hpp"
#include "CODY_screensaver.hpp"
#include "CODY_system_info.hpp"
#include "CODY_title_style.hpp"
#include "CODY_pixel_avatar.hpp"

namespace CODY {

enum class DeviceMessageLayout : uint8_t { Compact, Dashboard, Voice, VoiceCountdown, VoiceDelivered, VoiceFailure };

// The display owner retains prepared text and controls until its frame retires.
struct PlainView {
    std::array<std::array<char, 32>, 6> text{};
    StyledTitle title{};
    std::array<CODY2D::TextLine, 3> captions{};
    std::array<CODY2D::CapsuleControl, 2> actions{};
    uint32_t revision = 0;
    DeviceMessageLayout layout = DeviceMessageLayout::Compact;
    bool valid = false;
};

// A flat Device dashboard uses its own prepared glyphs and one optional action.
struct DeviceOverviewView {
    struct Row {
        std::array<char, 16> value{};
        CODY2D::TextLine label{};
        CODY2D::TextLine status{};
        CODY2D::ActionIcon icon = CODY2D::ActionIcon::None;
        uint16_t color = 0;
    };
    std::array<Row, 3> rows{};
    std::array<char, 30> chat{};
    CODY2D::TextLine chat_line{};
    CODY2D::CapsuleControl record{};
    uint32_t revision = 0;
    int16_t battery_level = -1;
    bool valid = false;
};
static_assert(sizeof(DeviceOverviewView) <= 640, "Keep the flat dashboard preparation bounded");

inline constexpr DamageRect kDeviceChromeConnectionBounds = kStatusCaptionBounds;

struct DeviceChrome {
    std::array<char, 32> saved_text{};
    StatusCaption connection{};
    const char *connection_text = nullptr;
    int64_t saved_epoch = 0;
    uint32_t connection_revision = 0;
};

// The warning retains one indexed frame until all display transfers retire.
struct DevicePowerNotice {
    PixelAvatarFrame portrait{};
    std::array<char, 16> level_text{};
    CODY2D::TextLine level{};
    CODY2D::TextLine hint{};
    uint32_t sequence = 0;
    uint8_t character_theme = 0;
    bool charging = false;
    bool home = false;
};

struct DeviceView {
    ScreensaverPresentation screensaver{};
    PlainView plain{};
    DeviceOverviewView overview{};
    DeviceChrome chrome{};
    DevicePowerNotice power_notice{};
    ResetCountdownScreen countdown{};
    AccountDashboardPresentation account{};
    TokenHistoryPresentation history{};
    SystemInfoPresentation info{};
};

struct DeviceFrameContent {
    SceneContent content{};
};

// Model values are projected to stable glyph buffers; chrome has no interaction state.
esp_err_t prepare_device_chrome(DeviceChrome &chrome, const DeviceDashboardData &data,
    bool show_connection, int64_t saved_epoch = 0);
// status_override: Optional higher-priority storage failure in the shared status-caption slot.
esp_err_t draw_device_chrome(const DeviceChrome &chrome, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column, const StatusCaption *status_override = nullptr);

// notice: Persistent presentation retained between display frames.
// battery: Exact threshold warning admitted by the display owner.
// charging: Current, brief acknowledgment of measured charging.
// home: Whether the surface has the full-size Cody.
// character_theme: Confirmed selection for the shared artwork.
// Exception: Returns any avatar composition or text preparation error.
esp_err_t prepare_device_power_notice(DevicePowerNotice &notice, const BatteryAlertNotice &battery,
    bool charging, bool home, uint8_t character_theme);

// notice: Prepared overlay, borrowed until display retirement.
// strip: Native writable tile.
// first_row: Tile's logical y origin.
// first_column: Tile's logical x origin.
// Exception: Returns the first original native fill or render error.
esp_err_t draw_device_power_notice(const DevicePowerNotice &notice, CODY2D::Surface strip,
    uint16_t first_row, uint16_t first_column);

// All text is bounded and copied. Empty optional strings omit their line or action.
esp_err_t prepare_device_message(DeviceView &view, DeviceFrameContent &frame,
    const char *heading, const char *status, const char *detail = "",
    const char *first = nullptr, const char *second = nullptr, const char *extra = "",
    DeviceMessageLayout layout = DeviceMessageLayout::Compact);

// view: Persistent captions and visible controls for a live voucher warning.
// frame: Receives the bounded warning with the exact UTC time.
// model: Canonical live snapshot and selected warning expiry.
// Exception: Preserves original UTC conversion, formatting and native preparation errors.
esp_err_t prepare_device_voucher_warning(DeviceView &view, DeviceFrameContent &frame, const DeviceModel &model);

// Returns 1 for the first action, 2 for the second, or 0 outside enabled controls.
int device_action_at(const DeviceView &view, CODY2D::Point point);

// Prepares the selected page from its read-only model projection.
esp_err_t prepare_device_dashboard(DeviceView &view, DeviceFrameContent &frame,
    WidgetScreen screen, TokenHistoryInterval interval, const DeviceDashboardData &data, int64_t now_us,
    const VoucherList &vouchers = {});

// view: Retained account presentation used by the Counter pages.
// frame: Receives the prepared content and its draw callback.
// data: Current device clock and the live and last-known balance for this device.
// credit_budget: Zero selects the balance page. A positive value selects the percentage page.
// Exception: Returns the original native preparation error.
esp_err_t prepare_device_credit_counter(DeviceView &view, DeviceFrameContent &frame,
    const DeviceDashboardData &data, uint32_t credit_budget);

// view: Persistent glyph and geometry owner for System, Memory and Firmware.
// frame: Receives the native central content without controls or the shared perimeter.
// model: Read-only canonical diagnostics and immutable build identity.
// page: Selected information page owned by navigation, independent of device data.
// Exception: Preserves original bounded-caption or native preparation errors.
esp_err_t prepare_device_info(DeviceView &view, DeviceFrameContent &frame, const DeviceModel &model, InfoPage page);

// Presents the owner-published voice phase. Session admission remains with the runtime.
esp_err_t prepare_device_voice(DeviceView &view, DeviceFrameContent &frame,
    const LUNASHELL::VoiceInputObservation &voice);

// Presents measured processor and heap data with explicit unavailable fields.
esp_err_t prepare_device_diagnostics(DeviceView &view, DeviceFrameContent &frame,
    const LUNASHELL::DiagnosticsObservation &observed, bool available);

} // namespace CODY
