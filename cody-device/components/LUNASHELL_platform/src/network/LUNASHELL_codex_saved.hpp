#pragma once

#include "LUNASHELL_device_snapshot.hpp"

namespace LUNASHELL::codex_saved {

inline constexpr char kCheckpointKey[] = "cody_codex_v2";
inline constexpr char kPreviousCheckpointKey[] = "cody_codex_v1";

// No parameters: the CCP worker opens its optional exact-version checkpoint once.
// Storage errors remain in the historical observation and are logged by its owner.
void load();

// peer: Authenticated PC identity owning this weekly sample.
// sample: Successfully published weekly observation with its original receipt and source age.
void remember_weekly(const char *peer, const CodexWeeklyLimitSnapshot &sample);

// peer: Authenticated PC identity owning this account sample.
// sample: Successfully published account observation with its original receipt and source age.
void remember_account(const char *peer, const CodexAccountSnapshot &sample);

// peer: Authenticated PC identity.
// series: Nonzero token history generation observed in the same signed account packet.
// received_at_us: Local receipt time for scheduling the checkpoint.
// Exception: None. A generation change discards measurements from the previous scope.
void observe_account_series(const char *peer, uint64_t series, int64_t received_at_us);

// peer: Authenticated PC identity.
// sample: Independently signed voucher count and opaque provider account generation.
// Exception: None. A missing count leaves its previous measurement historical.
void remember_vouchers(const char *peer, const CodexVoucherSnapshot &sample);

// now_us: Monotonic worker time for checkpoint coalescing and flash write pacing.
void checkpoint(int64_t now_us);

// No parameters: clear RAM only after the settings owner confirms the checkpoint was erased.
void reset_after_erase();

// peer: Exact current retained pairing identity, or an empty string when absent.
// saved: Receives dated historical fields or an explicit unavailable projection.
void read(const char *peer, CodexSavedSnapshot &saved);

} // namespace LUNASHELL::codex_saved
