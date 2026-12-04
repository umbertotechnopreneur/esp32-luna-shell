"""Exercise native Counters and Credits with explicitly selected real Codex sources."""

import ctypes
import hashlib
import json
import os
import time

from cody_native_snapshot import checked
from cody_studio_plugin_live import age_live_observation, capture_input, select_source
from cody_studio_account_source import FRESH_SECONDS


class LiveCounters(ctypes.Structure):
    _fields_ = [(name, ctypes.c_int64) for name in (
        "context_used", "context_capacity", "cumulative_tokens", "usage_age_ms",
        "weekly_remaining_bps", "weekly_reset_epoch", "weekly_age_ms",
        "credits_milliunits", "reset_vouchers", "credits_age_ms",
    )] + [("credits_unlimited", ctypes.c_uint32), ("chat_id", ctypes.c_char * 65),
          ("turn_id", ctypes.c_char * 65), ("model", ctypes.c_char * 129)]


# device: Existing isolated NativeDevice, using the native display worker.
# directory: Capture destination owned by the check.
# navigate: Touch an onboarding button and wait for its route.
# capture: Retire and save the current native framebuffer.
# heading: Read the fixed title region of a captured frame.
# tap: Dispatch one native touch.
# swipe: Dispatch one native swipe between logical coordinates.
# not_now: Current logical coordinates of the first-run Codex choice's Not now action.
# Raises if the selected real chat, native route or return state cannot be verified.
def exercise_live_counters(device, directory, navigate, capture, heading, tap, swipe, not_now):
    thread = os.environ.get("CODEX_THREAD_ID")
    if not thread:
        raise RuntimeError("Run from the Codex chat whose real observations should be tested")
    expected_chat = hashlib.sha256(thread.encode("ascii")).hexdigest()
    reader = select_source("combined", thread)
    offer = device.api.cody_host_studio_publish_live_counters
    offer.argtypes, offer.restype = [ctypes.POINTER(LiveCounters), ctypes.c_size_t], ctypes.c_int

    # Returns the same-chat measurement, with a live authenticated plugin connection.
    # Raises if the independent session and plugin conditions cannot both be verified.
    def read_live():
        deadline = time.monotonic() + 18
        while True:
            observed, _ = capture_input(reader, "combined")
            sample = age_live_observation(observed, 0, int(time.time()))
            if (sample["connected"] and sample["chat_id"] == expected_chat and
                    sample["context_used"] is not None and (sample["context_capacity"] or 0) > 0):
                return sample
            if time.monotonic() >= deadline:
                raise AssertionError("Plugin connection or fresh Context for this real chat unavailable")
            time.sleep(0.25)

    # Returns the actual account fields exposed by Codex, preserving missing fields and explicit zero.
    def read_credits():
        deadline = time.monotonic() + 7
        while True:
            details = reader.fallback.reader.request().details
            if details:
                age_ms = int((time.monotonic() - details.observed_at) * 1000)
                if 0 <= age_ms < FRESH_SECONDS * 1000:
                    return details.credits, details.vouchers, age_ms
            if time.monotonic() >= deadline:
                return None, None, None
            time.sleep(0.1)

    # sample: Genuine selected chat and account-window projection.
    # credit: Genuine balance, reported vouchers and original source age.
    # Passes the observation to the C++ snapshot owner without touching the plugin.
    def publish(sample, credit):
        balance, vouchers, credit_age = credit
        fields = dict(sample, credits_milliunits=balance if type(balance) is int else None,
                      reset_vouchers=vouchers, credits_age_ms=credit_age)
        payload = LiveCounters()
        for name, field in LiveCounters._fields_:
            if field is ctypes.c_int64:
                value = fields.get(name)
                setattr(payload, name, -1 if value is None else value)
        payload.credits_unlimited = int(balance == "unlimited")
        payload.chat_id = expected_chat.encode("ascii")
        payload.turn_id = sample["turn_id"].encode("ascii")
        payload.model = sample["model"].encode("ascii", errors="replace")[:128]
        checked("publish real Codex data to native Counters", offer(ctypes.byref(payload), ctypes.sizeof(payload)))

    # Sends the real native double-tap gesture in the Counter content area.
    def toggle_pin():
        for _ in range(2):
            device.touch(True, 233, 255)
            time.sleep(0.12)
            device.touch(False, 0, 0)
            time.sleep(0.1)
        time.sleep(0.55)

    try:
        navigate(not_now, "make-it-yours")
        navigate((233, 407), "companion-idle")
        online = read_live()
        credit = read_credits()
        sensor = device.read_snapshot()
        sensor["network"] = {"connected": True, "ssid": "CODY-STUDIO", "rssi": -48}
        sensor["clock"] = {"epoch_seconds": online["utc_epoch"], "utc_offset_minutes": online["utc_offset_minutes"]}
        device.apply_snapshot(sensor)
        publish(online, credit)
        time.sleep(1.4)
        weekly = capture("01-weekly-limit-reset")
        swipe((330, 233), (130, 233))
        time.sleep(1.25)
        context = capture("02-context")
        swipe((330, 233), (130, 233))
        time.sleep(1.25)
        model = capture("03-model")
        if len({heading(weekly), heading(context), heading(model)}) != 3:
            raise AssertionError("Native Counter carousel did not show three distinct pages")
        swipe((130, 233), (330, 233))
        time.sleep(1.25)
        if heading(device.frame()[0]) != heading(context):
            raise AssertionError("Model did not return to Context")

        online = read_live()
        publish(online, credit)
        toggle_pin()
        before = capture("04-context-pinned-connected")
        checked("disconnect only the simulator Codex feed", offer(None, 0))
        time.sleep(1.15)
        offline = capture("05-context-pinned-disconnected")
        renewed = read_live()
        credit = read_credits()
        publish(renewed, credit)
        time.sleep(1.25)
        restored = capture("06-context-pinned-reconnected")
        marker = (318, 38, 338, 62)
        values = (90, 129, 377, 355)
        if any(heading(frame) != heading(context) for frame in (before, offline, restored)):
            raise AssertionError("The pinned Context page changed during reconnection")
        if any(frame.crop(marker).tobytes() != before.crop(marker).tobytes() for frame in (offline, restored)):
            raise AssertionError("The native pin indicator changed during reconnection")
        offline_values = offline.crop(values).tobytes()
        if any(frame.crop(values).tobytes() == offline_values for frame in (before, restored)):
            raise AssertionError("Context did not hide values offline and restore them on reconnection")

        # Credits is a Statistics page. Capture the actual enabled sequence, including
        # its visibility decision when Codex did not report a balance or vouchers.
        device.boot()
        time.sleep(1.25)
        tap((316, 333))
        time.sleep(1.25)
        capture("07-codex-hub")
        tap((180, 382))
        time.sleep(1.25)
        statistics = []
        seen = set()
        for index in range(8):
            publish(read_live(), credit)
            image = device.frame()[0]
            if heading(image) in seen:
                break
            seen.add(heading(image))
            name = f"statistics-{index + 1:02}"
            capture(name)
            statistics.append(name + ".png")
            swipe((330, 233), (130, 233))
            time.sleep(1.1)
        balance, vouchers, _ = credit
        try:
            plugin = reader.plugin.read()
            plugin_follows_chat = plugin["connected"] and plugin["chat_id"] == expected_chat
        except (OSError, ValueError, RuntimeError):
            plugin_follows_chat = None
        receipt = {"schema": "cody.studio.native-counter-journey.v1", "link_source": "authenticated Cody plugin",
                   "chat_source": "current real Codex session", "same_chat": True,
                   "plugin_follows_chat": plugin_follows_chat, "model_reported": bool(online["model"]),
                   "context_before": {"used": online["context_used"], "capacity": online["context_capacity"]},
                   "context_after": {"used": renewed["context_used"], "capacity": renewed["context_capacity"]},
                   "credits_milliunits": balance if type(balance) is int else None,
                   "credits_unlimited": balance == "unlimited", "reset_vouchers": vouchers,
                   "statistics": statistics}
        (directory / "live-counters.json").write_text(json.dumps(receipt, indent=2) + "\n", encoding="utf-8")
        print(f"Native live Counters, pinned Context and reconnect passed. Captures: {directory}", flush=True)
    finally:
        reader.close()
