"""Read technical observations from one explicitly selected, local Codex session."""

import hashlib
import json
import os
from pathlib import Path
import re
import sqlite3
import time
import uuid

from ccp_account_limits import FRESH_SECONDS, read_allowance_windows
from ccp_activity import ACTIVITY_LEASE_SECONDS, MAX_ACTIVE_TOOLS, TOOL_PHASES
from ccp_codex_hooks import tool_kind
from ccp_chat_title import NativeChatTitleReader, TitleState
from ccp_studio_command import SHELL_TOOLS, shell_command_label, tool_script_command_label
from ccp_studio_telemetry import empty_observation
from ccp_tool_labels import tool_display_kind, tool_display_label
from ccp_usage import METADATA_LIMIT, NativeUsageReader, UsageSourceError, metadata_record, resolved_native_path, safe_usage_error

# Examine only the native envelope at a record boundary. A turn marker in a
# prompt or tool output is JSON-escaped and cannot select a source turn.
ENVELOPE = rb'\{\s*"timestamp"\s*:\s*"([^"\r\n]{1,64})"\s*,\s*(?:"ordinal"\s*:\s*\d{1,20}\s*,\s*)?"type"\s*:\s*'
TURN_MARKER = re.compile(rb'(?m)^[ \t]*' + ENVELOPE +
                         rb'(?:"turn_context"|"event_msg"\s*,\s*"payload"\s*:\s*\{\s*"type"\s*:\s*"task_started")')
RECORD = re.compile(rb'^[ \t]*' + ENVELOPE + rb'"([a-z_]+)"\s*,\s*"payload"\s*:\s*\{\s*')
PAYLOAD_TYPE = re.compile(rb'"type"\s*:\s*"([a-z_]+)"')
PREFIX_STRING = re.compile(rb'"(call_id|name|turn_id)"\s*:\s*"([A-Za-z0-9._:-]{1,160})"')
POLL_BYTES = 8 * 1024 * 1024
BLOCK_BYTES = 256 * 1024


# value: Original observation on the plugin monotonic clock.
# now: Current time on that same clock.
def age_ms(value, now):
    return max(0, round((now - value) * 1000))


class SessionTelemetry:
    # thread_id: Explicit UUID of the one native Codex thread selected for this debug view.
    # Raises ValueError for an invalid or noncanonical selection.
    def __init__(self, thread_id):
        if not isinstance(thread_id, str) or str(uuid.UUID(thread_id)) != thread_id:
            raise ValueError("Select a canonical Codex thread UUID")
        self.thread_id = thread_id
        self.cwd = str(Path.cwd())
        self.usage = NativeUsageReader()
        self.titles = NativeChatTitleReader()
        self.file_identity = None
        self.search_end = None
        self.context_fallback = None
        self.header_end = 0
        self.offset = None
        self.windows = (None, None, None)
        self.tools = {}
        self.tools_complete = True
        self.phase = "unavailable"
        self.activity_at = None
        self.turn_started_at = None
        self.turn_finished_at = None

    # stream: Verified regular journal opened read-only.
    # size: Length observed for this poll; subsequent appends are handled on the next call.
    # Returns the latest native turn marker or None while the bounded search continues.
    def _turn_offset(self, stream, size):
        if self.search_end is None:
            self.search_end = size
        budget = POLL_BYTES
        while self.search_end > self.header_end and budget:
            count = min(BLOCK_BYTES, self.search_end - self.header_end, budget)
            start = self.search_end - count
            stream.seek(max(self.header_end, start - 1))
            block = stream.read(count + 513)
            # A bit of overlap lets us recognize an envelope split across two blocks.
            origin = max(self.header_end, start - 1)
            marker = None
            for match in TURN_MARKER.finditer(block):
                position = origin + match.start()
                if start <= position < self.search_end:
                    if match[0].endswith(b'"task_started"'):
                        marker = position
                    elif self.context_fallback is None or position > self.context_fallback:
                        self.context_fallback = position
            if marker is not None:
                return marker
            self.search_end = start
            budget -= count
        return (self.context_fallback or self.header_end) if self.search_end == self.header_end else None

    # event: Allowlisted rate_limits from a token_count record belonging to the selected thread.
    # observed: Original event timestamp on the plugin monotonic clock.
    def _observe_limits(self, event, observed):
        limits = event.get("rate_limits")
        if not isinstance(limits, dict) or limits.get("limit_id") != "codex":
            return
        bucket = {}
        for slot in ("primary", "secondary"):
            window = limits.get(slot)
            if isinstance(window, dict):
                bucket[slot] = {"windowDurationMins": window.get("window_minutes"),
                                "usedPercent": window.get("used_percent"), "resetsAt": window.get("resets_at")}
        self.windows = read_allowance_windows(bucket, observed)

    # line: Complete bounded record, or the retained prefix of an oversized record.
    # oversized: Excludes arguments or metadata when a full record is unavailable.
    # Raises UsageSourceError for an invalid native metadata record.
    def _consume(self, line, oversized):
        prefix = line[:1024]
        envelope = RECORD.match(prefix)
        if not envelope:
            return
        kind = envelope[2]
        subtype = PAYLOAD_TYPE.match(prefix, envelope.end())
        tag = subtype[1] if subtype else b""
        stamp = {"timestamp": envelope[1].decode("ascii")}
        if kind == b"turn_context" or (kind == b"event_msg" and tag in (b"task_started", b"token_count")):
            data = metadata_record(line, oversized)
            turn = data["payload"].get("turn_id", self.usage.native_turn)
            if not isinstance(turn, str) or not turn or len(turn) > 128 or not turn.isascii():
                return
            if tag == b"token_count" and turn != self.usage.native_turn:
                return
            if turn != self.usage.native_turn:
                self.tools.clear()
                self.tools_complete = True
                self.activity_at = self.usage.observed_at(stamp)
                self.phase = "working"
                self.turn_started_at = self.activity_at if tag == b"task_started" else None
                self.turn_finished_at = None
            self.usage.consume(data, self.thread_id, self.cwd, turn)
            if tag == b"token_count":
                self._observe_limits(json.loads(line)["payload"], self.usage.observed_at(stamp))
            return
        if not self.usage.native_turn:
            return
        if kind == b"event_msg" and tag in (b"task_complete", b"turn_aborted"):
            fields = dict(PREFIX_STRING.findall(prefix[envelope.end():].split(b'"last_agent_message"', 1)[0]))
            turn = fields.get(b"turn_id", b"").decode("ascii")
            if turn == self.usage.native_turn:
                self.tools.clear()
                self.tools_complete = True
                self.phase = "ready" if tag == b"task_complete" else "interrupted"
                self.activity_at = self.usage.observed_at(stamp)
                self.turn_finished_at = self.activity_at
            return
        if kind != b"response_item" or tag not in (
                b"function_call", b"custom_tool_call", b"function_call_output", b"custom_tool_call_output"):
            return
        # Native records can put call_id after arguments, output or encrypted_content.
        # Only identified tool records are decoded; ordinary messages are skipped above.
        if oversized:
            # An oversized result can still end a known call when its ID is leading metadata.
            # Never infer an identity from partial arguments, an output body or ciphertext.
            leading = prefix[envelope.end():]
            for key in (b'"arguments"', b'"input"', b'"output"', b'"encrypted_content"'):
                leading = leading.split(key, 1)[0]
            call_id = dict(PREFIX_STRING.findall(leading)).get(b"call_id", b"").decode("ascii")
            if not tag.endswith(b"_output") or not call_id:
                self.tools_complete = False
                return
        else:
            payload = json.loads(line)["payload"]
            call_id = payload.get("call_id")
            if not isinstance(call_id, str) or not re.fullmatch(r"[A-Za-z0-9._:-]{1,160}", call_id):
                self.tools_complete = False
                return
        if tag.endswith(b"_output"):
            if self.tools.pop(call_id, None) is None:
                return
        else:
            name = payload.get("name")
            if not isinstance(name, str) or not re.fullmatch(r"[A-Za-z0-9_.:-]{1,160}", name):
                self.tools_complete = False
                return
            namespace = payload.get("namespace")
            if namespace:
                if not isinstance(namespace, str) or not re.fullmatch(r"[A-Za-z0-9_.:-]{1,80}", namespace):
                    self.tools_complete = False
                    return
                qualifier = namespace.rstrip(".") + "."
                if not name.startswith(qualifier):
                    name = qualifier + name
            elif tag == b"custom_tool_call" and name == "exec":
                # Codex Desktop also records its native tool-script runner without a namespace.
                name = "functions.exec"
            if len(self.tools) >= MAX_ACTIVE_TOOLS:
                self.tools_complete = False
                return
            command = build_action = None
            if tag == b"function_call" and name in SHELL_TOOLS:
                command = shell_command_label(name, payload.get("arguments"))
                if command == "device.ps1 build":
                    build_action = shell_command_label(name, payload.get("arguments"), show_cody_build_line=True)
            elif tag == b"custom_tool_call" and name == "functions.exec":
                script = payload.get("input")
                command = tool_script_command_label(script)
                if command == "device.ps1 build":
                    build_action = tool_script_command_label(script, show_cody_build_line=True)
            label = command or tool_display_label(name)
            kind = tool_kind("exec_command" if command else name)
            self.tools[call_id] = (label, TOOL_PHASES[kind].value, build_action or label,
                                   tool_display_kind(name, command=TOOL_PHASES[kind].value == "running"))
        self.phase = next(reversed(self.tools.values()))[1] if self.tools else "working"
        self.activity_at = self.usage.observed_at(stamp)

    # No parameters. Advances a bounded read-only cursor, keeping the last complete record.
    # Raises OSError, sqlite3.Error or UsageSourceError when ownership or native input is invalid.
    def _update(self):
        if self.usage.path is None:
            self.usage.locate(self.thread_id, self.cwd, "")
        path = self.usage.path
        if resolved_native_path(path) != path:
            raise UsageSourceError("Native session journal changed path")
        expected = path.stat()
        with path.open("rb") as stream:
            stat = os.fstat(stream.fileno())
            ident = (stat.st_dev, stat.st_ino)
            if ident != (expected.st_dev, expected.st_ino):
                raise UsageSourceError("Native session journal changed during open")
            if self.file_identity != ident or stat.st_size < (self.offset or self.search_end or 0):
                self.__init__(self.thread_id)
                self.usage.path = path
                self.file_identity = ident
                header = stream.readline(METADATA_LIMIT + 1)
                data = metadata_record(header, len(header) > METADATA_LIMIT)
                if not data or data["type"] != "session_meta":
                    raise UsageSourceError("Native session journal has no verified header")
                self.usage.consume(data, self.thread_id, self.cwd, "")
                self.header_end = stream.tell()
            if self.offset is None:
                self.offset = self._turn_offset(stream, stat.st_size)
                if self.offset is None:
                    return False
            stream.seek(self.offset)
            boundary = self.offset + POLL_BYTES
            while self.offset < stat.st_size and self.offset < boundary:
                line = stream.readline(METADATA_LIMIT + 1)
                tail = line
                while tail and not tail.endswith(b"\n"):
                    tail = stream.readline(BLOCK_BYTES)
                if not tail:
                    return False
                self._consume(line, len(line) > METADATA_LIMIT)
                self.offset = stream.tell()
            return self.offset >= stat.st_size

    # No parameters. Returns only observations attributable to this selected local session.
    # Filesystem or metadata errors produce an unavailable sample with a content-free diagnostic.
    def read(self):
        result = empty_observation("session")
        try:
            if not self._update():
                return result
            now = time.monotonic()
            result.update(available=True, chat_id=hashlib.sha256(self.thread_id.encode("ascii")).hexdigest())
            title = self.titles.poll(self.thread_id, self.cwd)
            if title.state == TitleState.CURRENT:
                result["chat_title"] = title.title
            if self.usage.native_turn:
                result["turn_id"] = hashlib.sha256(self.usage.native_turn.encode("ascii")).hexdigest()
            if self.usage.sample:
                values, observed = self.usage.sample
                result["usage_age_ms"] = age_ms(observed, now)
                if now - observed < ACTIVITY_LEASE_SECONDS:
                    result.update(context_used=values.get("used"), context_capacity=values.get("capacity"),
                                  cumulative_tokens=values.get("cumulative"))
            if self.usage.context and now - self.usage.context[2] < ACTIVITY_LEASE_SECONDS:
                result["model"] = self.usage.context[0]
            if self.activity_at is not None:
                result["activity_age_ms"] = age_ms(self.activity_at, now)
                if now - self.activity_at < ACTIVITY_LEASE_SECONDS:
                    active = list(reversed(self.tools.values()))
                    result.update(phase=self.phase)
                    if self.tools_complete:
                        result.update(active_tools=[item[0] for item in active],
                                      active_tool_kinds=[item[3] for item in active],
                                      action=active[0][2] if active else "")
                    end = self.turn_finished_at if self.turn_finished_at is not None else now
                    if self.turn_started_at is not None and end >= self.turn_started_at:
                        result["turn_elapsed_ms"] = age_ms(self.turn_started_at, end)
            weekly, short, minutes = self.windows
            for name, window in (("weekly", weekly), ("short", short)):
                if window:
                    result[name + "_age_ms"] = age_ms(window.observed_at, now)
                    if now - window.observed_at < FRESH_SECONDS:
                        result[name + "_remaining_bps"] = window.remaining_bps
                        result[name + "_reset_epoch"] = window.reset_unix_seconds
                        if name == "short":
                            result["short_minutes"] = minutes
            return result
        except (OSError, ValueError, KeyError, TypeError, sqlite3.Error) as error:
            self.__init__(self.thread_id)
            unavailable = empty_observation("session")
            unavailable["reason"] = safe_usage_error(error)
            return unavailable
