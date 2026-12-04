"""Read-only projections for an explicitly opened local native simulator."""
from datetime import datetime
import time

from ccp_account_limits import DAY_SECONDS, FRESH_SECONDS
from ccp_activity import ACTIVITY_LEASE_SECONDS, Phase
from ccp_presence import AppState
from ccp_studio_command import is_public_cody_build_line
from ccp_technical import decode_observation
from ccp_tool_labels import tool_display_kind


LIVE_ACTIVITY_FIELDS = ("active_tool_kinds", "compaction", "compaction_sequence", "compaction_age_ms",
                        "turn_elapsed_ms")


# source: Selected observer (plugin broker or local session metadata).
# Returns a new sample with no implied pairing, credit, usage or activity.
def empty_observation(source):
    now = datetime.now().astimezone()
    return {"schema": "cody.studio.telemetry.v1", "source": source,
            "available": False, "connected": False, "utc_epoch": int(now.timestamp()),
            "utc_offset_minutes": int(now.utcoffset().total_seconds() // 60),
            "chat_id": "", "turn_id": "", "chat_title": "", "model": "",
            "phase": "unavailable", "action": "", "active_tools": None,
            **dict.fromkeys(("weekly_remaining_bps", "weekly_reset_epoch", "weekly_age_ms",
                             "short_remaining_bps", "short_reset_epoch", "short_minutes", "short_age_ms",
                             "today_tokens", "today_utc_day", "account_age_ms", "context_used",
                             "context_capacity", "cumulative_tokens", "usage_age_ms", "activity_age_ms",
                             *LIVE_ACTIVITY_FIELDS))}


# responder: Existing authenticated broker responder. No transport lease or device is created.
# activity: Hook owner returning the same selected chat and technical fields as CCP1.
# Returns a local-only sample. Invalid source metadata raises its original decoder error.
def broker_observation(responder, activity):
    if responder.app_presence.snapshot().state != AppState.OPEN:
        return empty_observation("plugin")
    current, technical_fields = activity.snapshot_bundle()
    technical = decode_observation(technical_fields)
    account = responder.current_account_observation()
    result = empty_observation("plugin")
    if responder.app_presence.snapshot().state != AppState.OPEN:
        return result
    now = time.monotonic()
    tools = activity.studio_active_tools(current["revision"])
    result.update(available=True, connected=True,
                  chat_id=technical.chat if technical.chat.strip("0") else "",
                  turn_id=technical.turn if technical.turn.strip("0") else "",
                  model=technical.model if technical.model_age_ms is not None and technical.model_age_ms < 1000 * ACTIVITY_LEASE_SECONDS else "",
                  phase=current["phase"], action=bytes.fromhex(current["description"]).decode("ascii"),
                  chat_title=bytes.fromhex(current["title"]).decode("ascii") if current["titlestate"] == "current" else "",
                  active_tools=[("device.ps1 build" if is_public_cody_build_line(label) else
                                 label.removeprefix("Tool: ")) for _, label, _ in tools] if tools is not None else None,
                  active_tool_kinds=[tool_display_kind(name, command=phase is Phase.RUNNING)
                                     for name, _, phase in tools] if tools is not None else None,
                  compaction=technical.compaction.value,
                  compaction_sequence=technical.compaction_sequence,
                  compaction_age_ms=technical.compaction_age_ms,
                  turn_elapsed_ms=technical.turn_elapsed_ms,
                  activity_age_ms=technical.activity_age_ms)
    if technical.usage_age_ms is not None and technical.usage_age_ms < 1000 * ACTIVITY_LEASE_SECONDS:
        result.update(context_used=technical.context_used, context_capacity=technical.context_capacity,
                      cumulative_tokens=technical.cumulative_tokens, usage_age_ms=technical.usage_age_ms)
    if account is not None:
        project_account(result, account, now)
    return result


# result: This capture's PC observation with unset account numbers and a UTC epoch.
# account: Account-reader projection retaining its source observation times.
# now: Monotonic PC time in the same domain as the account observation.
def project_account(result, account, now):
    details = account.details
    for name, window in (("weekly", account.weekly), ("short", details.short_window if details else None)):
        if window and 0 <= now - window.observed_at < FRESH_SECONDS:
            result[name + "_reset_epoch"] = window.reset_unix_seconds
            result[name + "_remaining_bps"] = window.remaining_bps
            result[name + "_age_ms"] = int(1000 * (now - window.observed_at))
            if name == "short":
                result["short_minutes"] = details.short_minutes
    if details and 0 <= now - details.observed_at < FRESH_SECONDS:
        result["account_age_ms"] = int(1000 * (now - details.observed_at))
        if (details.usage_anchor == result["utc_epoch"] // DAY_SECONDS and details.daily_tokens
                and details.daily_tokens[-1] is not None):
            result["today_tokens"] = details.daily_tokens[-1]
            result["today_utc_day"] = details.usage_anchor
