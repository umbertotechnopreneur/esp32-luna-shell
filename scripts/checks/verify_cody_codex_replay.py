"""Replay observed Codex activity through the broker projection and the native Studio display."""

from array import array
from pathlib import Path
import sys
import time
from types import SimpleNamespace
from unittest.mock import Mock
from uuid import uuid4


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "cody-device/simulator/windows"))
from cody_external_peer import external_peer_root
sys.path.insert(0, str(external_peer_root() / "mcp"))
sys.path.insert(0, str(ROOT / "cody-device/simulator/windows"))

from ccp_activity import ActivityStore
from ccp_chat_title import ChatTitleObservation, TitleState
from ccp_codex_hooks import hook_metadata
from ccp_presence import AppState
from ccp_studio_telemetry import broker_observation
from cody_studio_plugin_live import age_live_observation
from cody_studio_plugin_native import render_live_page
from cody_studio_runner import verify_current_build


# frame: Completed case rendered by the native Cody display.
# Returns a bounded preview in the existing RGB565 input format.
def thumbnail(frame):
    from PIL import Image

    small = frame.resize((56, 56), Image.Resampling.BOX)
    pixels = small.tobytes()
    return array("H", ((red >> 3) << 11 | (green >> 2) << 5 | (blue >> 3)
                       for red, green, blue in zip(pixels[::3], pixels[1::3], pixels[2::3]))).tobytes()


# No parameters. The broker owns an isolated hook lifecycle and writes only simulator captures.
# Raises hook/renderer errors or a mismatched source, stage or frame assertion.
def run():
    build = verify_current_build()
    directory = ROOT / "artifacts/simulator/codex-replay" / uuid4().hex
    directory.mkdir(parents=True)
    started = time.monotonic()
    owner = ActivityStore()
    usage = Mock()
    owner._usage = usage
    build_chat = "SIMULATED-cody-replay"
    build_turn = "SIMULATED-build-turn"
    review_chat = "SIMULATED-cody-review"
    review_turn = "SIMULATED-review-turn"
    build_line = r".\scripts\device.ps1 build -Profile cody-companion -BuildMode Debug -Jobs 4"
    drive_tool = "mcp__codex_apps__google_drive_fetch"
    drive_label = "Google Drive: read item"
    owner._titles = SimpleNamespace(
        poll=lambda session, _: ChatTitleObservation("Cody build and review" if session == build_chat else
                                                    "Check test results", TitleState.CURRENT, started))
    presence = SimpleNamespace(state=AppState.OPEN)
    responder = SimpleNamespace(app_presence=SimpleNamespace(snapshot=lambda: presence),
                                current_account_observation=lambda: None)
    counters = {"used": 174000, "capacity": 200000, "input": 173000,
                "output": 1000, "cumulative": 420000}
    usage.poll.return_value = ((counters, started), ("gpt-6-astra", "high", started))

    # event: Allowlisted synthetic hook name.
    # session: Synthetic chat originating the event.
    # turn: Synthetic turn within the originating chat.
    # emitted_ns: Optional original hook time when a delivery arrives out of order.
    # values: Original tool or compaction metadata.
    # Isolated IDs prevent this replay from following a real chat.
    def observe(event, *, session=build_chat, turn=build_turn, emitted_ns=None, **values):
        event_metadata = hook_metadata({"hook_event_name": event, "session_id": session,
                                       "turn_id": turn, "cwd": "E:/SIMULATED-Cody", **values})
        return owner.observe(dict(event_metadata, emitted_ns=time.monotonic_ns() if emitted_ns is None else emitted_ns))

    # name: Evidence basename. page: Native Codex page. sample: Optional aged or explicitly synthetic observation.
    # image_batch: Bounded synthetic image metadata and native preview bytes, when explicitly supplied.
    def capture(name, page, sample=None, image_batch=None):
        view = render_live_page(None, page, sample if sample is not None else broker_observation(responder, owner),
                                image_batch=image_batch)
        assert view.size == (466, 466) and view.mode == "RGB"
        view.save(directory / (name + ".png"))
        return view

    observe("UserPromptSubmit", model="gpt-6-astra")
    thinking = capture("01-cody-thinking", "C08")
    observe("PreToolUse", tool_use_id="SIMULATED-command", tool_name="exec_command",
            tool_input={"cmd": build_line})
    command = broker_observation(responder, owner)
    assert command["phase"] == "running" and command["action"] == build_line
    typing = capture("02-cody-running-build", "C08", command)
    assert typing.tobytes() != thinking.tobytes()
    full_line = capture("03-build-with-arguments", "C07", command)

    observe("PreToolUse", tool_use_id="SIMULATED-drive", tool_name=drive_tool)
    parallel = broker_observation(responder, owner)
    assert len(parallel["active_tools"]) == 2 and len(set(parallel["active_tool_kinds"])) == 2
    listing = capture("04-parallel-active-tools", "C05", parallel)
    observe("PostToolUse", tool_use_id="SIMULATED-drive", tool_name=drive_tool)

    observe("PreCompact", trigger="auto")
    compacting = broker_observation(responder, owner)
    assert compacting["compaction"] == "active" and compacting["compaction_sequence"] > 0
    compact_frame = capture("05-cody-compacting", "C08", compacting)
    assert compact_frame.tobytes() != typing.tobytes()
    capture("06-context-while-compacting", "W03", compacting)
    observe("PostCompact", trigger="auto")
    refreshed = broker_observation(responder, owner)
    assert refreshed["compaction"] == "refreshed" and refreshed["context_used"] is None
    capture("07-compacted-waiting-for-data", "C08", refreshed)

    counters_after = dict(counters, used=85000, cumulative=420250)
    usage.poll.return_value = ((counters_after, time.monotonic()), ("gpt-6-astra", "high", started))
    observe("Stop")
    finished = broker_observation(responder, owner)
    assert finished["active_tools"] == [] and finished["action"] == ""
    assert finished["context_used"] == 85000
    context = capture("08-context-after-fresh-measurement", "W03", finished)
    stale_context = render_live_page(None, "W03", dict(finished, compaction_age_ms=120000))
    footer = (73, 350, 393, 390)
    assert context.crop(footer).tobytes() != stale_context.crop(footer).tobytes(), "Fresh compaction rendered as stale"
    # A selected chat can wait for its first count; an aged count retains the
    # exact numeric rows with a distinct caption and muted headline.
    measured = dict(finished, compaction="none")
    fresh_window = render_live_page(None, "W03", measured)
    aged_window = render_live_page(None, "W03", dict(measured, usage_age_ms=120000))
    pending_window = render_live_page(None, "W03", dict(measured, context_used=None,
        context_capacity=None, cumulative_tokens=None, usage_age_ms=None))
    offline_window = render_live_page(None, "W03", dict(measured, available=False, connected=False))
    numbers = (73, 268, 393, 327)
    caption = (73, 150, 393, 177)
    assert fresh_window.crop(numbers).tobytes() == aged_window.crop(numbers).tobytes(), "Aging lost exact counters"
    assert aged_window.crop(numbers).tobytes() != pending_window.crop(numbers).tobytes(), "Missing counters became numeric"
    assert aged_window.crop(caption).tobytes() != fresh_window.crop(caption).tobytes(), "Aged context looked current"
    assert pending_window.crop((73, 195, 393, 239)).tobytes() != offline_window.crop((73, 195, 393, 239)).tobytes(), "Pending and disconnected look identical"
    capture("09-tools-after-stop-without-tool-end", "C05", finished)
    expired = age_live_observation(compacting, 121000, compacting["utc_epoch"] + 121)
    capture("10-expired-activity", "C08", expired)

    # RGB565 preview inputs come from native frames already acquired in this replay.
    thumbnails = [thumbnail(frame) for frame in (full_line, listing, context)]
    confirmed_images = (19, thumbnails)
    with_images = capture("11-cody-viewed-19-images", "C08", dict(finished, source="synthetic"),
                          image_batch=confirmed_images)
    no_images = capture("12-cody-no-invented-image-results", "C08", finished)
    assert with_images.crop((100, 280, 366, 393)).tobytes() != no_images.crop((100, 280, 366, 393)).tobytes()
    try:
        render_live_page(None, "C08", finished, image_batch=confirmed_images)
    except ValueError:
        pass
    else:
        raise AssertionError("The live broker was able to inject synthetic thumbnails")

    second_build_turn = "SIMULATED-second-build-turn"
    shared_tool_id = "SIMULATED-shared-drive"
    observe("UserPromptSubmit", turn=second_build_turn, model="gpt-6-astra")
    observe("PreToolUse", turn=second_build_turn, tool_use_id=shared_tool_id, tool_name=drive_tool)
    observe("PreToolUse", turn=second_build_turn, tool_use_id="SIMULATED-second-build",
            tool_name="exec_command", tool_input={"cmd": build_line})
    first_chat = broker_observation(responder, owner)
    assert first_chat["phase"] == "running" and first_chat["action"] == build_line
    assert first_chat["chat_title"] == "Cody build and review"
    assert first_chat["active_tools"] == ["device.ps1 build", drive_label]
    assert first_chat["active_tool_kinds"] == ["terminal", "drive"]
    before_switch_tools = capture("17-c05-both-tools-before-switch", "C05", first_chat)
    fallback_icons = render_live_page(None, "C05", dict(first_chat, active_tool_kinds=["generic", "generic"]))
    assert before_switch_tools.tobytes() != fallback_icons.tobytes(), "C05 ignored the tool provider icons"
    before_switch_detail = capture("18-c07-build-before-switch", "C07", first_chat)
    before_switch_cody = capture("19-c08-build-before-switch", "C08", first_chat)

    usage.poll.return_value = (None, None)
    observe("UserPromptSubmit", session=review_chat, turn=review_turn, model="gpt-6-astra")
    switched = broker_observation(responder, owner)
    assert switched["chat_id"] != first_chat["chat_id"] and switched["turn_id"] != first_chat["turn_id"]
    assert switched["chat_title"] == "Check test results" and switched["phase"] == "working"
    assert switched["context_used"] is None and switched["action"] == "" and switched["active_tools"] == []
    capture("13-cody-after-switching-chat", "C08", switched)

    # A matching invocation ID in another chat must still be independently correlated.
    observe("PreToolUse", session=review_chat, turn=review_turn, tool_use_id=shared_tool_id, tool_name=drive_tool)
    processing = broker_observation(responder, owner)
    assert processing["action"] == "Tool: " + drive_label
    assert processing["active_tools"] == [drive_label] and processing["active_tool_kinds"] == ["drive"]
    review_tools = capture("20-c05-drive-in-second-chat", "C05", processing)
    review_detail = capture("21-c07-drive-in-second-chat", "C07", processing)
    running_frame = capture("14-cody-second-chat-running", "C08", processing)
    detail_title = (73, 126, 393, 180)
    detail_icon = (96, 185, 169, 237)
    cody_title = (73, 126, 393, 153)
    assert before_switch_tools.tobytes() != review_tools.tobytes()
    assert before_switch_detail.crop(detail_title).tobytes() != review_detail.crop(detail_title).tobytes()
    assert before_switch_detail.crop(detail_icon).tobytes() != review_detail.crop(detail_icon).tobytes()
    assert before_switch_cody.crop(cody_title).tobytes() != running_frame.crop(cody_title).tobytes()

    # The original Drive finishes first but its completion arrives after the build's.
    delayed_drive_at = time.monotonic_ns()
    observe("PostToolUse", turn=second_build_turn, tool_use_id="SIMULATED-second-build", tool_name="exec_command")
    delayed = observe("PostToolUse", turn=second_build_turn, tool_use_id=shared_tool_id,
                      tool_name=drive_tool, emitted_ns=delayed_drive_at)
    assert delayed.state_only and not delayed.followed
    after_late = broker_observation(responder, owner)
    for field in ("chat_id", "turn_id", "chat_title", "action", "active_tools", "active_tool_kinds"):
        assert after_late[field] == processing[field], f"Background completions changed the followed {field}"
    assert capture("22-c05-after-old-completions", "C05", after_late).tobytes() == review_tools.tobytes()
    assert render_live_page(None, "C07", after_late).tobytes() == review_detail.tobytes()
    current_cody = capture("23-c08-after-old-completions", "C08", after_late)
    # Retired text is stable even when the character animation advances between captures.
    for bounds in (cody_title, (72, 330, 394, 415)):
        assert current_cody.crop(bounds).tobytes() == running_frame.crop(bounds).tobytes(), (
            "Cody Now text changed after background completions")

    observe("UserPromptSubmit", turn=second_build_turn, model="gpt-6-astra")
    returned = broker_observation(responder, owner)
    assert returned["chat_id"] == first_chat["chat_id"] and returned["turn_id"] == first_chat["turn_id"]
    assert returned["chat_title"] == first_chat["chat_title"]
    assert returned["phase"] == "working" and returned["action"] == "" and returned["active_tools"] == []
    capture("24-c05-original-chat-with-both-tools-finished", "C05", returned)
    observe("UserPromptSubmit", session=review_chat, turn=review_turn, model="gpt-6-astra")
    observe("Stop", turn=second_build_turn)
    assert broker_observation(responder, owner)["active_tools"] == [drive_label]
    presence.state = AppState.CLOSED
    lost = broker_observation(responder, owner)
    assert not lost["available"] and not lost["connected"] and lost["chat_id"] == "" and lost["action"] == ""
    assert lost["active_tools"] is None and lost["context_used"] is None
    offline_frame = capture("15-cody-plugin-disconnected", "C08", lost)
    assert running_frame.tobytes() != offline_frame.tobytes()

    observe("Interrupt", session=review_chat, turn=review_turn)
    observe("PostToolUse", session=review_chat, turn=review_turn, tool_use_id=shared_tool_id, tool_name=drive_tool)
    presence.state = AppState.OPEN
    reconnected = broker_observation(responder, owner)
    assert reconnected["connected"] and reconnected["chat_id"] == switched["chat_id"]
    assert reconnected["phase"] == "interrupted" and reconnected["action"] == "" and reconnected["active_tools"] == []
    resumed_frame = capture("16-cody-reconnected-after-interrupt", "C08", reconnected)
    assert resumed_frame.tobytes() != offline_frame.tobytes()
    if verify_current_build() != build:
        raise RuntimeError("The runtime changed during the Codex replay")
    print(f"Native Codex replay passed. SIMULATED evidence: {directory}", flush=True)


if __name__ == "__main__":
    run()
