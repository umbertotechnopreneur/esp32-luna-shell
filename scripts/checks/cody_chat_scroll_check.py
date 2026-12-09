"""Verify the five-chat physical-style scrolling control in the native SIMULATED display."""

from pathlib import Path
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "cody-desktop/plugins/cody-codex-plugin/mcp"))

from ccp_codex_hooks import decode_hook
from ccp_state_registry import StateRegistry, token
from cody_live_chat_source import chat_view_reader, import_registry


# device: Isolated native display with its production query, drawing and touch owners.
# navigate: Drive a scene transition and wait for its actual destination.
# capture: Save one frame to the current simulator check's capture directory.
# tap: Press and release a logical display point.
# swipe: Drag between two logical display points.
# not_now: Existing onboarding Skip Codex action in this isolated check.
def exercise_active_chat_scroll(device, navigate, capture, tap, swipe, not_now):
    registry = StateRegistry()
    stamp = time.monotonic_ns() - 1_000_000
    ids = []
    for i in range(7):
        chat = f"studio-scroll-{i}"
        project = "Solar" if i in (3, 5) else f"Project-{i}"
        for name in (("UserPromptSubmit", "Stop") if i == 6 else ("UserPromptSubmit",)):
            stamp += 10_000
            event = dict(hook_event_name=name, session_id=chat, turn_id="turn", cwd=f"D:/{project}", emitted_ns=stamp)
            registry.observe(decode_hook(event, stamp))
        registry.observe_title(chat, f"Conversation {i}", time.monotonic())
        ids.append(int(token("chat", (chat,)), 16))
    import_registry(device.api, registry, {ids[3]: 8, ids[5]: 8})
    view = chat_view_reader(device.api)

    def wait_for(predicate):
        end = time.monotonic() + 9
        last = None
        while time.monotonic() < end:
            last = view()
            if last and predicate(last):
                return last
            time.sleep(0.05)
        raise AssertionError(f"Unexpected retired chat view: {last}")

    navigate(not_now, "make-it-yours")
    navigate((233, 407), "companion-idle")
    snapshot = device.read_snapshot()
    snapshot["network"] = {"connected": True, "ssid": "CODY-STUDIO", "rssi": -48}
    device.apply_snapshot(snapshot)
    device.boot()
    time.sleep(1.3)
    tap((151, 236))
    newest = tuple(reversed(ids[1:6]))
    wait_for(lambda v: v[0] == 102 and v[3] == 0 and v[4] == newest[:3])
    first = capture("01-active-chats-top")
    # Two real row renderers for one configured yellow project; the intervening project is unconfigured.
    def brightest_icon(frame, cy):
        tile = frame.crop((101, cy - 18, 138, cy + 18)).convert("RGB")
        return max(tile.getdata(), key=sum)
    yellow, grey, same_yellow = [brightest_icon(first, cy) for cy in (194, 254, 314)]
    if yellow != same_yellow or not (yellow[0] > 225 and yellow[1] > 170 and yellow[2] < 140):
        raise AssertionError(f"Configured project yellow did not match on both chats: {yellow}, {same_yellow}")
    if max(grey) - min(grey) > 35 or max(grey) < 100:
        raise AssertionError(f"Unconfigured project icon did not render neutral grey: {grey}")
    # Flat list rows have no horizontal divider across their label area.
    for y in range(166, 346):
        if all(first.getpixel((x, y)) != (0, 0, 0) for x in range(138, 365)):
            raise AssertionError(f"Line across chat labels at y={y}")

    device.touch(True, 233, 304)
    time.sleep(0.2)
    device.touch(True, 233, 274)
    wait_for(lambda v: v[0] == 102 and v[3] == 30 and v[4] == newest[:4])
    capture("02-active-chats-finger-down")
    device.touch(True, 233, 177)
    wait_for(lambda v: v[0] == 102 and v[3] == 120 and v[4] == newest[-3:])
    device.touch(False, 0, 0)
    time.sleep(0.6)
    bottom = capture("03-active-chats-bottom")
    if view()[0] != 102:
        raise AssertionError("A drag opened a chat")
    if (first.getpixel((383, 172)) == bottom.getpixel((383, 172)) or
            first.getpixel((383, 339)) == bottom.getpixel((383, 339))):
        raise AssertionError("Scrollbar thumb did not move to the bottom")
    tap((233, 316))
    wait_for(lambda v: v[0] == 108 and v[1] == newest[-1])
    capture("04-opened-fifth-chat")
    tap((40, 233))
    wait_for(lambda v: v[0] == 102 and v[3] == 120 and v[4] == newest[-3:])
    swipe((233, 172), (233, 316))
    wait_for(lambda v: v[0] == 102 and v[3] == 0 and v[4] == newest[:3])
    print("Verified top five active chats, held-drag scrolling, scrollbar, fifth-row tap and Back.", flush=True)
