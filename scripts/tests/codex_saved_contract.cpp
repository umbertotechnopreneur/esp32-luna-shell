#include "CODY_counter_reading.hpp"
#include "LUNASHELL_codex_saved.hpp"
#include "LUNASHELL_liveness.h"
#include "LUNASHELL_settings.hpp"
#include "nvs.h"

#include <cstdio>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace LUNASHELL;

constexpr char kPeer[] = "11111111111111111111111111111111";
constexpr char kOtherPeer[] = "22222222222222222222222222222222";
constexpr int64_t kClockEpoch = 1794744000;
constexpr int64_t kClockReceiptUs = 10000000;
constexpr int64_t kFreshReceiptUs = 21000000;
constexpr uint32_t kSourceAgeMs = 1500;
constexpr int64_t kFirstObservedUtc = kClockEpoch - 2;
constexpr int64_t kFreshObservedUtc = kClockEpoch + 9;
constexpr int64_t kWeeklyResetUtc = kClockEpoch + 86400;
bool clock_available = true;

// condition: Result of a single contract check.
// message: Failure with enough detail to locate the violated contract.
// Exception: Throws runtime_error when the condition is false.
void require(bool condition, const char *message)
{
    if (!condition) throw std::runtime_error(message);
}

// result: Original host NVS, liveness or settings initialization status.
// operation: Human-readable identity of the failed stage.
// Exception: Throws runtime_error preserving the reported error name.
void require_ok(esp_err_t result, const char *operation)
{
    if (result != ESP_OK) {
        throw std::runtime_error(std::string(operation) + ": " + esp_err_to_name(result));
    }
}

// sample: Previously empty native clock, weekly limit or account observation.
// receipt_us: Original valid receipt in the synthetic host clock domain.
// Exception: None.
void mark_current(ComponentSnapshot &sample, int64_t receipt_us)
{
    sample.health = DeviceHealth::Ready;
    sample.last_error = ESP_OK;
    sample.data_valid = true;
    sample.last_attempt_at_us = sample.last_success_at_us = receipt_us;
}

// peer: Empty retained pairing or exact ID belonging to another PC.
// Exception: Throws runtime_error if the cache exposes values to an ineligible peer.
void expect_missing(const char *peer)
{
    CodexSavedSnapshot saved{};
    codex_saved::read(peer, saved);
    require_ok(saved.storage_error, "read unavailable cache");
    require(saved.weekly_observed_utc == 0 && saved.account_observed_utc == 0
        && saved.account.credits_kind == CodexCreditKind::Unavailable
        && !saved.account.reset_vouchers_valid, "Unavailable cache leaked a saved measurement");
}

// receipt_us: Original valid receipt for both account and weekly observations.
// balance: Explicit finite credit balance in milliunits, including a measured zero.
// vouchers: Independently observed reset voucher count, including zero.
// weekly: Weekly allowance remaining in basis points.
// Exception: Leaves any storage error in the shared cache projection.
void save_measurements(int64_t receipt_us, uint64_t balance, uint32_t vouchers, uint16_t weekly)
{
    CodexWeeklyLimitSnapshot limit{};
    mark_current(limit, receipt_us);
    limit.remaining_basis_points = weekly;
    limit.reset_unix_seconds = kWeeklyResetUtc;
    limit.source_age_at_receive_ms = kSourceAgeMs;
    codex_saved::remember_weekly(kPeer, limit);

    CodexAccountSnapshot account{};
    mark_current(account, receipt_us);
    account.source_age_at_receive_ms = kSourceAgeMs;
    account.credits_kind = CodexCreditKind::Finite;
    account.credit_milliunits = balance;
    account.reset_vouchers_valid = true;
    account.reset_vouchers = vouchers;
    codex_saved::remember_account(kPeer, account);

    // Cross the real first-write delay with an explicit monotonic time.
    codex_saved::checkpoint(receipt_us + 3000000);
}

// observed_utc: Expected original source date after receipt age correction.
// balance: Exact finite balance expected after opening the NVS in this process.
// vouchers: Count with its independent availability bit.
// weekly: Weekly allowance expected in basis points.
// Exception: Throws runtime_error if the cache loses identity, timing or measurements.
void expect_saved(int64_t observed_utc, uint64_t balance, uint32_t vouchers, uint16_t weekly)
{
    CodexSavedSnapshot saved{};
    codex_saved::read(kPeer, saved);
    require_ok(saved.storage_error, "read retained cache");
    require(saved.weekly_stamp.observed_utc == observed_utc && saved.credits_stamp.observed_utc == observed_utc &&
        saved.vouchers_stamp.observed_utc == observed_utc && saved.account_observed_utc >= observed_utc,
        "Saved measurements lost their independent original UTC times");
    require(saved.weekly.data_stale && saved.account.data_stale
        && !saved.weekly.data_valid && !saved.account.data_valid,
        "Historical observations incorrectly obtained a current transport lease");
    require(saved.weekly.reset_unix_seconds == kWeeklyResetUtc && saved.weekly.remaining_basis_points == weekly,
        "Saved weekly allowance changed");
    require(saved.account.credits_kind == CodexCreditKind::Finite && saved.account.credit_milliunits == balance,
        "Saved finite credits changed or became unavailable");
    require(saved.account.reset_vouchers_valid && saved.account.reset_vouchers == vouchers,
        "Saved independent voucher count changed or became unavailable");
}
// No parameters. Exercise the production source selection and its exact visible credit age.
// Exception: Throws if a missing, measured zero, historical, or newly received balance is mislabeled.
void check_counter_captions()
{
    CodexAccountSnapshot sample{};
    CodexCounterStamp history{};
    const auto read = [&](int64_t now_us, int64_t now_utc) {
        return CODY::counter_reading(sample, sample.source_age_at_receive_ms,
            sample.credits_kind != CodexCreditKind::Unavailable, history, now_us, now_utc);
    };
    require(read(kClockReceiptUs, 0).origin == CODY::CounterReading::Origin::Waiting,
        "The first balance must remain pending");
    mark_current(sample, kClockReceiptUs);
    sample.credits_kind = CodexCreditKind::Finite;
    sample.source_age_at_receive_ms = 65000;
    char caption[32]{};
    auto reading = read(kClockReceiptUs + 1000000, 0);
    CODY::format_counter_age(reading, caption);
    require(reading.origin == CODY::CounterReading::Origin::Live && std::string_view(caption) == "Updated 1 min ago",
        "A measured zero has the original source age");
    history.received_at_us = kClockReceiptUs;
    history.source_age_at_receive_ms = 65000;
    sample = {};
    reading = read(kClockReceiptUs + 181000000, 0);
    CODY::format_counter_age(reading, caption);
    require(reading.origin == CODY::CounterReading::Origin::History && std::string_view(caption) == "Last seen 4 min ago",
        "An offline balance must retain its age");
    history = {};
    history.restored_without_clock = true;
    CODY::format_counter_age(read(kClockReceiptUs, 0), caption);
    require(std::string_view(caption) == "Last seen - age unknown", "An undated last value still exists");
    mark_current(sample, kFreshReceiptUs);
    sample.credits_kind = CodexCreditKind::Unlimited;
    reading = read(kFreshReceiptUs, 0);
    CODY::format_counter_age(reading, caption);
    require(reading.origin == CODY::CounterReading::Origin::Live && std::string_view(caption) == "Updated <1 min ago",
        "The next authenticated balance supersedes the saved one");
}

// No parameters. Update one account field without a new credit or voucher observation.
// Exception: Throws if a partial account response discards or re-dates another measurement.
void update_short_window()
{
    CodexAccountSnapshot sample{};
    mark_current(sample, kFreshReceiptUs + 4000000);
    sample.short_reset_unix_seconds = kWeeklyResetUtc;
    sample.short_remaining_basis_points = 2500;
    sample.short_window_minutes = 300;
    sample.source_age_at_receive_ms = kSourceAgeMs;
    codex_saved::remember_account(kPeer, sample);
    codex_saved::checkpoint(sample.last_success_at_us + 610000000);
    expect_saved(kFreshObservedUtc, 37500, 0, 6400);
}

// No parameters. Reopen persisted data, then exercise uptime-only, partial and changed-scope observations.
// Exception: Throws if a cached measurement becomes current, gets a younger age, or crosses an account.
void check_independent_history()
{
    CodexSavedSnapshot saved{};
    codex_saved::read(kPeer, saved);
    require(saved.short_stamp.observed_utc == kFreshObservedUtc + 4 && saved.account.short_window_minutes == 300,
        "Distinct account field timestamps were lost across reboot");
    uint64_t age = 0;
    require(saved.credits_stamp.received_at_us == 0 &&
        saved.credits_stamp.age_seconds(42, kFreshObservedUtc + 125, age) && age == 125,
        "Rebooted credit age must use its own UTC source instant");
    require(!saved.credits_stamp.age_seconds(42, 0, age), "A clockless reboot fabricated a credit age");

    clock_available = false;
    codex_saved::observe_account_series(kPeer, 10, kClockReceiptUs);
    CodexAccountSnapshot sample{};
    mark_current(sample, kClockReceiptUs);
    sample.credits_kind = CodexCreditKind::Unlimited;
    sample.source_age_at_receive_ms = 3000;
    codex_saved::remember_account(kPeer, sample);
    auto delayed = sample;
    delayed.credits_kind = CodexCreditKind::Finite;
    delayed.credit_milliunits = 11;
    delayed.source_age_at_receive_ms = 6000;
    codex_saved::remember_account(kPeer, delayed);
    codex_saved::read(kPeer, saved);
    require(saved.account.credits_kind == CodexCreditKind::Unlimited &&
        saved.credits_stamp.age_seconds(kClockReceiptUs + 8100000, 0, age) && age == 11,
        "A delayed packet replaced the latest credit or a missing RTC lost its original age");

    CodexVoucherSnapshot vouchers{};
    mark_current(vouchers, kClockReceiptUs + 2000000);
    vouchers.series = 23;
    vouchers.available_valid = true;
    vouchers.available = 2;
    codex_saved::remember_vouchers(kPeer, vouchers);
    ++vouchers.series;
    vouchers.available = 0;
    codex_saved::remember_vouchers(kPeer, vouchers);
    codex_saved::read(kPeer, saved);
    require(!saved.credits_stamp.present() && !saved.short_stamp.present() && !saved.weekly_stamp.present() &&
        saved.vouchers_stamp.present() && saved.account.reset_vouchers_valid && saved.account.reset_vouchers == 0,
        "A changed account generation leaked a previous scope or discarded measured zero");
    codex_saved::checkpoint(vouchers.last_success_at_us + 3000000);
}
} // namespace

namespace LUNASHELL {

// No parameters: the fixture owns the sole synthetic clock source.
// Exception: None.
DeviceSnapshotService &DeviceSnapshotService::instance()
{
    static DeviceSnapshotService fixture;
    return fixture;
}

// clock: Receives a dated initial observation in the device monotonic domain.
// Exception: None. The fixture never reads a physical or network clock.
esp_err_t DeviceSnapshotService::readClockObservation(ClockSnapshot &clock) const
{
    clock = {};
    if (!clock_available) return ESP_OK;
    mark_current(clock, kClockReceiptUs);
    clock.utc_epoch_seconds = kClockEpoch;
    return ESP_OK;
}
} // namespace LUNASHELL

// argc: Number of arguments in argv.
// argv: Executable, repository root, isolated host NVS path and process phase.
// Exception: Reports the original contract error before returning failure.
int main(int argc, char **argv)
{
    try {
        require(argc == 4, "Expected workspace root, host NVS path and phase");
        const std::string_view phase = argv[3];
        require(phase == "save" || phase == "reopen-and-update" || phase == "reopen-updated" ||
            phase == "reopen-undated", "Unknown cache phase");
        require_ok(cody_host_nvs_set_root(argv[1]), "host NVS root");
        require_ok(cody_host_nvs_set_path(argv[2]), "host NVS path");
        require_ok(LUNASHELL_liveness_init(), "host liveness initialization");
        require_ok(UserSettingsService::instance().initialize(), "production settings initialization");
        codex_saved::load();

        expect_missing("");
        expect_missing(kOtherPeer);
        if (phase == "save") {
            check_counter_captions();
            expect_missing(kPeer);
            save_measurements(kClockReceiptUs, 0, 2, 0);
            expect_saved(kFirstObservedUtc, 0, 2, 0);
        } else if (phase == "reopen-and-update") {
            expect_saved(kFirstObservedUtc, 0, 2, 0);
            save_measurements(kFreshReceiptUs, 37500, 0, 6400);
            expect_saved(kFreshObservedUtc, 37500, 0, 6400);
            update_short_window();
        } else if (phase == "reopen-updated") {
            expect_saved(kFreshObservedUtc, 37500, 0, 6400);
            check_independent_history();
        } else {
            CodexSavedSnapshot saved{};
            codex_saved::read(kPeer, saved);
            uint64_t age = 0;
            require(saved.vouchers_stamp.present() && saved.account.reset_vouchers_valid &&
                saved.account.reset_vouchers == 0 && !saved.vouchers_stamp.age_seconds(22000000, kClockEpoch, age),
                "Undated reboot lost the voucher count or fabricated its age");
        }
        std::printf("Native Codex cache phase passed: %s\n", argv[3]);
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "Native Codex cache phase failed: %s\n", error.what());
        return 1;
    }
}
