#pragma once

#include <array>

#include "CODY_account_dashboard.hpp"
#include "CODY_battery_alerts.hpp"
#include "CODY_pet_service.hpp"
#include "CODY_system_info.hpp"
#include "CODY_token_history.hpp"
#include "CODY_widget_state.hpp"
#include "LUNASHELL_device_snapshot.hpp"
#include "LUNASHELL_assistant_service.hpp"
#include "LUNASHELL_build_metadata.hpp"

namespace CODY {

struct DeviceUiModel;

// Canonical model projections. The display renderer borrows these read-only.
struct DeviceDashboardData {
    PetObservation pet{};
    LUNASHELL::AssistantCatalog assistants{};
    esp_err_t assistants_error = ESP_ERR_INVALID_STATE;
    LUNASHELL::CodexWeeklyLimitSnapshot weekly{};
    LUNASHELL::CodexAccountSnapshot details{};
    LUNASHELL::CodexVoucherSnapshot vouchers{};
    LUNASHELL::CodexSavedSnapshot saved{};
    LUNASHELL::CodexTokenIntervalsSnapshot intervals{};
    LUNASHELL::ClockSnapshot clock{};
    LUNASHELL::HardwareStatus hardware{};
    LUNASHELL::CodexPresenceStatus codex_presence{};
    esp_err_t hardware_error = ESP_ERR_INVALID_STATE;
    esp_err_t codex_presence_error = ESP_ERR_INVALID_STATE;
    LUNASHELL::CodexTechnicalObservation context{};
    LUNASHELL::ClockLocalCalendar reset_local{};
    TokenHistoryLocalRange history_local{};
    const LUNASHELL::FirmwareBuildMetadata *build = nullptr;
    const char *build_version = nullptr;
    uint32_t uptime_seconds = 0;
    uint32_t previous_uptime_seconds = 0;
    bool previous_uptime_valid = false;
    bool voice_ready = false;
};

// Exact UTC instants identify warnings; the read-only list keeps every reported row.
// This bounded, volatile state is deliberately absent from the saved account schema.
struct VoucherModel {
    std::array<uint32_t, LUNASHELL::CodexVoucherSnapshot::kMaximumExpiries> expiries{};
    std::array<uint32_t, LUNASHELL::CodexVoucherSnapshot::kMaximumExpiries> dismissed{};
    uint64_t series = 0;
    uint32_t warning_expiry = 0;
    uint8_t expiry_count = 0;
    uint8_t dismissed_count = 0;
};
static_assert(sizeof(VoucherModel) <= 96, "Voucher cards and dismissal identities stay bounded in RAM");

// Consumer projections of device/domain owners, with their actual source errors.
// Routes, gesture recognition, character animation and settings live elsewhere.
struct DeviceModel {
    DeviceDashboardData dashboard{};
    VoucherModel vouchers{};
    LUNASHELL::DiagnosticsObservation diagnostics{};
    esp_err_t diagnostics_error = ESP_ERR_INVALID_STATE;
    BatteryAlertModel battery{};
    LUNASHELL::CodexInboxSnapshot inbox{};
    LUNASHELL::MotionPowerObservation motion{};
#if CONFIG_LUNASHELL_BUILD_ENABLE_VOICE_INPUT
    LUNASHELL::VoiceSnapshot voice{};
#endif
};

// data: Receives independent pet, hardware, assistant and legacy account observations.
void update_device_observations(DeviceDashboardData &data);

// data: Canonical live voucher projection and authenticated app presence.
bool device_voucher_expiries_current(const DeviceDashboardData &data);

// model: Refreshes exact expiry identities without retaining stale dates for presentation.
void update_device_vouchers(DeviceModel &model);

// model: Current live dates, trusted clock and per-account dismissal identities.
uint32_t pending_device_voucher_warning(const DeviceModel &model);

// model: Receives a once-per-expiry dismissal for the current account and uptime.
void dismiss_device_voucher_warning(DeviceModel &model);

// model: Current reported dates.
// first_row: UI-owned viewport offset, clamped before applying the step.
// step: Explicit up/down movement through the list; it stops at the ends.
void step_device_voucher(const VoucherModel &model, uint8_t &first_row, WidgetStep step);

// model: Current live list; exposes only the rows that fit on Credits.
// first_row: UI-owned viewport offset, bounded to the current reported rows.
VoucherList project_device_voucher_list(const DeviceModel &model, uint8_t first_row);

// data: Historical data admitted for the retained pairing while Codex is unavailable.
// screen: Current dashboard page, used to select its independent saved source.
int64_t device_saved_page_epoch(const DeviceDashboardData &data, WidgetScreen screen);

// model: Canonical battery observations and threshold acknowledgements.
// ui: Retains the visible notice and its display dwell.
// now_us: Monotonic clock for notice expiration.
void update_device_battery(DeviceModel &model, DeviceUiModel &ui, int64_t now_us);

// Projects the currently valid perimeter fill, in basis points.
uint16_t device_allowance_ring(const DeviceDashboardData &data);
uint16_t device_weekly_reset_ring(const DeviceDashboardData &data);

// data: Persistent canonical projections for the dashboard and current turn.
void update_device_statistics(DeviceDashboardData &data);

// data: Current and separately saved observations, owned by the display worker.
// preferences: Stored user choices, copied before filtering for data availability.
// now_us: Monotonic time for chat and context coherence.
WidgetVisibility available_device_statistics(const DeviceDashboardData &data, WidgetVisibility preferences, int64_t now_us);

// data: Dashboard observations and cached calendar conversions.
// screen: Selected, data-qualified page.
// interval: Selected history window.
void project_device_statistics_calendar(DeviceDashboardData &data, WidgetScreen screen, TokenHistoryInterval interval);

// data: Aged canonical history with explicit missing slots.
// interval: Window to inspect for at least one measured count, including zero.
bool device_history_has_data(const DeviceDashboardData &data, TokenHistoryInterval interval);

// model: Retains the one canonical diagnostics projection.
// page: Selected UI page; it is never stored in the device observation model.
// Exception: Preserves snapshot read failures; immutable Firmware/ProjectLink pages need no acquisition.
esp_err_t read_device_info(DeviceModel &model, InfoPage page);

// Boot owner captures the previous RTC sample before the worker overwrites it.
void initialize_device_uptime(DeviceDashboardData &data);
// Worker updates the current projection once per second, with no flash write.
void update_device_uptime(DeviceDashboardData &data, int64_t now_us);

struct DeviceNavigationUpdate {
    esp_err_t motion_error = ESP_ERR_NOT_SUPPORTED;
    bool shaken = false;
};

// model: Receives the canonical projection shared by gestures and dictation artwork.
// ui: Retains gesture recognition and navigation visibility, independently of observations.
// now_us: Monotonic time shared by touch, gesture recognition and the frame owner.
// shake_allowed: Whether the current display route admits motion navigation.
DeviceNavigationUpdate update_device_navigation(DeviceModel &model, DeviceUiModel &ui, int64_t now_us,
    [[maybe_unused]] bool shake_allowed);

} // namespace CODY
