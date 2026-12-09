# VBWR B
#
# Project: ESP32 Luna Shell
# Repository: https://github.com/umbertotechnopreneur/esp32-luna-shell
# Creator: Umberto Giacobbi | https://umbertogiacobbi.biz
#
# VibeWare: Human intent, AI execution, and plenty of tokens
# Manifesto: https://umbertogiacobbi.biz/vibeware/manifesto
#
# Modified with AI: OpenAI Codex; added VibeWare branding on 2026-10-10.
# Human guidance: Umberto Giacobbi; requested VibeWare branding.
#
# Copyright (c) 2026 Umberto Giacobbi
#
# VBWR E

"""Track native observations by chat; follow the latest user prompt for legacy displays."""

from __future__ import annotations

from dataclasses import dataclass, field, replace
from enum import Enum
import hashlib
import sqlite3
import sys
import threading
import time
from typing import Any
from ccp_codex_hooks import CodexHook, ReplyPreview, ToolKind, decode_hook, require_id
from ccp_state_registry import HISTORICAL_EVENTS, RegistryRejection, StateRegistry
from ccp_repository import checkout_leaf
from ccp_pricing import PriceCache, PriceProjection
from ccp_usage import NativeUsageReader, safe_usage_error
from ccp_project_color import ProjectColorSampler
from ccp_chat_title import ChatTitleObservation, NativeChatTitleReader, TITLE_LEASE_SECONDS, TITLE_MAX_BYTES, TitleState
from ccp_tool_labels import MAX_TOOL_LABEL_LENGTH, tool_display_label


class Phase(str, Enum):
    NONE = "none"
    ACTIVE = "active"
    WORKING = "working"
    EDITING = "editing"
    RUNNING = "running"
    READY = "ready"
    PAUSED = "paused"
    INTERRUPTED = "interrupted"
    ENDED = "ended"
    UNAVAILABLE = "unavailable"


class Compaction(str, Enum):
    NONE = "none"
    ACTIVE = "active"
    REFRESHED = "refreshed"
    ORPHANED = "orphaned"
    INTERRUPTED = "interrupted"
    STALE = "stale"


MAX_SESSIONS = 64
MAX_ACTIVE_TOOLS = 64
MAX_TERMINAL_TOOL_CALLS = 128
ACTIVITY_LEASE_SECONDS = 120.0
MAX_DESCRIPTION_LENGTH = MAX_TOOL_LABEL_LENGTH
TOOL_PHASES = {
    ToolKind.EDIT: Phase.EDITING,
    ToolKind.COMMAND: Phase.RUNNING,
    ToolKind.OTHER: Phase.WORKING,
}


# seconds: Nonnegative duration or age measured only within the PC monotonic clock domain.
# Returns an explicit unavailable token when the protocol's uint32 millisecond range cannot represent it.
def wire_milliseconds(seconds: float) -> str:
    milliseconds = int(seconds * 1000)
    if not 0 <= milliseconds <= 0xffffffff:
        print("CCP technical duration unavailable: outside uint32 milliseconds", file=sys.stderr, flush=True)
        return "-"
    return str(milliseconds)


# cwd: Validated hook working directory, used only as a display label.
def project_label(cwd: str) -> str:
    # This bounded ASCII projection is not an identity or a chat title. The full
    # session digest distinguishes chats even when their display labels match.
    leaf = checkout_leaf(cwd)
    if not leaf:
        print("CCP activity: workspace root uses the Codex display label", file=sys.stderr)
        return "Codex"
    if len(leaf) > 64 or any(not 32 <= ord(character) <= 126 for character in leaf):
        print("CCP activity: workspace label unavailable outside 1-64 printable ASCII characters", file=sys.stderr)
        return "UNAVAILABLE"
    return leaf


@dataclass(frozen=True)
class ToolCallObservation:
    tool_use_id: str
    tool_name: str
    started_ns: int
    finished_ns: int | None = None
    display_label: str = ""


@dataclass
class Session:
    session_id: str
    cwd: str
    project: str
    branch: str = ""
    phase: Phase = Phase.ACTIVE
    turn_id: str = ""
    last_event_ns: int = 0
    observed_at: float = 0.0
    tools: dict[str, Phase] = field(default_factory=dict)
    tool_labels: dict[str, str] = field(default_factory=dict)
    tool_calls: dict[str, ToolCallObservation] = field(default_factory=dict)
    start_source: str = ""
    stop_hook_active: bool | None = None
    interrupted: bool = False
    description: str = ""
    description_observed_at: float = 0.0
    model: str = ""
    model_observed_at: float = 0.0
    turn_started_at: float = 0.0
    turn_ended_at: float = 0.0
    compaction: Compaction = Compaction.NONE
    compact_sequence: int = 0
    compact_observed_at: float = 0.0
    compact_trigger: str = ""
    compact_last_event: str = ""
    transcript_path: str = ""
    reply_notice_turn: str = ""
    prompt_excerpt: str = field(default="", repr=False)
    prompt_truncated: bool = False
    approval_notice_devices: set[str] = field(default_factory=set)
    chat_title: ChatTitleObservation = field(default_factory=ChatTitleObservation)


@dataclass(frozen=True)
class HookObservation:
    event: str
    session_id: str
    turn_id: str
    project: str
    followed: bool
    phase: Phase
    reply_ready: bool
    title: str = ""
    resumed_after_stop: bool = False
    state_only: bool = False
    question_request_id: str = ""
    reply_preview: ReplyPreview | None = field(default=None, repr=False)


# title: Original canonical native metadata, including its exact observation timestamp.
# now: Current monotonic source clock, never a hook or presentation timestamp.
# maximum_bytes: The receiving notice's complete ASCII field limit, without truncation.
# Returns the complete current title or explicit absence; it never renews an old observation.
def displayable_notice_title(title: ChatTitleObservation, now: float, maximum_bytes: int) -> str:
    if title.state != TitleState.CURRENT or title.observed_at is None:
        return ""

    age = now - title.observed_at
    source_is_current = 0 <= age < TITLE_LEASE_SECONDS
    title_fits = 1 <= len(title.title) <= maximum_bytes
    if not source_is_current or not title_fits:
        return ""

    return title.title


class ActivityStore:
    """Own accepted hook lifecycle state and serialize its native metadata reads.

    The lifecycle lock protects session identity and selection. The source lock
    serializes metadata IO, which must never run while holding the lifecycle lock.
    """

    # self: New broker waits for a genuine prompt before following a chat.
    # pricing: Optional memory-only catalog owner; absence leaves the qualitative band Unknown.
    # state_registry: Optional production registry owned by the exclusive broker.
    def __init__(self, pricing: PriceCache | None = None, state_registry: StateRegistry | None = None) -> None:
        self._lock = threading.Lock()
        self._pricing = pricing
        self.state_registry = state_registry if state_registry is not None else StateRegistry()
        self._registry_persistence_reported = False
        self._sessions: dict[str, Session] = {}
        self._finished_tools: dict[tuple[str, str], None] = {}
        self._followed_session_id = ""
        self._last_prompt_ns = 0
        self._revision = 0
        self._usage = NativeUsageReader()
        self._titles = NativeChatTitleReader()
        self._project_colors = ProjectColorSampler(self._titles.home)
        self._title_signature = ("", "", TitleState.UNAVAILABLE)
        self._usage_lock = threading.Lock()
        self._usage_error = ""

    # session: Session whose current turn is being replaced or whose slot is being retired.
    # Caller holds _lock so the global terminal index and session history change together.
    def _discard_tool_history(self, session: Session) -> None:
        for tool_id in session.tool_calls:
            self._finished_tools.pop((session.session_id, tool_id), None)
        session.tool_calls.clear()

    # session: Session containing the matched invocation.
    # started: Previously admitted invocation, with its original start evidence.
    # emitted_ns: Source time of the accepted matching PostToolUse event.
    # Caller holds _lock. Returns whether the completed invocation was still displayed as active.
    def _retire_tool(self, session: Session, started: ToolCallObservation, emitted_ns: int) -> bool:
        tool_id = started.tool_use_id
        session.tool_calls[tool_id] = replace(started, finished_ns=emitted_ns)
        self._finished_tools[(session.session_id, tool_id)] = None
        if len(self._finished_tools) > MAX_TERMINAL_TOOL_CALLS:
            old_session, old_tool = next(iter(self._finished_tools))
            del self._finished_tools[(old_session, old_tool)]
            del self._sessions[old_session].tool_calls[old_tool]
        session.tool_labels.pop(tool_id, None)
        return session.tools.pop(tool_id, None) is not None

    # error: Original bounded producer rejection. Caller holds the activity lock.
    def _trace_registry_rejection(self, error: RegistryRejection) -> None:
        if error.code == "persistence":
            if self._registry_persistence_reported:
                return
            self._registry_persistence_reported = True
        print(f"Cody state registry rejected observation: {error.code}: {error}", file=sys.stderr, flush=True)

    # session_id: Exact chat whose native title the existing source returned.
    # title: Canonical title read with its original evidence time.
    def _observe_registry_title(self, session_id: str, title: ChatTitleObservation) -> None:
        if title.state is TitleState.CURRENT and title.observed_at is not None:
            try:
                self.state_registry.observe_title(session_id, title.title, title.observed_at)
            except RegistryRejection as error:
                self._trace_registry_rejection(error)

    # native: Exact event that could not advance the legacy followed-chat view.
    # session: Optional legacy chat metadata. The original turn may survive only in the registry.
    def _observe_historical(self, native: CodexHook, session: Session | None) -> HookObservation | None:
        if native.event not in HISTORICAL_EVENTS:
            return None
        try:
            changed = self.state_registry.observe(native)
        except RegistryRejection as error:
            if error.code == "persistence":
                self._trace_registry_rejection(error)
                raise
            return None
        if not changed:
            return None
        return HookObservation(
            native.event.value, native.session_id, native.turn_id,
            session.project if session else "", False, Phase.NONE, False, state_only=True,
            question_request_id=native.question_request_id,
        )

    # self: Canonical owner of bounded native hook identities and accepted lifecycle state.
    # event: Allowlisted metadata from one genuine Codex hook invocation.
    # Raises ValueError for malformed, stale or contradictory event metadata.
    def observe(self, event: dict[str, Any]) -> HookObservation:
        native = decode_hook(event, time.monotonic_ns())
        name = native.event.value
        session_id = native.session_id
        cwd = native.cwd
        branch = native.branch
        emitted_ns = native.emitted_ns
        turn_id = native.turn_id
        model = native.model
        locator = native.transcript_path
        trigger = native.compaction_trigger
        with self._lock:
            if name == "UserPromptSubmit" and emitted_ns == self._last_prompt_ns:
                raise ValueError("Duplicate or ambiguous prompt timestamp rejected")
            session = self._sessions.get(session_id)
            if session is None:
                # Only documented lifecycle boundaries may introduce a chat.
                if name not in {"SessionStart", "UserPromptSubmit"}:
                    historical = self._observe_historical(native, None)
                    if historical is not None:
                        return historical
                    raise ValueError("Chat has not been observed at SessionStart or UserPromptSubmit")
                if len(self._sessions) >= MAX_SESSIONS:
                    pinned = self.state_registry.pinned_activity_sessions()
                    candidates = (item for item in self._sessions.values()
                                  if item.phase in {Phase.READY, Phase.ENDED}
                                  and item.session_id != self._followed_session_id and item.session_id not in pinned
                                  and not any(call.finished_ns is None for call in item.tool_calls.values()))
                    oldest = min(candidates, key=lambda item: (item.last_event_ns, item.session_id), default=None)
                    if oldest is None:
                        raise ValueError("CCP chat registry is full; close unused Codex chats")
                    self._discard_tool_history(self._sessions.pop(oldest.session_id))
                session = Session(session_id, cwd, project_label(cwd))
                self._sessions[session_id] = session
            if emitted_ns <= session.last_event_ns:
                historical = self._observe_historical(native, session)
                if historical is not None:
                    # A parallel tool can finish before another hook and arrive after it.
                    # Retire only that accepted call without refreshing the chat or changing focus.
                    if name == "PostToolUse" and turn_id == session.turn_id:
                        started = session.tool_calls.get(native.tool_use_id)
                        if (started is not None and started.finished_ns is None and started.started_ns < emitted_ns
                                and (not native.tool_name or native.tool_name == started.tool_name)):
                            was_active = self._retire_tool(session, started, emitted_ns)
                            if was_active and session.phase in TOOL_PHASES.values():
                                session.phase = next(reversed(session.tools.values()), Phase.WORKING)
                            self._revision += 1
                    return historical
                raise ValueError("Late or duplicate hook event rejected")
            resumed_after_stop = session.phase is Phase.READY and name in {
                "UserPromptSubmit", "PreToolUse", "PermissionRequest",
            }
            if name == "UserPromptSubmit":
                session.prompt_excerpt = native.preview_text
                session.prompt_truncated = native.preview_truncated
                new_turn = turn_id != session.turn_id
                if new_turn:
                    session.turn_started_at = emitted_ns / 1_000_000_000
                    session.turn_ended_at = 0.0
                    session.tools.clear()
                    session.tool_labels.clear()
                    self._discard_tool_history(session)
                    session.stop_hook_active = None
                    session.model = ""
                    session.model_observed_at = 0.0
                    session.compaction = Compaction.NONE
                    session.compact_sequence = 0
                    session.compact_observed_at = 0.0
                    session.compact_trigger = ""
                    session.compact_last_event = ""
                    session.reply_notice_turn = ""
                    session.approval_notice_devices.clear()
                session.turn_id = turn_id
                session.interrupted = False
                session.description = ""
                session.description_observed_at = 0.0
                session.phase = next(reversed(session.tools.values()), Phase.WORKING)
                # Only a user's prompt changes the followed chat. Completion,
                # tools and resume events from background chats cannot steal it.
                # Delayed delivery of an older prompt cannot reverse a switch.
                if emitted_ns > self._last_prompt_ns:
                    self._followed_session_id = session_id
                    self._last_prompt_ns = emitted_ns
            elif name == "SessionStart":
                session.start_source = native.session_source
                # Resume/compaction does not erase an in-progress or completed turn.
                if session.phase == Phase.ENDED:
                    session.phase = Phase.ACTIVE
                    session.turn_id = ""
                    session.tools.clear()
                    session.tool_labels.clear()
                    self._discard_tool_history(session)
                    session.stop_hook_active = None
                    session.model = ""
                    session.model_observed_at = 0.0
                    session.turn_started_at = 0.0
                    session.turn_ended_at = 0.0
                    session.compaction = Compaction.NONE
                    session.compact_sequence = 0
                    session.compact_observed_at = 0.0
                    session.compact_trigger = ""
                    session.compact_last_event = ""
            elif name == "SessionEnd":
                session.prompt_excerpt = ""
                session.prompt_truncated = False
                session.phase = Phase.ENDED
                session.tools.clear()
                session.tool_labels.clear()
                session.description = ""
                if session.turn_started_at and not session.turn_ended_at:
                    session.turn_ended_at = emitted_ns / 1_000_000_000
                if session.compaction == Compaction.ACTIVE:
                    session.compaction = Compaction.INTERRUPTED
                    session.compact_observed_at = emitted_ns / 1_000_000_000
            else:
                if turn_id != session.turn_id or session.phase == Phase.ENDED:
                    historical = self._observe_historical(native, session)
                    if historical is not None:
                        return historical
                    # Hashes diagnose real hook correlation without persisting chat contents or IDs.
                    expected = hashlib.sha256(session.turn_id.encode("ascii")).hexdigest()[:12]
                    actual = hashlib.sha256(turn_id.encode("ascii")).hexdigest()[:12]
                    print(f"CCP activity rejected {name}: expected_turn={expected} observed_turn={actual}",
                          file=sys.stderr, flush=True)
                    raise ValueError("Hook turn does not match the current chat turn")
                if session.interrupted and name not in {"PostToolUse", "Interrupt"}:
                    raise ValueError("Interrupted turn cannot resume without a new prompt")
                if name == "PreToolUse":
                    tool_id = native.tool_use_id
                    if tool_id in session.tool_calls:
                        raise ValueError("Duplicate tool identity for the current turn")
                    if len(session.tools) >= MAX_ACTIVE_TOOLS:
                        raise ValueError("CCP concurrent tools capacity exceeded")
                    phase = TOOL_PHASES[native.tool_kind]
                    label = native.command_label or tool_display_label(native.tool_name)
                    session.tools[tool_id] = phase
                    session.tool_labels[tool_id] = label
                    session.tool_calls[tool_id] = ToolCallObservation(tool_id, native.tool_name, emitted_ns,
                                                                  display_label=label)
                    session.phase = phase
                elif name == "PostToolUse":
                    tool_id = native.tool_use_id
                    started = session.tool_calls.get(tool_id)
                    if started is None or started.finished_ns:
                        historical = self._observe_historical(native, session)
                        if historical is not None:
                            return historical
                        raise ValueError("Tool completion has no matching start")
                    if native.tool_name and native.tool_name != started.tool_name:
                        raise ValueError("Tool completion name conflicts with its observed start")
                    # PostToolUse observes completion even if the invocation failed.
                    was_active = self._retire_tool(session, started, emitted_ns)
                    # A late command completion cannot undo Stop/Interrupt.
                    if was_active and session.phase != Phase.READY and not session.interrupted:
                        session.phase = next(reversed(session.tools.values()), Phase.WORKING)
                elif name == "PermissionRequest" or name == "Interrupt":
                    session.phase = Phase.INTERRUPTED if name == "Interrupt" else Phase.PAUSED
                    session.interrupted = name == "Interrupt"
                    session.description = ""
                    if name == "Interrupt":
                        session.prompt_excerpt = ""
                        session.prompt_truncated = False
                        session.tools.clear()
                        session.tool_labels.clear()
                        session.turn_ended_at = emitted_ns / 1_000_000_000
                        if session.compaction == Compaction.ACTIVE:
                            session.compaction = Compaction.INTERRUPTED
                            session.compact_observed_at = emitted_ns / 1_000_000_000
                elif name == "Stop":
                    session.stop_hook_active = native.stop_hook_active
                    session.phase = Phase.READY
                    session.description = ""
                    session.tools.clear()
                    session.tool_labels.clear()
                    session.turn_ended_at = emitted_ns / 1_000_000_000
                    if session.compaction == Compaction.ACTIVE:
                        session.compaction = Compaction.ORPHANED
                        session.compact_observed_at = emitted_ns / 1_000_000_000
                        print("CCP compaction updates lost: turn stopped without PostCompact", file=sys.stderr, flush=True)
                elif name == "PreCompact":
                    if session.phase == Phase.READY:
                        raise ValueError("Completed turn cannot start compaction without a new prompt")
                    if session.compaction == Compaction.ACTIVE:
                        raise ValueError("Duplicate compaction start rejected for the current turn")
                    session.compact_sequence += 1
                    session.compaction = Compaction.ACTIVE
                    session.compact_trigger = trigger
                    session.compact_last_event = name
                    session.compact_observed_at = emitted_ns / 1_000_000_000
                elif name == "PostCompact":
                    if session.compact_last_event == name:
                        raise ValueError("Duplicate compaction completion rejected for the current turn")
                    if session.compaction != Compaction.ACTIVE:
                        session.compact_sequence += 1
                        session.compaction = Compaction.ORPHANED
                        print("CCP compaction completion unavailable: no matching observed start", file=sys.stderr, flush=True)
                    elif trigger != session.compact_trigger:
                        raise ValueError("Compaction completion trigger does not match its observed start")
                    else:
                        session.compaction = Compaction.REFRESHED
                    session.compact_last_event = name
                    session.compact_observed_at = emitted_ns / 1_000_000_000
                    # The final hook confirms compaction only; it supplies no refreshed usage counters.
            if resumed_after_stop:
                # A correlated work event supersedes the provisional stop time.
                # A late PostToolUse can retire a call but does not resume work.
                session.turn_ended_at = 0.0
                session.reply_notice_turn = ""
            if model and (name == "UserPromptSubmit" or turn_id == session.turn_id and turn_id):
                session.model = model
                session.model_observed_at = emitted_ns / 1_000_000_000
            if session.cwd != cwd:
                session.project = project_label(cwd)
                session.cwd = cwd
            session.last_event_ns = emitted_ns
            if locator:
                session.transcript_path = locator
            session.branch = branch
            session.observed_at = emitted_ns / 1_000_000_000
            self._revision += 1
            try:
                self.state_registry.observe(native)
            except RegistryRejection as error:
                # The retained vNext generation stays coherent. The existing
                # followed-chat projection keeps its separately admitted event.
                self._trace_registry_rejection(error)
                if error.code == "persistence":
                    raise
            # The notice decision is tied to the accepted native turn, not a
            # later followed-chat snapshot or inferred response text.
            reply_ready = name == "Stop" and session.reply_notice_turn != session.turn_id
            if reply_ready:
                session.reply_notice_turn = session.turn_id
            if name in {"UserPromptSubmit", "PermissionRequest", "Stop", "PreCompact", "PostCompact", "Interrupt", "SessionEnd"}:
                # Trace only genuine accepted lifecycle boundaries. Tool hooks
                # remain quiet; opaque digests keep native IDs and chat text local.
                chat_digest = hashlib.sha256(session_id.encode("ascii")).hexdigest()[:12]
                turn_digest = hashlib.sha256(session.turn_id.encode("ascii")).hexdigest()[:12]
                print(f"CCP lifecycle accepted: event={name} chat={chat_digest} turn={turn_digest} "
                      f"phase={session.phase.value} compaction={session.compaction.value} "
                      f"compactseq={session.compact_sequence:016x}", file=sys.stderr, flush=True)
            # Event acceptance performs no source IO. The delivery owner may
            # refresh this exact completion through the title owner.
            notice_title = displayable_notice_title(session.chat_title, time.monotonic(), TITLE_MAX_BYTES)
            preview = None
            if reply_ready and (session.prompt_excerpt or native.preview_text):
                preview = ReplyPreview(session.prompt_excerpt, native.preview_text,
                                       session.prompt_truncated, native.preview_truncated)
            return HookObservation(name, session_id, session.turn_id, session.project,
                                   session_id == self._followed_session_id, session.phase,
                                   reply_ready, notice_title, resumed_after_stop,
                                   question_request_id=native.question_request_id, reply_preview=preview)

    # self: Lifecycle owner; the caller must hold _lock for this identity check.
    # observation: Immutable accepted native event and its exact originating turn.
    # session: Original session object retained across the source IO boundary.
    # Returns false when replacement, lifecycle or selection invalidates the notice.
    def _notice_origin_is_current(self, observation: HookObservation, session: Session) -> bool:
        current = self._sessions.get(observation.session_id)
        if current is not session:
            return False
        if current.turn_id != observation.turn_id:
            return False

        if observation.question_request_id:
            return True
        if observation.event == "UserPromptSubmit":
            return current.phase not in {Phase.READY, Phase.ENDED, Phase.INTERRUPTED}
        is_followed = current.session_id == self._followed_session_id
        if observation.event == "PermissionRequest":
            return current.phase == Phase.PAUSED and is_followed
        if observation.event == "Stop":
            return current.phase == Phase.READY
        return False

    # self: Canonical lifecycle owner; source reads retain their original timestamps and errors.
    # observation: Native prompt, approval, reply or correlated question result with its exact chat identity.
    # Returns refreshed immutable metadata or withdraws both eligibility flags after a race.
    # Source failures remain explicit in session.chat_title and are logged by the acquisition owner.
    def refresh_notice_title(self, observation: HookObservation) -> HookObservation:
        prompt = observation.event == "UserPromptSubmit"
        if prompt:
            self.project_colors()
        approval = (observation.event == "PermissionRequest" and observation.followed
                    and observation.phase == Phase.PAUSED)
        reply_ready = observation.event == "Stop" and observation.reply_ready
        if not prompt and not approval and not reply_ready and not observation.question_request_id:
            return observation

        withdrawn = replace(observation, followed=False, reply_ready=False, title="")
        with self._lock:
            session = self._sessions.get(observation.session_id)
            if session is None:
                return withdrawn
            cwd = session.cwd
            if not self._notice_origin_is_current(observation, session):
                return withdrawn

        # The exact native metadata owner performs IO without blocking hook acceptance.
        with self._usage_lock:
            source_title = (self._titles.poll(observation.session_id, cwd) if prompt
                            else self._titles.read_once(observation.session_id, cwd))

        with self._lock:
            if not self._notice_origin_is_current(observation, session):
                return withdrawn

            session.chat_title = source_title
            self._observe_registry_title(session.session_id, source_title)
            title = displayable_notice_title(source_title, time.monotonic(), TITLE_MAX_BYTES)
            return replace(observation, title=title)

    # self: Canonical lifecycle owner retaining per-device notice admission until the next turn.
    # observation: Exact genuine permission origin, still eligible for the followed chat.
    # candidates: Retained physical targets supplied by the authenticated delivery owner.
    # Returns only recipients not yet admitted in this originating native turn.
    def unnotified_approval_targets(self, observation: HookObservation, candidates: list[str]) -> list[str]:
        with self._lock:
            session = self._sessions.get(observation.session_id)
            if session is None or not self._notice_origin_is_current(observation, session):
                return []
            return [device for device in candidates if device not in session.approval_notice_devices]

    # self: Canonical lifecycle owner recording each successful informational delivery admission.
    # observation: Exact accepted permission origin after a target's notice was queued.
    # device_id: Explicit authenticated physical recipient whose admission succeeded.
    # Raises ValueError if the originating turn changed before delivery admission completed.
    def mark_approval_notice_sent(self, observation: HookObservation, device_id: str) -> None:
        with self._lock:
            session = self._sessions.get(observation.session_id)
            if session is None or session.turn_id != observation.turn_id:
                raise ValueError("Approval notice origin changed before delivery admission")
            # Admission survives dismissal, expiry and another target's failure.
            # Only a genuine new native turn resets this bounded recipient set.
            session.approval_notice_devices.add(device_id)

    # pc_id, recipient: Authenticated owner and exact device/key association of this read.
    # view, chat_id: Small directory or the activity for exactly one opened chat.
    # offset, anchor: Page index or stable inclusive/exclusive anchor selected by the device.
    def compact_chat_page(self, pc_id, recipient, view, chat_id, offset, anchor):
        from ccp_compact_chat import ChatObservation, observed_groups
        from ccp_state_registry import token

        directory = view == "chats"
        colors = self.project_colors() if directory else {}
        with self._lock:
            now = time.monotonic()
            chats = {}
            groups = None
            for session in self._sessions.values():
                identity = token("chat", (session.session_id,))
                if directory:
                    active = (bool(session.turn_id) and 0 <= now - session.observed_at <= ACTIVITY_LEASE_SECONDS
                              and session.phase in {Phase.WORKING, Phase.EDITING, Phase.RUNNING, Phase.PAUSED})
                    title = session.chat_title.title if session.chat_title.state == TitleState.CURRENT else ""
                    chats[identity] = ChatObservation(session.session_id, session.last_event_ns, active,
                                                      session.project, title)
                elif identity == chat_id:
                    groups = observed_groups(session)
                    break
            # Use the same activity -> registry lock order as native hook admission. Both views
            # describe this instant even if another prompt, stop or completion is arriving.
            return self.state_registry.compact_chat_page(pc_id, recipient, view, chat_id, offset,
                                                         anchor, colors, observed_chats=chats, observed_groups=groups)

    # No parameters: exposes identities and local context only, never chat contents.
    def list_sessions(self) -> list[dict[str, Any]]:
        with self._lock:
            return [{"session_id": item.session_id, "cwd": item.cwd,
                     "turn_id": item.turn_id,
                     "phase": self._effective_phase(item).value,
                     "followed": item.session_id == self._followed_session_id}
                    for item in self._sessions.values()]

    # self: Canonical hook owner, read without a title lookup or session list scan.
    def voice_destination(self) -> str:
        with self._lock:
            session = self._sessions.get(self._followed_session_id)
            return session.session_id if session and session.phase != Phase.ENDED else ""

    # self: Genuine native hook owner; companion status never performs another journal read.
    # Returns only bounded source identity, phase and original observation age.
    def source_observation(self) -> dict[str, Any]:
        with self._lock:
            session = self._sessions.get(self._followed_session_id)
            if session is None:
                return {"identity": None, "phase": Phase.NONE.value, "age_ms": None}
            age_ms = int((time.monotonic() - session.observed_at) * 1000)
            return {"identity": hashlib.sha256(session.session_id.encode("ascii")).hexdigest()[:32],
                    "phase": self._effective_phase(session).value,
                    "age_ms": age_ms if 0 <= age_ms <= 0xffffffff else None}

    # session_id: Hook-observed chat identity, independent of the displayed chat.
    # turn_id: Exact current hook turn identity, rejecting delayed or misattributed reports.
    # description: Agent-authored actual purpose in bounded printable English ASCII, without commands or logs.
    # Raises ValueError for stale identities, inactive work or unsupported description bytes.
    def report_progress(self, session_id: Any, turn_id: Any, description: Any) -> dict[str, str]:
        session_id = require_id(session_id, "session_id")
        turn_id = require_id(turn_id, "turn_id")
        if (not isinstance(description, str) or not 1 <= len(description) <= MAX_DESCRIPTION_LENGTH
                or description != description.strip()
                or any(not 32 <= ord(character) <= 126 for character in description)):
            raise ValueError("Progress description must contain 1-192 printable ASCII characters")
        with self._lock:
            session = self._sessions.get(session_id)
            if (session is None or session.turn_id != turn_id
                    or self._effective_phase(session) not in {Phase.WORKING, Phase.EDITING, Phase.RUNNING}):
                raise ValueError("Progress requires the chat's current active hook turn")
            session.description = description
            session.description_observed_at = time.monotonic()
            self._revision += 1
            return {"status": "reported", "description": description}

    # session: Last genuine hook state, whose active lease must not outlive observation.
    def _effective_phase(self, session: Session) -> Phase:
        if (session.phase in {Phase.WORKING, Phase.EDITING, Phase.RUNNING}
                and time.monotonic() - session.observed_at > ACTIVITY_LEASE_SECONDS):
            return Phase.UNAVAILABLE
        return session.phase

    # revision: Hex generation of the detached activity sample used for this screen.
    # Returns native tool identity, display text and phase together at one generation.
    # None means no current tool roster was observed.
    def studio_active_tools(self, revision: str) -> list[tuple[str, str, Phase]] | None:
        with self._lock:
            session = self._sessions.get(self._followed_session_id)
            if (revision != f"{self._revision:016x}" or not session or not session.turn_id or
                    self._effective_phase(session) in (Phase.NONE, Phase.UNAVAILABLE)):
                return None
            return [(session.tool_calls[tool].tool_name, session.tool_labels[tool], session.tools[tool])
                    for tool in reversed(session.tools)]

    # Returns cached, configured colors for the exact hook-owned sessions.
    def project_colors(self) -> dict[str, int]:
        with self._lock:
            paths = {identity: session.cwd for identity, session in self._sessions.items()
                     if session.phase != Phase.ENDED}
        return self._project_colors.cached(paths)

    # No parameters: paired devices mirror this PC's latest user-prompt context.
    def snapshot(self) -> dict[str, str]:
        return self.snapshot_bundle()[0]

    # self: Canonical hook owner; title and usage acquisition share its existing bounded source IO lock.
    # No other parameters: obtains coherent activity and technical projections for one authenticated FIND reply.
    def snapshot_bundle(self) -> tuple[dict[str, str], dict[str, str]]:
        # File IO has its own owner lock and never holds the activity/hook lock.
        with self._lock:
            followed = self._sessions.get(self._followed_session_id)
            source = ((followed.session_id, followed.turn_id, followed.transcript_path)
                      if followed and followed.turn_id and followed.phase != Phase.ENDED else None)
            cwd = followed.cwd if followed else ""
        usage, context = None, None
        title = ChatTitleObservation()
        if source is not None:
            with self._usage_lock:
                title = self._titles.poll(source[0], cwd)
                try:
                    usage, context = self._usage.poll(source[0], cwd, source[1], source[2])
                    self._usage_error = ""
                except (OSError, ValueError, KeyError, TypeError, sqlite3.Error) as error:
                    # Do not echo native file paths, JSON lines or chat content.
                    cause = safe_usage_error(error)
                    if cause != self._usage_error:
                        print(f"CCP native usage unavailable: {cause}", file=sys.stderr, flush=True)
                        self._usage_error = cause
        with self._lock:
            session = self._sessions.get(self._followed_session_id)
            if (session is None or source != (session.session_id, session.turn_id, session.transcript_path)
                    or session.phase == Phase.ENDED):
                usage, context = None, None
                title = ChatTitleObservation()
            now = time.monotonic()
            phase = self._effective_phase(session) if session else Phase.NONE
            description = ""
            if session and session.tools and phase in {Phase.WORKING, Phase.EDITING, Phase.RUNNING}:
                # The newest still-active invocation owns both the phase and label.
                # The hook admits a fixed label or the complete public Cody build form.
                description = session.tool_labels[next(reversed(session.tools))]
            elif (session and phase in {Phase.WORKING, Phase.EDITING, Phase.RUNNING} and
                    now - session.description_observed_at <= ACTIVITY_LEASE_SECONDS):
                description = session.description
            title_age = wire_milliseconds(now - title.observed_at) if title.observed_at is not None else "-"
            if title.state == TitleState.CURRENT and title_age == "-":
                title = ChatTitleObservation(state=TitleState.ERROR)
            if session is not None:
                session.chat_title = title
                self._observe_registry_title(session.session_id, title)
            title_signature = (session.session_id if session else "", title.title, title.state)
            if title_signature != self._title_signature:
                # Renaming a thread is a metadata change even without a new
                # prompt. Cached rereads and age alone do not restart the UI.
                self._title_signature = title_signature
                self._revision += 1
            # Full digests preserve opaque identity without exposing native Codex identifiers.
            identity = {"chat": hashlib.sha256(session.session_id.encode("ascii")).hexdigest() if session else "0" * 64,
                        "revision": f"{self._revision:016x}"}
            activity = {**identity, "phase": phase.value,
                        "project": session.project.encode("ascii").hex() if session else "",
                        "description": description.encode("ascii").hex(),
                        "branch": session.branch.encode("ascii").hex() if session else "",
                        "title": title.title.encode("ascii").hex() if title.state == TitleState.CURRENT else "-",
                        "titlestate": title.state.value,
                        "titleage": title_age}
            compact = session.compaction if session else Compaction.NONE
            # Replies preserve the genuine lifecycle timestamp. A broker heartbeat is not
            # a fresh Codex observation that compaction is still running beyond its source lease.
            if (compact == Compaction.ACTIVE and session and
                    now - session.compact_observed_at > ACTIVITY_LEASE_SECONDS):
                compact = Compaction.STALE
            technical = {**identity,
                "turn": hashlib.sha256(session.turn_id.encode("ascii")).hexdigest() if session and session.turn_id else "0" * 64,
                "model": session.model.encode("ascii").hex() if session and session.model else "-",
                "modelage": wire_milliseconds(now - session.model_observed_at) if session and session.model else "-",
                "compaction": compact.value,
                "compactseq": f"{session.compact_sequence:016x}" if session else "0" * 16,
                "compactage": wire_milliseconds(now - session.compact_observed_at) if session and session.compact_sequence else "-",
                "activityage": wire_milliseconds(now - session.observed_at) if session else "-",
                "turnelapsed": wire_milliseconds((session.turn_ended_at or now) - session.turn_started_at)
                    if session and session.turn_started_at else "-",
                # Missing native fields stay unavailable; no prompt-based estimates or defaults.
                **{key: "-" for key in ("effort", "used", "capacity", "cumulative", "input", "output", "threshold", "usageage")}}
            if (usage is not None and session is not None and session.compaction == Compaction.REFRESHED
                    and usage[1] < session.compact_observed_at):
                # PostCompact confirms completion, not renewed token counters.
                # Wait for a native observation after that genuine boundary.
                usage = None
            if usage is not None:
                values, observed = usage
                age = wire_milliseconds(now - observed)
                if age != "-":
                    technical.update({key: str(value) for key, value in values.items()})
                    technical["usageage"] = age
            effective_model = session.model if session else ""
            effective_model_observed = session.model_observed_at if session else 0.0
            if context is not None:
                native_model, effort, observed = context
                age = wire_milliseconds(now - observed)
                hook_is_current = bool(effective_model and
                                       0 <= now - effective_model_observed < ACTIVITY_LEASE_SECONDS)
                # An expired turn-context observation cannot hide a newer genuine
                # hook observation for this exact chat/turn. Keep each source's
                # original age; effort has no independent wire age and therefore
                # remains unavailable when the hook supplies the selected model.
                use_native = now - observed < ACTIVITY_LEASE_SECONDS or not hook_is_current
                if age != "-" and use_native:
                    effective_model, effective_model_observed = native_model, observed
                    technical.update(model=native_model.encode("ascii").hex(), modelage=age,
                                     effort=effort.encode("ascii").hex() if effort else "-")
            if technical["modelage"] == "-":
                technical["model"] = "-"
            price = (self._pricing.projection(effective_model)
                     if self._pricing is not None and session is not None and technical["model"] != "-"
                     and now - effective_model_observed < ACTIVITY_LEASE_SECONDS else PriceProjection())
            technical.update(cost=price.band.value,
                             costage=str(price.age_ms) if price.age_ms is not None else "-",
                             costttl=str(price.valid_for_ms) if price.valid_for_ms is not None else "-")
            return activity, technical
