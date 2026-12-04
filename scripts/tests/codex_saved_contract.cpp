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
    require(saved.weekly_observed_utc == observed_utc && saved.account_observed_utc == observed_utc,
        "Saved observations lost their original UTC time");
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
        require(phase == "save" || phase == "reopen-and-update" || phase == "reopen-updated", "Unknown cache phase");
        require_ok(cody_host_nvs_set_root(argv[1]), "host NVS root");
        require_ok(cody_host_nvs_set_path(argv[2]), "host NVS path");
        require_ok(LUNASHELL_liveness_init(), "host liveness initialization");
        require_ok(UserSettingsService::instance().initialize(), "production settings initialization");
        codex_saved::load();

        expect_missing("");
        expect_missing(kOtherPeer);
        if (phase == "save") {
            expect_missing(kPeer);
            save_measurements(kClockReceiptUs, 0, 2, 0);
            expect_saved(kFirstObservedUtc, 0, 2, 0);
        } else if (phase == "reopen-and-update") {
            expect_saved(kFirstObservedUtc, 0, 2, 0);
            save_measurements(kFreshReceiptUs, 37500, 0, 6400);
            expect_saved(kFreshObservedUtc, 37500, 0, 6400);
        } else {
            expect_saved(kFreshObservedUtc, 37500, 0, 6400);
        }
        std::printf("Native Codex cache phase passed: %s\n", argv[3]);
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "Native Codex cache phase failed: %s\n", error.what());
        return 1;
    }
}
