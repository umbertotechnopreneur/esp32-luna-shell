// Read-only PC-source projections. All artwork comes from the firmware presenters.
#include "CODY_codex_browser.hpp"
#include "CODY_codex_panels.hpp"
#include "CODY_device_view.hpp"
#include "CODY_perimeter_rings.hpp"
#include "CODY_technical_panels.hpp"
#include "LUNASHELL_snapshot_aging.hpp"
#include "esp_timer.h"
#include "scene_data.hpp"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <iterator>
#include <mutex>

#if defined(_WIN32)
#define CODY_PLUGIN_EXPORT extern "C" __declspec(dllexport)
#else
#define CODY_PLUGIN_EXPORT extern "C" __attribute__((visibility("default")))
#endif

namespace {
using namespace CODY;
using namespace LUNASHELL;

// -1 distinguishes unavailable from measured zero for every numeric field.
struct PcObservation {
    uint32_t abi;
    int32_t page, connected, available, call_count, compaction_state;
    int64_t weekly_remaining_bps, weekly_reset_epoch, weekly_age_ms;
    int64_t short_remaining_bps, short_reset_epoch, short_minutes, short_age_ms;
    int64_t today_tokens, today_utc_day, account_age_ms;
    int64_t context_used, context_capacity, cumulative_tokens, usage_age_ms, activity_age_ms;
    int64_t utc_epoch, utc_offset_minutes, compaction_age_ms, turn_elapsed_ms;
    uint64_t compaction_sequence;
    char chat_id[65], turn_id[65], chat_title[256], model[129], phase[24], action[193], calls[3][129];
    uint8_t call_kinds[3];
    uint16_t image_total;
    uint8_t thumbnail_count;
    const uint16_t *thumbnails;
};

constexpr size_t kSide = 466;
constexpr size_t kPixels = kSide * kSide;

// sample: Receives an explicitly observed source value.
// now: Monotonic clock at receipt, used only with the original source age.
void measured(ComponentSnapshot &sample, int64_t now)
{
    sample.data_valid = true;
    sample.health = DeviceHealth::Ready;
    sample.last_error = ESP_OK;
    sample.last_attempt_at_us = sample.last_success_at_us = now;
}

// value: Explicit native source phase token; unknown phases remain unavailable.
CodexActivityState phase(const char *value)
{
    using P = CodexActivityState;
    struct Entry { const char *key; P phase; };
    constexpr Entry phases[]{{"active", P::Active}, {"working", P::Working}, {"running", P::Running},
        {"editing", P::Editing}, {"ready", P::ResponseReady}, {"paused", P::Paused},
        {"interrupted", P::Interrupted}, {"ended", P::Ended}, {"none", P::None}};
    for (const auto &entry : phases) if (std::strcmp(value, entry.key) == 0) return entry.phase;
    return P::Unavailable;
}

// value: Source-supplied count, or -1 when unavailable.
// stale: Whether the independent source observation has expired.
PanelMetric metric(int64_t value, bool stale)
{
    if (value < 0) return {};
    return {static_cast<uint64_t>(value), stale ? PanelValueState::Stale : PanelValueState::Current};
}

// pc: Source-checked view from the broker or the explicit local session reader.
// now: Local receive clock.
// data: Empty projection owned by this one drawing operation.
void account_data(const PcObservation &pc, int64_t now, DeviceDashboardData &data)
{
    using namespace std::chrono;
    if (pc.utc_epoch > 0 && pc.utc_offset_minutes >= -840 && pc.utc_offset_minutes <= 840) {
        auto &clock = data.clock;
        measured(clock, now);
        clock.utc_epoch_seconds = pc.utc_epoch;
        clock.preferences_valid = clock.utc_offset_valid = true;
        clock.timezone = ClockTimezone::FixedOffset;
        clock.utc_offset_minutes = static_cast<int16_t>(pc.utc_offset_minutes);
        const auto offset = minutes(pc.utc_offset_minutes);
        const auto local = sys_seconds(seconds(pc.utc_epoch) + offset);
        const auto day = floor<days>(local);
        const year_month_day ymd(day);
        const hh_mm_ss time(local - day);
        clock.local_year = static_cast<int>(ymd.year());
        clock.local_month = static_cast<unsigned>(ymd.month());
        clock.local_day = static_cast<unsigned>(ymd.day());
        clock.local_minute = static_cast<uint16_t>(time.hours().count() * 60 + time.minutes().count());
        clock.local_weekday = weekday(day).c_encoding();
        if (pc.weekly_reset_epoch > 0) {
            const auto reset = sys_seconds(seconds(pc.weekly_reset_epoch) + offset);
            const auto reset_day = floor<days>(reset);
            const year_month_day date(reset_day);
            const hh_mm_ss time_left(reset - reset_day);
            auto &out = data.reset_local;
            out.utc_epoch_seconds = pc.weekly_reset_epoch;
            out.timezone = clock.timezone;
            out.utc_offset_minutes = clock.utc_offset_minutes;
            out.year = static_cast<int>(date.year());
            out.month = static_cast<unsigned>(date.month());
            out.day = static_cast<unsigned>(date.day());
            out.hour = static_cast<uint8_t>(time_left.hours().count());
            out.minute = static_cast<uint8_t>(time_left.minutes().count());
        }
    }
    if (!pc.available) return;
    if (pc.weekly_remaining_bps >= 0 && pc.weekly_age_ms >= 0) {
        auto &weekly = data.weekly;
        measured(weekly, now);
        weekly.reset_unix_seconds = std::max<int64_t>(0, pc.weekly_reset_epoch);
        weekly.remaining_basis_points = static_cast<uint16_t>(pc.weekly_remaining_bps);
        weekly.source_age_at_receive_ms = static_cast<uint32_t>(pc.weekly_age_ms);
        age_codex_account_sample(weekly, weekly.source_age_at_receive_ms, true, now);
    }
    auto &account = data.details;
    const int64_t age = pc.page == 3 ? pc.account_age_ms : pc.short_age_ms;
    if (age < 0) return;
    if (pc.page == 3 && pc.today_tokens >= 0 && pc.today_utc_day > 0) {
        measured(account, now);
        account.anchor_unix_day = static_cast<uint32_t>(pc.today_utc_day);
        account.daily_tokens[CodexAccountSnapshot::kDailyBucketCount - 1] = pc.today_tokens;
        account.daily_valid_mask = 1U << (CodexAccountSnapshot::kDailyBucketCount - 1);
    } else if (pc.page == 1 && pc.short_remaining_bps >= 0 && pc.short_minutes > 0) {
        measured(account, now);
        account.short_remaining_basis_points = static_cast<uint16_t>(pc.short_remaining_bps);
        account.short_window_minutes = static_cast<uint16_t>(pc.short_minutes);
        account.short_reset_unix_seconds = std::max<int64_t>(0, pc.short_reset_epoch);
    }
    account.source_age_at_receive_ms = static_cast<uint32_t>(age);
    age_codex_account_sample(account, account.source_age_at_receive_ms, true, now);
}

// pc: Validated source projection. A closed link and a selected local session are independent.
// view: Retains all borrowed fonts and captions through raster retirement.
// turn: Retained firmware current-turn detail presenter.
// cody: Retained firmware Cody now presenter.
// browser: Retained firmware tool-list presenter.
// data: Bounded projection of measurements owned by the selected PC source.
// frame: Receives the native screen content for the requested page.
// now: Monotonic receipt time.
// Exception: Returns the original preparation or validation error.
esp_err_t prepare(const PcObservation &pc, DeviceView &view, CodexPanelView &turn, CodyNowView &cody, CodexBrowser &browser,
    DeviceDashboardData &data, DeviceFrameContent &frame, int64_t now)
{
    account_data(pc, now, data);
    const bool has_chat = pc.available && pc.chat_id[0];
    const bool current_activity = has_chat && pc.activity_age_ms >= 0 && pc.activity_age_ms < 120000;
    auto &observation = data.context;
    auto &activity = observation.link.activity;
    if (has_chat) {
        measured(activity, now);
        std::strcpy(activity.chat_id, pc.chat_id);
        std::strcpy(activity.title, pc.chat_title);
        activity.title_state = pc.chat_title[0] ? CodexChatTitleState::Current : CodexChatTitleState::Unavailable;
        activity.title_error = pc.chat_title[0] ? ESP_OK : ESP_ERR_NOT_FOUND;
        activity.state = phase(pc.phase);
        std::strcpy(activity.description, pc.action);
        activity.revision = 1;
        if (pc.turn_id[0]) {
            auto &technical = observation.technical;
            measured(technical, now);
            std::strcpy(technical.chat_id, pc.chat_id);
            std::strcpy(technical.turn_id, pc.turn_id);
            technical.revision = activity.revision;
            technical.received_at_us = now;
            technical.compaction_valid = pc.compaction_state >= 0;
            if (technical.compaction_valid)
                technical.compaction = static_cast<CodexCompactionState>(pc.compaction_state);
            technical.compaction_sequence = pc.compaction_sequence;
            technical.compaction_age_valid = pc.compaction_age_ms >= 0;
            if (technical.compaction_age_valid)
                technical.compaction_age_at_receive_us = static_cast<uint64_t>(pc.compaction_age_ms) * 1000U;
            technical.activity_age_valid = pc.activity_age_ms >= 0;
            if (technical.activity_age_valid)
                technical.activity_age_at_receive_us = static_cast<uint64_t>(pc.activity_age_ms) * 1000U;
            technical.turn_elapsed_valid = pc.turn_elapsed_ms >= 0;
            if (technical.turn_elapsed_valid)
                technical.turn_elapsed_at_receive_us = static_cast<uint64_t>(pc.turn_elapsed_ms) * 1000U;
            technical.context_valid = pc.context_used >= 0 && pc.context_capacity > 0 && pc.usage_age_ms >= 0;
            technical.context_stale = technical.context_valid && pc.usage_age_ms >= 120000;
        }
    }
    if (pc.page == 0) {
        // A read-only snapshot has no persistent countdown animation. Select
        // the known local calendar immediately, preserving the actual instant.
        return view.countdown.prepare(data.weekly, data.clock, now, SceneData::title_font,
            SceneData::body_font, frame.content, &data.reset_local, false, true);
    }
    if (pc.page == 2) {
        PanelInputs input{};
        input.activity = has_chat ? PanelValueState::Current : PanelValueState::Unavailable;
        input.chat_id = activity.chat_id;
        if (has_chat && pc.usage_age_ms >= 0) {
            const bool stale = pc.usage_age_ms >= 120000;
            input.used = metric(pc.context_used, stale);
            input.capacity = metric(pc.context_capacity, stale);
            input.cumulative = metric(pc.cumulative_tokens, stale);
            input.context_coherent = pc.context_used >= 0 && pc.context_capacity > 0;
        }
        const auto &technical = observation.technical;
        if (technical.compaction_valid && technical.compaction != CodexCompactionState::None) {
            // The selected journal can be current even when no device pair is active.
            input.compaction = current_activity && pc.compaction_age_ms >= 0 && pc.compaction_age_ms < 120000
                ? technical.compaction : CodexCompactionState::Stale;
            input.counters_pending = input.compaction == CodexCompactionState::Refreshed &&
                (!technical.context_valid || technical.context_stale);
        }
        return prepare_projected_context(observation, input, now, SceneData::title_font,
            SceneData::body_font, view.account, frame.content);
    }
    if (pc.page == 4 || pc.page == 6) {
        const bool fresh = current_activity &&
            activity.state != CodexActivityState::Unavailable && activity.state != CodexActivityState::None;
        if (pc.page == 4) return prepare_observed_turn(turn, observation, now, frame.content, fresh);
        const CodyNowImageBatch images{pc.image_total, pc.thumbnail_count, pc.thumbnails};
        return prepare_cody_now(cody, observation, now, 0, fresh, frame.content, pc.image_total ? &images : nullptr);
    }
    if (pc.page == 5) {
        const char *names[]{pc.calls[0], pc.calls[1], pc.calls[2]};
        using Icon = CODY2D::ActionIcon;
        // Tool display kinds follow the exact identity mapping in ccp_tool_labels.
        constexpr Icon provider_icons[]{Icon::Gear, Icon::Terminal, Icon::Orientation,
                                         Icon::Drive, Icon::Branch, Icon::Image};
        const Icon icons[]{provider_icons[pc.call_kinds[0]], provider_icons[pc.call_kinds[1]],
                           provider_icons[pc.call_kinds[2]]};
        return prepare_observed_tools(browser, names, icons, current_activity ? pc.call_count : -1, frame.content);
    }
    constexpr WidgetScreen pages[]{WidgetScreen::Reset, WidgetScreen::Limits, WidgetScreen::Context, WidgetScreen::Today};
    return prepare_device_dashboard(view, frame, pages[pc.page], TokenHistoryInterval::OneHour, data, now);
}
}

// input: Fixed read-only ABI; each field was bounded before entering the native process.
// input_size: Size of the caller's fixed-width schema.
// pixels: Native-endian RGB565 output, updated synchronously by the production page presenter.
// count: Exact full-panel pixel count. Returns a validation or original native draw error.
CODY_PLUGIN_EXPORT int32_t cody_host_plugin_frame(const PcObservation *input, size_t input_size,
    uint16_t *pixels, size_t count)
{
    if (!input || input_size != sizeof(PcObservation) || input->abi != 2 || !pixels ||
        count != kPixels || input->page < 0 || input->page > 6) return ESP_ERR_INVALID_ARG;
    const auto &pc = *input;
    const auto terminated = [](const auto &s) { return std::memchr(s, 0, sizeof(s)) != nullptr; };
    if (!terminated(pc.chat_id) || !terminated(pc.turn_id) || !terminated(pc.chat_title) ||
        !terminated(pc.model) || !terminated(pc.action) || !terminated(pc.phase) ||
        !terminated(pc.calls[0]) || !terminated(pc.calls[1]) || !terminated(pc.calls[2]) ||
        pc.call_count < -1 || pc.call_count > 256 || pc.weekly_remaining_bps > 10000 ||
        pc.short_remaining_bps > 10000 || pc.short_minutes > UINT16_MAX ||
        pc.weekly_age_ms > UINT32_MAX || pc.short_age_ms > UINT32_MAX || pc.account_age_ms > UINT32_MAX ||
        pc.activity_age_ms > UINT32_MAX || pc.compaction_age_ms > UINT32_MAX || pc.turn_elapsed_ms > UINT32_MAX ||
        pc.compaction_state < -1 || pc.compaction_state > static_cast<int32_t>(CodexCompactionState::Stale) ||
        (pc.compaction_state > 0 && pc.compaction_sequence == 0) ||
        std::any_of(std::begin(pc.call_kinds), std::end(pc.call_kinds), [](uint8_t kind) { return kind > 5; }) ||
        (pc.image_total && pc.page != 6) || pc.thumbnail_count > 3 || pc.thumbnail_count > pc.image_total ||
        (pc.thumbnail_count > 0 && !pc.thumbnails))
        return ESP_ERR_INVALID_ARG;
    DeviceView view{};
    CodexPanelView turn{};
    CodyNowView cody{};
    CodexBrowser browser{};
    DeviceDashboardData data{};
    DeviceFrameContent frame{};
    const auto now = std::max<int64_t>(1, esp_timer_get_time());
    auto err = prepare(pc, view, turn, cody, browser, data, frame, now);
    if (err != ESP_OK) return err;
    if (!frame.content.draw_rows) return ESP_ERR_INVALID_STATE;
    std::fill_n(pixels, count, uint16_t{0});
    CODY2D::Surface screen{pixels, kSide, kSide, kSide, static_cast<uint32_t>(count)};
    err = frame.content.draw_rows(frame.content.state, screen, 0, 0);
    if (err == ESP_OK) err = draw_content_heading_rows(frame.content, screen, 0, 0);
    if (err == ESP_OK && data.weekly.data_valid && !data.weekly.data_stale && data.weekly.remaining_basis_points > 0)
        err = PerimeterRings::draw_rows({data.weekly.remaining_basis_points}, screen, 0, 0);
    StatusOverlay icons{};
    if (err == ESP_OK) err = prepare_status_overlay({}, icons, pc.connected != 0);
    if (err == ESP_OK) err = draw_status_overlay_rows(icons, 255, 0, screen, 0, 0);
    return err;
}
