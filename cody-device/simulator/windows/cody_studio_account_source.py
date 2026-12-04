"""Studio's read-only fallback for the locally signed-in Codex account."""
import time

from ccp_account_limits import AccountUsageReader, DAY_SECONDS, FRESH_SECONDS
from ccp_studio_telemetry import empty_observation, project_account


ACCOUNT_GROUPS = {
    "weekly": ("weekly_remaining_bps", "weekly_reset_epoch", "weekly_age_ms"),
    "short": ("short_remaining_bps", "short_reset_epoch", "short_minutes", "short_age_ms"),
    "today": ("today_tokens", "today_utc_day", "account_age_ms"),
}


class NativeAccountSource:
    # One source owner per Studio window or capture batch. Reading starts only when a group is missing.
    def __init__(self):
        self.reader = AccountUsageReader()

    # wait: Wait briefly for the initial capture; window refreshes always use the current cache.
    # Returns a source-aged sample. The plugin's account reader rate-limits its own background refresh.
    def read(self, wait=False):
        deadline = time.monotonic() + (6 if wait else 0)
        while True:
            account = self.reader.request()
            sample = empty_observation("codex-account")
            project_account(sample, account, time.monotonic())
            if account.weekly or account.details or time.monotonic() >= deadline:
                return sample
            time.sleep(0.1)

    # Stops only the optional account read initiated by this Studio source.
    def close(self):
        self.reader.close()


# sample: A broker or native account sample, with the source's own measurement age.
# group: One duration window or UTC daily bucket in ACCOUNT_GROUPS.
# now_epoch: Wall-clock seconds at composition so a crossed reset or UTC midnight cannot stay current.
# elapsed_ms: Time since this detached sample was read, in the same monotonic domain.
# Returns a fresh, complete group with its age, or None when the source did not supply it.
def current_group(sample, group, now_epoch, elapsed_ms=0):
    fields = ACCOUNT_GROUPS[group]
    values = {field: sample[field] for field in fields}
    if any(value is None for value in values.values()):
        return None
    age = values[fields[-1]] + elapsed_ms
    if not 0 <= age < FRESH_SECONDS * 1000:
        return None
    if group == "today":
        if values["today_utc_day"] != now_epoch // DAY_SECONDS:
            return None
    elif values[group + "_reset_epoch"] <= now_epoch:
        return None
    values[fields[-1]] = age
    return values
