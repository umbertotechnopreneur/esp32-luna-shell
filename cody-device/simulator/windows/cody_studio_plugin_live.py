"""Display live PC observations using the native device presenters."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import sys
import time
from functools import partial
from types import SimpleNamespace
from uuid import uuid4

from cody_studio_runner import ROOT, verify_current_build

from cody_external_peer import external_peer_root
sys.path.insert(0, str(external_peer_root() / "mcp"))
from ccp_activity import ACTIVITY_LEASE_SECONDS
from ccp_studio_telemetry import LIVE_ACTIVITY_FIELDS, empty_observation
from cody_studio_account_source import ACCOUNT_GROUPS, NativeAccountSource, current_group

PAGES = {"W04": "Account limits", "W02": "Next weekly reset", "W03": "Chat context",
         "W05": "Account tokens today", "C08": "Cody now", "C07": "Command details", "C05": "Active tools"}
ACCOUNT_PAGES = {"W02", "W04", "W05"}
CHAT_FIELDS = ("chat_id", "turn_id", "chat_title", "model", "phase", "action", "active_tools",
               "context_used", "context_capacity", "cumulative_tokens", "usage_age_ms", "activity_age_ms",
               *LIVE_ACTIVITY_FIELDS)
CONTEXT_FIELDS = ("context_used", "context_capacity", "cumulative_tokens")
ACTIVITY_LIMIT_MS = int(1000 * ACTIVITY_LEASE_SECONDS)
AGE_FIELDS = {fields[-1] for fields in ACCOUNT_GROUPS.values()} | {
    "usage_age_ms", "activity_age_ms", "compaction_age_ms", "turn_elapsed_ms"}
PAGE_VALUES = {"W02": ("weekly_reset_epoch",), "W04": ("weekly_remaining_bps", "short_remaining_bps"),
               "W05": ("today_tokens",), "C05": ("active_tools",)}

# sample: One already correlated chat observation from the plugin or journal.
# elapsed_ms: Monotonic time since the observation was copied.
# Ages measurements without transferring state from an unrelated chat.
def age_chat_fields(sample, elapsed_ms):
    for key in ("usage_age_ms", "activity_age_ms", "compaction_age_ms"):
        age = sample[key]
        sample[key] = age + elapsed_ms if age is not None and age >= 0 else None
    if sample["turn_elapsed_ms"] is not None and sample["phase"] in ("working", "running", "editing", "paused"):
        sample["turn_elapsed_ms"] += elapsed_ms
    activity_age = sample["activity_age_ms"]
    if not sample["chat_id"] or activity_age is None or activity_age >= ACTIVITY_LIMIT_MS:
        sample.update(active_tools=None, active_tool_kinds=None, phase="unavailable", action="",
                      turn_elapsed_ms=None)
    usage_age = sample["usage_age_ms"]
    if not sample["chat_id"] or usage_age is None or usage_age >= ACTIVITY_LIMIT_MS:
        sample.update(dict.fromkeys(CONTEXT_FIELDS))
    if sample["compaction"] not in (None, "none") and (
            sample["compaction_age_ms"] is None or sample["compaction_age_ms"] >= ACTIVITY_LIMIT_MS):
        sample["compaction"] = "stale"


# sample: Last read from the selected sources; retained unchanged for the next paint.
# elapsed_ms: Monotonic time since the read completed, including time waiting for a replacement.
# now_epoch: Current wall time for UTC day and allowance reset boundaries.
def age_live_observation(sample, elapsed_ms, now_epoch):
    current = dict(sample, utc_epoch=now_epoch)
    sources = sample.get("sources")
    groups = {}
    for group, fields in ACCOUNT_GROUPS.items():
        values = current_group(sample, group, now_epoch, elapsed_ms)
        current.update(values if values is not None else dict.fromkeys(fields))
        if values is not None and sources is not None:
            groups[group] = dict(sources["account"]["groups"][group], age_ms=values[fields[-1]])

    age_chat_fields(current, elapsed_ms)

    if sources is not None:
        current["available"] = bool(groups) or sources["chat"]["available"]
        current["sources"] = dict(sources, account={"available": bool(groups), "groups": groups})
    return current


def combined_status(sources):
    labels = []
    for name, label in (("weekly", "Week"), ("short", "Short window"), ("today", "Today")):
        observation = sources["account"]["groups"].get(name)
        if observation:
            origin = "Cody plugin" if observation["source"] == "plugin" else "Codex account"
            labels.append(f"{label}: {origin} ({observation['age_ms'] // 1000}s)")
    accounts = " · ".join(labels) if labels else "No current account figures"
    chat = sources["chat"]
    chat_label = "Selected chat on this PC" if chat["available"] else chat["status"]
    link = "Connected" if sources["plugin"]["connected"] else "Disconnected"
    return f"Cody plugin · {link}\nAccount · {accounts}\nChat · {chat_label}"


def page_available(page, sample):
    if page in ("C07", "C08"):
        return sample["phase"] not in ("", "unavailable", "none")
    if page == "W03":
        # The native page shows a valid chat limit and uses it to calculate remaining tokens.
        capacity = sample["context_capacity"]
        return capacity is not None and capacity > 0
    return any(sample[key] is not None for key in PAGE_VALUES[page])


def current_page_status(page, sample, status):
    if "sources" in sample:
        status = combined_status(sample["sources"])
    return status if page_available(page, sample) else f"{status}\n{PAGES[page]} unavailable."


# No parameters. Verify and load the native renderer once for this window or capture batch.
# Raises the loader's original provenance error for an unbuilt or outdated library.
def native_renderer():
    from cody_native_runtime import load_runtime_library
    from cody_studio_plugin_native import render_live_page
    return partial(render_live_page, SimpleNamespace(api=load_runtime_library("graphics-device")))


class PluginTelemetry:
    # self: Observes only an existing local plugin owner; never opens or renews an MCP lease.
    # Raises the local broker's transport or credential error if it is unavailable.
    def read(self):
        from ccp_runtime import control_secret, exchange
        sample = exchange("studio/telemetry", {}, control_secret(), timeout=3)
        defaults = empty_observation("plugin")
        if (not isinstance(sample, dict) or defaults.keys() - LIVE_ACTIVITY_FIELDS - sample.keys() or
                sample.keys() - defaults.keys()):
            raise ValueError("The running plugin does not support the current Studio telemetry format")
        if sample["schema"] != "cody.studio.telemetry.v1" or sample["source"] != "plugin":
            raise ValueError("The broker returned a different telemetry source")
        defaults.update(sample)
        return defaults


class CombinedTelemetry:
    # plugin: Authenticated source for account windows, daily totals and connection only.
    # session: Local reader bound to the one chat explicitly selected for this view.
    # fallback: Rate-limited read of the signed-in Codex account with plugins and MCP disabled.
    def __init__(self, plugin, session, fallback):
        self.plugin = plugin
        self.session = session
        self.fallback = fallback

    # Closes the background account reader without touching the plugin or other sessions.
    def close(self):
        self.fallback.close()

    # wait_for_session: In capture mode finish the bounded journal scan before querying the plugin.
    # Returns the two independently observed groups, with explicit per-group availability and provenance.
    def observe(self, wait_for_session=False):
        read_chat = capture_input if wait_for_session else read_frame_input
        chat, chat_status = read_chat(self.session, "session")
        chat_read = time.monotonic()
        account, account_status = read_frame_input(self.plugin, "plugin")
        plugin_read = time.monotonic()
        plugin_open = account["available"] and account["connected"]
        need_account = not plugin_open or any(current_group(account, name, account["utc_epoch"]) is None
                                              for name in ACCOUNT_GROUPS)
        direct = self.fallback.read(wait=wait_for_session) if need_account else None
        sample = empty_observation("combined")
        plugin_elapsed = int((time.monotonic() - plugin_read) * 1000)
        provenance = {}
        for name in ACCOUNT_GROUPS:
            snapshot, source = account, "plugin"
            values = current_group(account, name, sample["utc_epoch"], plugin_elapsed) if plugin_open else None
            if values is None and direct is not None:
                snapshot, source = direct, "codex-account"
                values = current_group(direct, name, sample["utc_epoch"])
            if values is not None:
                sample.update(values)
                provenance[name] = {"source": source, "read_at_epoch": snapshot["utc_epoch"],
                                    "age_ms": values[ACCOUNT_GROUPS[name][-1]]}
        account_available = bool(provenance)
        if chat["available"]:
            sample.update((key, chat[key]) for key in CHAT_FIELDS)
            # A plugin RPC may take several seconds. Preserve the age at this combined frame's boundary.
            elapsed_ms = int((time.monotonic() - chat_read) * 1000)
            age_chat_fields(sample, elapsed_ms)
            # The journal owns the selected chat. Borrow a hook-only compaction
            # observation only when both independent sources agree on its exact turn.
            if (plugin_open and chat["turn_id"] and chat["turn_id"] == account["turn_id"] and
                    chat["chat_id"] == account["chat_id"] and account["compaction"] is not None):
                sample["compaction"] = account["compaction"]
                sample["compaction_sequence"] = account["compaction_sequence"]
                age = account["compaction_age_ms"]
                sample["compaction_age_ms"] = age + plugin_elapsed if age is not None else None
                if sample["compaction"] != "none" and (
                        sample["compaction_age_ms"] is None or sample["compaction_age_ms"] >= ACTIVITY_LIMIT_MS):
                    sample["compaction"] = "stale"
                # PostCompact confirms completion. A journal measurement of the
                # same age (millisecond resolution) or older cannot confirm new usage.
                usage_age = sample["usage_age_ms"]
                if sample["compaction"] == "refreshed" and (
                        usage_age is None or usage_age >= sample["compaction_age_ms"]):
                    sample.update(dict.fromkeys((*CONTEXT_FIELDS, "usage_age_ms")))
        sample["connected"] = plugin_open
        sample["available"] = account_available or chat["available"]
        sample["sources"] = {
            "account": {"available": account_available, "groups": provenance},
            "plugin": {"connected": plugin_open, "read_at_epoch": account["utc_epoch"], "status": account_status},
            "chat": {"source": "session", "available": chat["available"], "read_at_epoch": chat["utc_epoch"],
                     "status": chat_status},
        }
        # Only the chat reader's one-way identity is retained. The broker may be following a different chat.
        if chat["available"]:
            sample["sources"]["chat"]["session_sha256"] = chat["chat_id"]
        return sample, combined_status(sample["sources"])


# name: Explicit source selection. A stopped broker never falls back to journal data.
# thread: Explicit session ID supplied by the owner or inherited from the Codex chat.
# Raises ValueError when a session source was requested without identifying the intended chat.
def select_source(name, thread):
    if name == "plugin":
        return PluginTelemetry()
    from ccp_studio_session import SessionTelemetry
    if not thread:
        raise ValueError("Select the Codex thread with --thread or launch from that Codex chat")
    session = SessionTelemetry(thread)
    return CombinedTelemetry(PluginTelemetry(), session, NativeAccountSource()) if name == "combined" else session


# reader: Read-only selected plugin or session source.
# name: Explicit source label retained on unavailable frames.
# Returns an empty sample and an actionable host status on source or transport failure.
def read_frame_input(reader, name):
    if name == "combined":
        return reader.observe()
    try:
        sample = reader.read()
    except (OSError, sqlite3.Error, ValueError, RuntimeError):
        if name == "plugin":
            return empty_observation(name), "Plugin unavailable. Open Codex with the updated Cody plugin."
        sample = empty_observation(name)
        sample["reason"] = "Session unavailable"
    if not sample["available"]:
        if name == "plugin":
            return sample, "Waiting for Codex to connect to the Cody plugin."
        if sample.get("reason"):
            return sample, "Couldn't read this chat. Check the selected thread and its local session file."
        return sample, "Reading the selected chat…"
    return sample, "Connected to the Cody plugin" if name == "plugin" else "Reading from the selected chat on this PC"


# reader: One source instance retaining its bounded scan cursor.
# name: Explicit source selection. Only a session file can have another pending scan segment.
# Returns one observed sample for all selected pages, or the explicit unavailable state at timeout.
def capture_input(reader, name):
    if name == "combined":
        return reader.observe(wait_for_session=True)
    deadline = time.monotonic() + 10
    while True:
        sample, status = read_frame_input(reader, name)
        if name != "session" or sample["available"] or sample.get("reason"):
            return sample, status
        if time.monotonic() >= deadline:
            return sample, "This chat is still loading. Open the live window or retry the capture."
        time.sleep(0.05)


# pages: Supported page IDs; 'all' is expanded before this function.
# sample: One read shared by every frame in this capture.
# status: Host-side explanation for that read.
# build: Validated native dependency provenance.
# rendered_images: Optional frames already painted from this sample by the live window.
# Raises IO or native presentation errors without constructing substitute pixels.
def capture(pages, sample, status, build, rendered_images=None):
    render = native_renderer() if rendered_images is None else None
    directory = ROOT / "artifacts/simulator/studio/live-codex" / uuid4().hex
    directory.mkdir(parents=True)
    frames = {}
    for page in pages:
        image = render(page, sample) if rendered_images is None else rendered_images[page]
        image.save(directory / (page + ".png"))
        frames[page] = {"file": page + ".png", "pixel_sha256": hashlib.sha256(image.tobytes()).hexdigest(),
                        "available": page_available(page, sample)}
        if "sources" in sample:
            frames[page]["source_group"] = "account" if page in ACCOUNT_PAGES else "chat"
    # Receipts retain the source and numeric evidence, never titles, original paths or command arguments.
    public = {key: value for key, value in sample.items() if value is None or type(value) in (bool, int)}
    manifest = {"schema": "cody.studio.live-capture.v1", "source": sample["source"], "status": status,
                "library_sha256": build["library_sha256"], "observation": public, "frames": frames}
    if "sources" in sample:
        manifest["sources"] = sample["sources"]
    (directory / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(status, flush=True)
    print(directory / "manifest.json", flush=True)
    return 0 if any(frame["available"] for frame in frames.values()) else 1


# reader: Local read-only source polled on one background thread.
# name: Selected source kind shown alongside the device canvas.
# page: Initial native page.
# build: Validated renderer provenance retained for F12 captures.
# Raises ordinary Tk, loader or native raster errors rather than substituting a mock screen.
def window(reader, name, page, build):
    import tkinter as tk
    from tkinter import ttk
    from PIL import ImageTk

    render = native_renderer()
    root = tk.Tk()
    source_title = {"plugin": "Cody plugin", "session": "Selected chat on this PC",
                    "combined": "Cody plugin and selected chat"}[name]
    root.title(f"Cody Studio · Live Codex · {source_title}")
    root.resizable(False, False)
    page_ids = tuple(PAGES)
    picker = ttk.Combobox(root, state="readonly", values=tuple(PAGES.values()))
    picker.current(page_ids.index(page))
    picker.pack(fill="x", padx=8, pady=8)
    canvas = ttk.Label(root)
    canvas.pack()
    status = f"Connecting… {source_title}"
    info = ttk.Label(root, wraplength=450, text=status)
    info.pack(anchor="w", padx=8, pady=8)
    current = empty_observation(name)
    observed_at = time.monotonic()
    displayed = None
    pixel_input = None
    pool = ThreadPoolExecutor(max_workers=1)
    future = None

    # event: Optional Tk selection change.
    # Uses only native firmware pixels for the device canvas.
    def paint(event=None):
        nonlocal displayed, pixel_input
        page_id = page_ids[picker.current()]
        elapsed_ms = int((time.monotonic() - observed_at) * 1000)
        sample = age_live_observation(current, elapsed_ms, int(time.time()))
        explanation = current_page_status(page_id, sample, status)
        if explanation != info.cget("text"):
            info.configure(text=explanation)
        # Most fields are unchanged between reads. Render the seconds shown by
        # Activity and animate only Cody's live thinking, tool and compaction poses.
        fields = {key: value for key, value in sample.items() if key not in AGE_FIELDS and key != "sources"}
        if page_id in ("C07", "C08"):
            for timer in ("compaction_age_ms", "turn_elapsed_ms"):
                age = sample[timer]
                fields[timer] = age // 1000 if age is not None else None
            if page_id == "C08" and (sample["phase"] in ("working", "editing", "running") or
                                     sample["compaction"] == "active"):
                fields["animation_sample"] = int(time.monotonic() * 4)
        if pixel_input != (page_id, fields):
            image = render(page_id, sample)
            canvas.image = ImageTk.PhotoImage(image)
            canvas.configure(image=canvas.image)
            pixel_input = page_id, fields
        else:
            image = displayed[3]
        displayed = page_id, sample, explanation, image

    # event: F12 on the live window. Save the exact displayed frame and its observation.
    # Raises the ordinary capture file or native presentation error.
    def save_visible(event):
        paint()
        page_id, observation, explanation, image = displayed
        capture([page_id], observation, explanation, build, {page_id: image})
        return "break"

    def read_frame():
        sample, explanation = read_frame_input(reader, name)
        return sample, explanation, time.monotonic()

    def age_display():
        paint()
        root.after(250, age_display)

    # Poll the selected source with one in-flight read. A failure clears the previous frame.
    def refresh():
        nonlocal future, current, status, observed_at
        if future is None:
            future = pool.submit(read_frame)
        if not future.done():
            root.after(75, refresh)
            return
        current, status, observed_at = future.result()
        future = None
        paint()
        root.after(1200, refresh)

    picker.bind("<<ComboboxSelected>>", paint)
    root.bind("<F12>", save_visible)
    paint()
    root.after_idle(refresh)
    root.after(250, age_display)
    try:
        root.mainloop()
    finally:
        pool.shutdown(wait=True, cancel_futures=True)
    return 0


# No parameters. This Companion inspection uses an explicitly supplied external CCP peer.
# Returns nonzero on capture without a live source, or propagates setup and native build errors.
def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", choices=("plugin", "session", "combined"), default="plugin")
    parser.add_argument("--thread")
    parser.add_argument("--page", type=str.upper, choices=(*PAGES, "ALL"), default="W04")
    parser.add_argument("--capture", action="store_true")
    args = parser.parse_args()
    if args.page == "ALL" and not args.capture:
        parser.error("ALL selects multiple capture pages; choose one initial page in the live window")
    if args.thread and args.source == "plugin":
        parser.error("--thread requires --source session or combined")
    build = verify_current_build()
    reader = select_source(args.source, args.thread or os.environ.get("CODEX_THREAD_ID"))
    try:
        if args.capture:
            sample, status = capture_input(reader, args.source)
            sample = age_live_observation(sample, 0, int(time.time()))
            if args.page == "ALL":
                if "sources" in sample:
                    status = combined_status(sample["sources"])
                return capture(PAGES, sample, status, build)
            return capture([args.page], sample, current_page_status(args.page, sample, status), build)
        return window(reader, args.source, args.page, build)
    finally:
        if args.source == "combined":
            reader.close()


if __name__ == "__main__":
    raise SystemExit(main())
