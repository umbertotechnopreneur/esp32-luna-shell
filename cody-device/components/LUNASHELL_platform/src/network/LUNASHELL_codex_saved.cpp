#include "LUNASHELL_codex_saved.hpp"

#include <algorithm>
#include <cstring>
#include <mutex>

#include "LUNASHELL_settings.hpp"
#include "esp_log.h"

namespace LUNASHELL::codex_saved {
namespace {

constexpr char kTag[] = "LUNASHELL_codex_saved";
constexpr uint32_t kVersion = 1;
constexpr int64_t kFirstEpoch = 1577836800;
constexpr int64_t kLastEpoch = 4102444799;
constexpr int64_t kInitialDelayUs = 2000000;
constexpr int64_t kWriteIntervalUs = 600000000;
constexpr uint8_t kVouchers = 1;

// Disk schema contains only fixed-width scalars and the retained pairing ID.
// A new binary layout requires a new version and key.
struct Record {
    int64_t weekly_observed_utc = 0;
    int64_t account_observed_utc = 0;
    int64_t weekly_reset_utc = 0;
    int64_t short_reset_utc = 0;
    uint64_t daily_tokens[CodexAccountSnapshot::kDailyBucketCount]{};
    uint64_t credit_milliunits = 0;
    uint32_t version = kVersion;
    uint32_t anchor_unix_day = 0;
    uint32_t reset_vouchers = 0;
    uint16_t weekly_remaining = 0;
    uint16_t short_remaining = 0;
    uint16_t short_minutes = 0;
    uint8_t daily_mask = 0;
    uint8_t credit_kind = 0;
    uint8_t flags = 0;
    char peer[33]{};
};
static_assert(sizeof(Record) == 160, "Keep the v1 checkpoint size stable");

std::mutex s_mutex;
struct Stamps {
    CodexCounterStamp weekly{}, short_window{}, credits{}, vouchers{}, daily{};
};

// This checkpoint keeps the proven v1 values plus independent UTC origins and opaque account generations.
// Boot-local timestamps are never serialized. Existing v1 records remain readable in place.
struct TimedRecord {
    Record values{};
    int64_t short_utc = 0, credits_utc = 0, vouchers_utc = 0, daily_utc = 0;
    uint64_t token_series = 0, voucher_series = 0;
};
static_assert(sizeof(TimedRecord) == 208);

Record s_record;
Stamps s_stamps;
uint64_t s_token_series = 0, s_voucher_series = 0;
esp_err_t s_storage_error = ESP_OK;
// The CCP worker is the sole writer. These scheduling fields are worker-owned.
bool s_writable = false;
bool s_pending = false;
int64_t s_write_after_us = 0;

// epoch: UTC instant in the calendar range supported by the device countdown.
bool valid_epoch(int64_t epoch)
{
    return epoch >= kFirstEpoch && epoch <= kLastEpoch;
}

// day: Original date label from the dated account bucket response.
bool valid_day(uint32_t day)
{
    return day >= kFirstEpoch / 86400 && day <= kLastEpoch / 86400;
}

// peer: Complete lowercase hexadecimal PC ID with its terminator.
bool valid_peer(const char *peer)
{
    if (peer == nullptr) return false;
    for (size_t index = 0; index < 32; ++index) {
        const char value = peer[index];
        if (!((value >= '0' && value <= '9') || (value >= 'a' && value <= 'f'))) return false;
    }
    return peer[32] == '\0';
}

// record: Exact-size checkpoint read through the owner and NVS integrity checks.
bool valid_record(const Record &record)
{
    const bool weekly = valid_epoch(record.weekly_observed_utc) && valid_epoch(record.weekly_reset_utc) &&
        record.weekly_remaining <= 10000;
    const bool no_weekly = record.weekly_observed_utc == 0 && record.weekly_reset_utc == 0 &&
        record.weekly_remaining == 0;
    const bool short_window = record.short_minutes == 0
        ? record.short_reset_utc == 0 && record.short_remaining == 0
        : valid_epoch(record.short_reset_utc) && record.short_remaining <= 10000;
    const bool account = valid_epoch(record.account_observed_utc) && short_window &&
        (record.daily_mask == 0 || valid_day(record.anchor_unix_day)) &&
        record.credit_kind <= static_cast<uint8_t>(CodexCreditKind::Unlimited) &&
        (record.flags & ~kVouchers) == 0;
    return record.version == kVersion && valid_peer(record.peer) &&
        (weekly || no_weekly) && (account || record.account_observed_utc == 0) && (weekly || account);
}

// sample: Successfully admitted account observation with a device-domain receipt time.
// age_ms: Age of the provider observation when the authenticated packet arrived.
int64_t observed_utc(const ComponentSnapshot &sample, uint32_t age_ms)
{
    if (sample.last_success_at_us <= 0 || (!sample.data_valid && !sample.data_stale)) return 0;
    ClockSnapshot clock{};
    const auto error = DeviceSnapshotService::instance().readClockObservation(clock);
    if (error != ESP_OK || !clock.data_valid || clock.data_stale || clock.health != DeviceHealth::Ready ||
        clock.last_error != ESP_OK || clock.last_success_at_us <= 0 || !valid_epoch(clock.utc_epoch_seconds)) return 0;
    const int64_t delta_us = sample.last_success_at_us - clock.last_success_at_us -
        static_cast<int64_t>(age_ms) * 1000;
    // The canonical clock publishes whole UTC seconds. Round negative offsets down.
    const int64_t delta_seconds = delta_us / 1000000 - (delta_us % 1000000 < 0 ? 1 : 0);
    const int64_t epoch = clock.utc_epoch_seconds + delta_seconds;
    return valid_epoch(epoch) ? epoch : 0;
}

// sample: An authenticated receipt with source-backed data, even when already stale.
// age_ms: Upstream age at first acceptance.
// Exception: A missing UTC clock still permits accurate ages on this boot.
CodexCounterStamp stamp_for(const ComponentSnapshot &sample, uint32_t age_ms)
{
    if (sample.last_success_at_us <= 0 || (!sample.data_valid && !sample.data_stale)) return {};
    return {sample.last_success_at_us, observed_utc(sample, age_ms), age_ms};
}

// next: Measured timestamp, including the upstream age.
// previous: Most recently admitted timestamp of the same field.
// Exception: None. A delayed observation cannot overwrite a newer value.
bool admit_stamp(const CodexCounterStamp &next, CodexCounterStamp &previous)
{
    if (!next.present()) return false;
    if (previous.received_at_us && next.received_at_us &&
        next.received_at_us - static_cast<int64_t>(next.source_age_at_receive_ms) * 1000 <
        previous.received_at_us - static_cast<int64_t>(previous.source_age_at_receive_ms) * 1000) return false;
    if (!previous.received_at_us && next.observed_utc && next.observed_utc < previous.observed_utc) return false;
    previous = next;
    return true;
}

// No parameters. Clear all last values before accepting a new pairing or account generation.
void clear_values()
{
    s_record = {};
    s_stamps = {};
    s_token_series = 0;
    s_voucher_series = 0;
}

// peer: Authenticated identity of the packet. The caller holds the saved-data mutex.
void select_peer(const char *peer)
{
    if (std::strcmp(s_record.peer, peer) != 0) {
        clear_values();
        std::memcpy(s_record.peer, peer, sizeof(s_record.peer));
    }
}

// received_us: Monotonic receipt time of the successfully admitted sample.
void schedule_write(int64_t received_us)
{
    if (s_write_after_us == 0) s_write_after_us = received_us + kInitialDelayUs;
    s_pending = true;
}

} // namespace

// No parameters: load once at CCP startup, before concurrent worker updates.
void load()
{
    TimedRecord loaded{};
    auto &settings = UserSettingsService::instance();
    auto error = settings.getBlobExact(kCheckpointKey, &loaded, sizeof(loaded));
    if (error == ESP_ERR_NVS_NOT_FOUND) {
        error = settings.getBlobExact(kPreviousCheckpointKey, &loaded.values, sizeof(loaded.values));
        if (error == ESP_OK && !valid_record(loaded.values)) error = ESP_ERR_INVALID_RESPONSE;
        if (error == ESP_OK) {
            const auto &old = loaded.values;
            loaded.short_utc = old.short_minutes ? old.account_observed_utc : 0;
            loaded.credits_utc = old.credit_kind ? old.account_observed_utc : 0;
            loaded.vouchers_utc = (old.flags & kVouchers) ? old.account_observed_utc : 0;
            loaded.daily_utc = old.daily_mask ? old.account_observed_utc : 0;
        }
    }
    const bool absent = error == ESP_ERR_NVS_NOT_FOUND;
    if (error == ESP_OK) {
        const auto &v = loaded.values;
        // A measured field may have no UTC date if the on-device clock was unavailable.
        const auto valid_field = [](bool has_value, int64_t epoch) {
            return epoch == 0 || (has_value && valid_epoch(epoch));
        };
        const bool weekly = v.weekly_reset_utc != 0;
        const bool short_window = v.short_minutes != 0;
        if (v.version != kVersion || !valid_peer(v.peer) ||
            (weekly ? !valid_epoch(v.weekly_reset_utc) || v.weekly_remaining > 10000 : v.weekly_remaining != 0) ||
            (short_window ? !valid_epoch(v.short_reset_utc) || v.short_remaining > 10000 :
                            v.short_reset_utc != 0 || v.short_remaining != 0) ||
            (v.daily_mask && !valid_day(v.anchor_unix_day)) || (v.flags & ~kVouchers) != 0 ||
            v.credit_kind > static_cast<uint8_t>(CodexCreditKind::Unlimited) ||
            !valid_field(weekly, v.weekly_observed_utc) || !valid_field(short_window, loaded.short_utc) ||
            !valid_field(v.credit_kind != 0, loaded.credits_utc) ||
            !valid_field((v.flags & kVouchers) != 0, loaded.vouchers_utc) ||
            !valid_field(v.daily_mask != 0, loaded.daily_utc)) error = ESP_ERR_INVALID_RESPONSE;
    }
    std::lock_guard<std::mutex> guard(s_mutex);
    s_writable = error == ESP_OK || absent;
    s_storage_error = absent ? ESP_OK : error;
    if (error == ESP_OK) {
        s_record = loaded.values;
        s_stamps.weekly.observed_utc = s_record.weekly_observed_utc;
        s_stamps.short_window.observed_utc = loaded.short_utc;
        s_stamps.credits.observed_utc = loaded.credits_utc;
        s_stamps.vouchers.observed_utc = loaded.vouchers_utc;
        s_stamps.daily.observed_utc = loaded.daily_utc;
        s_stamps.weekly.restored_without_clock = !s_record.weekly_observed_utc && s_record.weekly_reset_utc;
        s_stamps.short_window.restored_without_clock = !loaded.short_utc && s_record.short_minutes;
        s_stamps.credits.restored_without_clock = !loaded.credits_utc && s_record.credit_kind;
        s_stamps.vouchers.restored_without_clock = !loaded.vouchers_utc && (s_record.flags & kVouchers);
        s_stamps.daily.restored_without_clock = !loaded.daily_utc && s_record.daily_mask;
        s_token_series = loaded.token_series;
        s_voucher_series = loaded.voucher_series;
    }
    if (s_storage_error != ESP_OK) {
        ESP_LOGE(kTag, "Saved Codex checkpoint read failed (%s)", esp_err_to_name(s_storage_error));
    }
}

// peer: Authenticated PC identity of this observation.
// sample: Published weekly limit with its original receipt and source age.
void remember_weekly(const char *peer, const CodexWeeklyLimitSnapshot &sample)
{
    if (!valid_peer(peer) || !valid_epoch(sample.reset_unix_seconds) ||
        sample.remaining_basis_points > 10000) return;
    const auto stamp = stamp_for(sample, sample.source_age_at_receive_ms);
    if (!stamp.present()) return;
    std::lock_guard<std::mutex> guard(s_mutex);
    select_peer(peer);
    if (!admit_stamp(stamp, s_stamps.weekly)) return;
    s_record.weekly_observed_utc = stamp.observed_utc;
    s_record.weekly_reset_utc = sample.reset_unix_seconds;
    s_record.weekly_remaining = sample.remaining_basis_points;
    schedule_write(sample.last_success_at_us);
}

// peer: Authenticated PC identity of this observation.
// sample: Published account details with their original receipt and source age.
void remember_account(const char *peer, const CodexAccountSnapshot &sample)
{
    if (!valid_peer(peer) || (sample.short_window_minutes == 0 && sample.daily_valid_mask == 0 &&
        sample.credits_kind == CodexCreditKind::Unavailable && !sample.reset_vouchers_valid)) return;
    if ((sample.short_window_minutes != 0 &&
        (!valid_epoch(sample.short_reset_unix_seconds) || sample.short_remaining_basis_points > 10000)) ||
        (sample.daily_valid_mask != 0 && !valid_day(sample.anchor_unix_day))) return;
    const auto stamp = stamp_for(sample, sample.source_age_at_receive_ms);
    if (!stamp.present()) return;
    std::lock_guard<std::mutex> guard(s_mutex);
    select_peer(peer);
    if (sample.short_window_minutes && admit_stamp(stamp, s_stamps.short_window)) {
        s_record.short_reset_utc = sample.short_reset_unix_seconds;
        s_record.short_remaining = sample.short_remaining_basis_points;
        s_record.short_minutes = sample.short_window_minutes;
    }
    if (sample.daily_valid_mask && admit_stamp(stamp, s_stamps.daily)) {
        s_record.anchor_unix_day = sample.anchor_unix_day;
        s_record.daily_mask = sample.daily_valid_mask;
        std::memcpy(s_record.daily_tokens, sample.daily_tokens, sizeof(s_record.daily_tokens));
    }
    if (sample.credits_kind != CodexCreditKind::Unavailable && admit_stamp(stamp, s_stamps.credits)) {
        s_record.credit_milliunits = sample.credit_milliunits;
        s_record.credit_kind = static_cast<uint8_t>(sample.credits_kind);
    }
    if (sample.reset_vouchers_valid && admit_stamp(stamp, s_stamps.vouchers)) {
        s_record.reset_vouchers = sample.reset_vouchers;
        s_record.flags = kVouchers;
    }
    schedule_write(sample.last_success_at_us);
}

// peer: Authenticated PC identity.
// series: Opaque nonzero account or token generation from the current receipt.
// voucher: True for the independent VOUCHERS account generation.
// Exception: None. Signed generation changes retire previous fields together.
void observe_series_locked(const char *peer, uint64_t series, bool voucher)
{
    select_peer(peer);
    const auto previous = voucher ? s_voucher_series : s_token_series;
    if (previous != 0 && previous != series) {
        clear_values();
        select_peer(peer);
    }
    (voucher ? s_voucher_series : s_token_series) = series;
}

void observe_account_series(const char *peer, uint64_t series, int64_t received_at_us)
{
    if (!series || !valid_peer(peer)) return;
    std::lock_guard<std::mutex> guard(s_mutex);
    observe_series_locked(peer, series, false);
    schedule_write(received_at_us);
}

void remember_vouchers(const char *peer, const CodexVoucherSnapshot &sample)
{
    if (!sample.series || !valid_peer(peer)) return;
    const auto stamp = stamp_for(sample, sample.source_age_at_receive_ms);
    if (!stamp.present()) return;
    std::lock_guard<std::mutex> guard(s_mutex);
    observe_series_locked(peer, sample.series, true);
    if (sample.available_valid && admit_stamp(stamp, s_stamps.vouchers)) {
        s_record.reset_vouchers = sample.available;
        s_record.flags = kVouchers;
    }
    schedule_write(sample.last_success_at_us);
}

// now_us: Monotonic worker time for coalescing and flash write pacing.
void checkpoint(int64_t now_us)
{
    if (!s_writable || !s_pending || now_us < s_write_after_us) return;
    TimedRecord pending{};
    {
        std::lock_guard<std::mutex> guard(s_mutex);
        pending.values = s_record;
        pending.short_utc = s_stamps.short_window.observed_utc;
        pending.credits_utc = s_stamps.credits.observed_utc;
        pending.vouchers_utc = s_stamps.vouchers.observed_utc;
        pending.daily_utc = s_stamps.daily.observed_utc;
        pending.token_series = s_token_series;
        pending.voucher_series = s_voucher_series;
    }
    // Persist undated measurements as historical values. Uptime will not survive a reboot.
    pending.values.account_observed_utc = std::max(
        {pending.short_utc, pending.daily_utc, pending.credits_utc, pending.vouchers_utc});
    const auto error = UserSettingsService::instance().setBlob(kCheckpointKey, &pending, sizeof(pending));
    s_write_after_us = now_us + kWriteIntervalUs;
    s_pending = error != ESP_OK;
    {
        std::lock_guard<std::mutex> guard(s_mutex);
        s_storage_error = error;
    }
    if (error != ESP_OK) {
        ESP_LOGE(kTag, "Saved Codex checkpoint write failed (%s)", esp_err_to_name(error));
    }
}

// No parameters: pairing owner confirms durable absence before releasing old historical data.
void reset_after_erase()
{
    std::lock_guard<std::mutex> guard(s_mutex);
    clear_values();
    s_storage_error = ESP_OK;
    s_writable = true;
    s_pending = false;
    s_write_after_us = 0;
}

// peer: Current retained pairing identity, never a replacement candidate.
// saved: Receives only dated, historical values belonging to that pairing.
void read(const char *peer, CodexSavedSnapshot &saved)
{
    std::lock_guard<std::mutex> guard(s_mutex);
    saved = {};
    saved.storage_error = s_storage_error;
    if (peer[0] == '\0' || std::strcmp(s_record.peer, peer) != 0) return;
    saved.weekly_observed_utc = s_record.weekly_observed_utc;
    saved.weekly_stamp = s_stamps.weekly;
    saved.short_stamp = s_stamps.short_window;
    saved.daily_stamp = s_stamps.daily;
    saved.credits_stamp = s_stamps.credits;
    saved.vouchers_stamp = s_stamps.vouchers;
    saved.account_observed_utc = std::max({saved.short_stamp.observed_utc, saved.daily_stamp.observed_utc,
        saved.credits_stamp.observed_utc, saved.vouchers_stamp.observed_utc});
    saved.weekly.reset_unix_seconds = s_record.weekly_reset_utc;
    saved.weekly.remaining_basis_points = s_record.weekly_remaining;
    saved.weekly.data_stale = saved.weekly_stamp.present();
    auto &account = saved.account;
    account.short_reset_unix_seconds = s_record.short_reset_utc;
    account.short_remaining_basis_points = s_record.short_remaining;
    account.short_window_minutes = s_record.short_minutes;
    account.anchor_unix_day = s_record.anchor_unix_day;
    account.daily_valid_mask = s_record.daily_mask;
    std::memcpy(account.daily_tokens, s_record.daily_tokens, sizeof(account.daily_tokens));
    account.credit_milliunits = s_record.credit_milliunits;
    account.credits_kind = static_cast<CodexCreditKind>(s_record.credit_kind);
    account.reset_vouchers = s_record.reset_vouchers;
    account.reset_vouchers_valid = (s_record.flags & kVouchers) != 0;
    account.data_stale = saved.short_stamp.present() || saved.daily_stamp.present() ||
        saved.credits_stamp.present() || saved.vouchers_stamp.present();
}

} // namespace LUNASHELL::codex_saved
