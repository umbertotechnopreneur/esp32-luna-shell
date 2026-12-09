"""Read bounded, presentation-safe activity from two explicitly selected native Codex journals."""

from collections import OrderedDict
from datetime import datetime
import ctypes
import json
import os
from pathlib import Path
import sqlite3
import time

from ccp_chat_title import NativeChatTitleReader
from ccp_codex_hooks import decode_hook
from ccp_project_color import NativeProjectColors
from ccp_state_registry import SOURCE_LIMITS, StateRegistry, token
from ccp_studio_command import tool_script_command_label
from ccp_usage import resolved_native_path

# session: Exact native chat ID chosen for this run.
# home: Canonical local Codex data root; a journal may not escape it.
# Returns the genuine title, verified project root and native journal path.
def locate(session, home):
    with sqlite3.connect((home / "state_5.sqlite").as_uri() + "?mode=ro", uri=True) as db:
        row = db.execute("SELECT rollout_path,cwd,source FROM threads WHERE id=? AND archived=0",
                         (session,)).fetchone()
    if not row or row[2] not in ("vscode", "cli", "exec"):
        raise ValueError("Select a real, unarchived user chat for this demonstration")
    path = resolved_native_path(row[0])
    if not path.is_relative_to(home / "sessions"):
        raise ValueError("The native chat points outside its session directory")
    title = NativeChatTitleReader().read_once(session, row[1]).title
    if not title:
        raise ValueError("The selected chat has no displayable native title")
    return title, row[1], path


# text: Native UTC timestamp from the original journal.
# Returns Unix seconds or propagates the original invalid-format error.
def timestamp(text):
    return datetime.fromisoformat(text.replace("Z", "+00:00")).timestamp()


# session: Explicit user-selected native identity.
# path: Validated local file belonging to that session.
# limit_time: Optional upper bound for a clearly dated replay of two real concurrent turns.
# Returns the last observed turn and its real tool boundaries. Bodies and arguments stay out of the projection.
def read_turn(session, path, limit_time):
    turn, prompt_at, stopped = "", 0.0, False
    calls = OrderedDict()
    with path.open("rb") as stream:
        header = json.loads(stream.readline())
        if header.get("type") != "session_meta" or header["payload"].get("id") != session:
            raise ValueError("Native journal identity differs from the selected chat")
        for raw in stream:
            if len(raw) > 4000000 or not any(key in raw[:350] for key in (
                    b'task_started', b'task_complete', b'turn_aborted', b'function_call',
                    b'custom_tool_call', b'compacted')):
                continue
            item = json.loads(raw)
            at = timestamp(item["timestamp"])
            if at > limit_time:
                break
            payload = item.get("payload", {})
            kind = payload.get("type")
            if item["type"] == "event_msg" and kind == "task_started":
                turn, prompt_at, stopped = payload["turn_id"], at, False
                calls.clear()
            elif item["type"] == "event_msg" and kind in ("task_complete", "turn_aborted"):
                if payload.get("turn_id", turn) == turn:
                    stopped = True
            elif turn and not stopped and item["type"] == "response_item":
                identity = payload.get("call_id")
                if not identity:
                    continue
                if kind in ("function_call", "custom_tool_call"):
                    name = payload["name"]
                    label = ""
                    if kind == "custom_tool_call" and name == "exec" and isinstance(payload.get("input"), str):
                        # Native journals spell this built-in bare; apply the same public
                        # command vocabulary as Codex hooks, without forwarding arguments.
                        name = "functions.exec"
                        label = tool_script_command_label(payload["input"], show_public_arguments=False)
                    calls[identity] = [name, at, None, label]
                    if len(calls) > 36:
                        calls.popitem(last=False)
                elif kind in ("function_call_output", "custom_tool_call_output") and identity in calls:
                    calls[identity][2] = at
    if not turn or stopped:
        raise ValueError("The selected chat has no open turn at the requested observation time")
    return turn, prompt_at, calls


# api: Native device library exposing its bounded StateStore import.
# Returns the exact chat IDs, titles, observed times and original invocation count used for this run.
# Raises before publication if an identity, project, native event or state document cannot be verified.
def import_chats(api):
    sessions = [os.environ["CODY_FOLLOW_THREAD"], os.environ["CODY_QUESTION_THREAD"]]
    if sessions[0] == sessions[1]:
        raise ValueError("Two distinct native chat identities are required")
    home = resolved_native_path(Path(os.environ.get("CODEX_HOME", Path.home() / ".codex")))
    wall = time.time()
    cutoff = timestamp(os.environ["CODY_CHAT_OBSERVED_UTC"]) if "CODY_CHAT_OBSERVED_UTC" in os.environ else wall
    if cutoff > wall:
        raise ValueError("Observation time cannot be in the future")
    registry = StateRegistry()
    rows = []
    roots = {}
    for session in sessions:
        title, cwd, path = locate(session, home)
        roots[session] = cwd
        turn, started, calls = read_turn(session, path, cutoff)
        if not calls:
            raise ValueError("The selected chat has no observed tool activity in this turn")
        # Project real wall timestamps into the monotonic clock used by the registry.
        # Preserve ordering when Codex writes multiple boundaries within the same millisecond.
        latest = 0
        replay_clock = time.monotonic_ns()
        def observe(event, when, **fields):
            nonlocal latest
            mono = time.monotonic_ns()
            stamp = max(latest + 1, replay_clock - round((cutoff - when) * 1e9))
            latest = stamp
            packet = dict(hook_event_name=event, session_id=session, turn_id=turn, cwd=cwd, emitted_ns=stamp, **fields)
            registry.observe(decode_hook(packet, mono))
        observe("UserPromptSubmit", started)
        boundaries = []
        for identity, (name, begin, end, label) in calls.items():
            boundaries.append((begin, identity, name, "PreToolUse", label))
            if end is not None:
                boundaries.append((end, identity, name, "PostToolUse", ""))
        for at, identity, name, event, label in sorted(boundaries, key=lambda b: b[0]):
            fields = {"tool_name": name, "tool_use_id": identity}
            if label:
                fields["command_label"] = label
            observe(event, at, **fields)
        registry.observe_title(session, title, time.monotonic())
        rows.append(dict(id=int(token("chat", (session,)), 16), title=title, calls=len(calls), observed=cutoff))
    observed = NativeProjectColors(home).read(roots)
    colors = {row['id']: observed.get(session, 0) for session, row in zip(sessions, rows)}
    import_registry(api, registry, colors)
    return rows


# api: Isolated native host which owns the real StateStore and rendered display.
# registry: Bounded test registry. No observations are sent to the user's broker.
# colors: Configured project palette IDs keyed by the exact same registry identities.
def import_registry(api, registry, colors):
    owner = "studio-chat-observation"
    binding = registry.binding(owner)
    request = dict(kind="resync", source_id=binding["source_id"], epoch=binding["epoch"],
                   request_id="0000000000000001", revision="0000000000000000")
    envelope = registry.respond(owner, request, SOURCE_LIMITS, chat_activity=True)
    if envelope["kind"] != "snapshot":
        raise RuntimeError("Could not create a bounded state snapshot for the observed chats")
    data = json.dumps(envelope, separators=(",", ":"), ensure_ascii=True).encode("ascii")
    push = api.cody_host_import_chat_snapshot
    push.argtypes = [ctypes.c_char_p, ctypes.c_size_t] + [ctypes.c_uint64] * 4
    push.restype = ctypes.c_int
    result = push(data, len(data), *(int(envelope[k], 16) for k in ("source_id", "epoch", "revision", "request_id")))
    if result:
        raise RuntimeError(f"Native chat StateStore rejected the observed source ({result:#x})")
    apply_color = api.cody_host_set_chat_project_color
    apply_color.argtypes, apply_color.restype = [ctypes.c_uint64, ctypes.c_uint8], ctypes.c_int
    for chat, color in colors.items():
        if color and apply_color(chat, color):
            raise RuntimeError("Native chat projection rejected its project color")


# api: Native off-screen display whose most recent frame has retired.
# Returns a reader for (route, opened, followed, scroll pixels or page, visible IDs).
def chat_view_reader(api):
    read = api.cody_host_chat_view
    read.argtypes = [ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_uint64),
                     ctypes.POINTER(ctypes.c_uint64), ctypes.POINTER(ctypes.c_uint32),
                     ctypes.POINTER(ctypes.c_uint64), ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]
    read.restype = ctypes.c_int

    # Returns the retired browser identity and stable row keys. A modal has no browser state.
    def view():
        route, index, count = ctypes.c_uint32(), ctypes.c_uint32(), ctypes.c_uint32()
        opened, followed = ctypes.c_uint64(), ctypes.c_uint64()
        rows = (ctypes.c_uint64 * 5)()
        err = read(ctypes.byref(route), ctypes.byref(opened), ctypes.byref(followed), ctypes.byref(index),
                   rows, len(rows), ctypes.byref(count))
        if err == 0x105:
            return None
        if err:
            raise RuntimeError(f"Cannot inspect native chat view ({err:#x})")
        return (route.value, opened.value, followed.value, index.value, tuple(rows[:count.value]))
    return view
