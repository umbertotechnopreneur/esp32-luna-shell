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

"""Bounded Codex requests, recipient acknowledgements and CCP1 event payloads."""

from __future__ import annotations

from dataclasses import dataclass, replace
from enum import IntEnum
import hashlib
import hmac
import math
import re
import secrets
import sys
import threading
import time
from typing import Any

from ccp_codex_hooks import PREVIEW_LIMIT, ReplyPreview, require_id
from ccp_state_registry import QUESTION_LIMITS, RegistryRejection, token
from ccp_state_storage import RegistryStorage, RegistryStorageError


MAX_EVENT_DATAGRAM_BYTES = 4096
MAX_TICKETS = 128
MAX_TTL_SECONDS = 180
INBOX_PAGE_SIZE = 3
TERMINAL_RETENTION_SECONDS = 600.0
IDENTITY = re.compile(r"^[0-9a-f]{32}$")
CAPABILITY = re.compile(r"^[0-9a-f]{64}$")
DEVICE_ID = re.compile(r"^[0-9a-f]{12}$")
CHOICE_ID = re.compile(r"^[a-z][a-z0-9_]{0,11}$")
HEAD_ID = re.compile(r"^(?:[0-9a-f]{40}|[0-9a-f]{64})$")
STATES = frozenset(("pending", "received", "delivered", "cancelled", "expired", "none", "unavailable"))
DEVICE_STATES = frozenset(("none", "pending", "sending", "received", "delivered", "cancelled", "expired", "rejected"))
OPEN_DEVICE_STATES = frozenset(("pending", "sending", "received"))
ACK_STATES = frozenset(("received", "delivered", "expired", "cancelled", "conflict", "unknown"))
TERMINAL_STATES = frozenset(("delivered", "cancelled", "expired"))
CLOSED_TICKETS = TERMINAL_STATES | {"unavailable"}
DEVICE_TERMINAL_STATES = TERMINAL_STATES | {"rejected"}
ZERO_TICKET = "0" * 32
CHECK_STATES = frozenset(("pending", "running", "passed", "failed", "cancelled", "skipped", "unknown"))


class EventKind(IntEnum):
    NOTICE = 1
    QUESTION = 2
    APPROVAL_ON_PC = 3
    PR_PENDING = 4
    CHECKS_RUNNING = 5
    CHECKS_FAILED = 6
    CHECKS_PASSED = 7
    REPLY_READY = 8


class Tone(IntEnum):
    NEUTRAL = 0
    POSITIVE = 1
    NEGATIVE = 2
    INFO = 3


class PcAlertSeverity(IntEnum):
    INFORMATION = 1
    WARNING = 2
    CRITICAL = 3


PC_ALERT_SEVERITIES = {"information": PcAlertSeverity.INFORMATION,
                       "warning": PcAlertSeverity.WARNING,
                       "critical": PcAlertSeverity.CRITICAL}


KIND_NAMES = {
    "notice": EventKind.NOTICE, "question": EventKind.QUESTION,
    "approval_on_pc": EventKind.APPROVAL_ON_PC, "pr_pending": EventKind.PR_PENDING,
    "checks_running": EventKind.CHECKS_RUNNING, "checks_failed": EventKind.CHECKS_FAILED,
    "checks_passed": EventKind.CHECKS_PASSED, "reply_ready": EventKind.REPLY_READY,
}
TONE_NAMES = {"neutral": Tone.NEUTRAL, "positive": Tone.POSITIVE,
              "negative": Tone.NEGATIVE, "info": Tone.INFO}


@dataclass(frozen=True)
class Choice:
    choice_id: str
    label: str
    detail: str
    tone: Tone


@dataclass(frozen=True)
class PendingQuestion:
    request_id: str
    context: str
    title: str


@dataclass(frozen=True)
class EventPayload:
    kind: EventKind
    context: str
    title: str
    body: str
    choices: tuple[Choice, ...] = ()
    selected_id: str = ""
    failures: tuple[str, ...] = ()
    progress_valid: bool = False
    passed: int = 0
    total: int = 0
    pending_question_count: int = 0
    pending_questions: tuple[PendingQuestion, ...] = ()
    origin_title: str = ""
    status: str = ""
    pc_severity: PcAlertSeverity | None = None


@dataclass
class Ticket:
    request_id: str
    capability: str
    device_id: str
    payload: EventPayload
    source: str
    created_at: float
    expires_at: float
    state: str = "pending"
    answer_id: str = ""
    selected_id: str = ""
    terminal_at: float | None = None
    association_id: str = ""
    native_session: str = ""
    published: bool = False
    parked: bool = False
    device_terminal_state: str = ""
    active_on_device: bool = False
    question_id: str = ""
    question_state: str = ""
    capability_digest: str = ""
    device_closure_evidence: str = ""
    chat_id: str = ""
    turn_id: str = ""
    state_exposed: bool = False
    state_terminal_seen: bool = False
    state_observed_ns: int = 0
    state_restored: bool = False
    # Volatile only; native replies never enter the durable question checkpoint.
    reply_preview: ReplyPreview | None = None
    preview_deadline: float = 0.0
    reply_speech: tuple[str, ...] = ()
    reply_segment: int = 0
    reply_sent_segment: int = -1
    reply_deadline: float = 0.0


@dataclass(frozen=True)
class QuestionProjection:
    question_id: str
    device_id: str
    association_id: str
    chat_id: str
    turn_id: str
    title: str
    choices: tuple[Choice, ...]
    question_state: str
    ticket_state: str
    answer_id: str
    selected_id: str
    observed_ns: int
    restored: bool


# ticket: Committed question from the private ledger.
def retains_question_state(ticket: Ticket) -> bool:
    return ticket.question_state == "open" or (ticket.state_exposed and not ticket.state_terminal_seen)


# device_id: Exact retained recipient.
# association_id: Digest of that recipient's current paired key.
# ticket: Committed ticket whose intended audience is checked.
def owns_question(device_id: str, association_id: str, ticket: Ticket) -> bool:
    return (ticket.payload.kind == EventKind.QUESTION and ticket.device_id == device_id
            and hmac.compare_digest(ticket.association_id, association_id))


# value: Caller-supplied text, retained exactly rather than projected or truncated.
# label: Non-secret field identity for rejection diagnostics.
# maximum: Maximum ASCII bytes admitted by the wire and display contract.
# empty: Whether an absent display label is permitted.
# Raises ValueError for an invalid type, length or non-printable/non-ASCII byte.
def bounded_text(value: Any, label: str, maximum: int, empty: bool = False) -> str:
    if not isinstance(value, str) or not (0 if empty else 1) <= len(value) <= maximum:
        raise ValueError(f"{label} must contain {'0' if empty else '1'}..{maximum} printable ASCII characters; use Codex for longer text")
    if any(not 32 <= ord(character) <= 126 for character in value):
        raise ValueError(f"{label} must be printable ASCII; use Codex for unsupported text")
    if not empty and not value.strip():
        raise ValueError(f"{label} must contain visible text")
    return value


# payload: Complete immutable content, including a separately selected answer if present.
# Raises ValueError for contradictory kinds, choices, check names or progress metadata.
def validate_payload(payload: EventPayload) -> None:
    if not isinstance(payload.kind, EventKind):
        raise ValueError("EVENT kind is invalid")
    bounded_text(payload.context, "context", 24, True)
    bounded_text(payload.title, "title", 24)
    bounded_text(payload.body, "body", 255 if payload.kind == EventKind.APPROVAL_ON_PC else 63)
    bounded_text(payload.origin_title, "origin title", 255, True)
    bounded_text(payload.status, "event status", 63, True)
    if payload.pc_severity is not None and (payload.kind != EventKind.NOTICE or
                                            not isinstance(payload.pc_severity, PcAlertSeverity)):
        raise ValueError("PC alert severity is only valid on a typed notice")
    if payload.kind == EventKind.QUESTION:
        if len(payload.choices) not in (2, 3):
            raise ValueError("A Cody question requires exactly two or three choices")
    elif payload.choices or payload.selected_id:
        raise ValueError("Only a question may contain choices or an answer")
    identities = set()
    labels = set()
    for choice in payload.choices:
        if not isinstance(choice.choice_id, str) or CHOICE_ID.fullmatch(choice.choice_id) is None:
            raise ValueError("Choice IDs must match [a-z][a-z0-9_]{0,11}")
        if choice.choice_id in identities:
            raise ValueError("Choice IDs must be unique")
        identities.add(choice.choice_id)
        bounded_text(choice.label, "choice label", 63)
        if choice.label in labels:
            raise ValueError("Choice labels must be unambiguous and unique")
        labels.add(choice.label)
        bounded_text(choice.detail, "choice detail", 255)
        if not isinstance(choice.tone, Tone):
            raise ValueError("Choice tone is invalid")
    if payload.selected_id and payload.selected_id not in identities:
        raise ValueError("Selected choice is not part of this immutable question")
    if payload.kind == EventKind.CHECKS_FAILED:
        if not 1 <= len(payload.failures) <= 6:
            raise ValueError("Cody can show one to six complete failure names; inspect the remaining failures in Codex")
    elif payload.failures:
        raise ValueError("Failure names are only valid for checks_failed")
    if len(set(payload.failures)) != len(payload.failures):
        raise ValueError("Failure names are ambiguous duplicates; inspect them in Codex")
    for name in payload.failures:
        bounded_text(name, "failure name", 48)
    if type(payload.progress_valid) is not bool or type(payload.passed) is not int or type(payload.total) is not int:
        raise ValueError("Check progress types are invalid")
    if payload.progress_valid:
        if payload.kind not in (EventKind.CHECKS_RUNNING, EventKind.CHECKS_FAILED, EventKind.CHECKS_PASSED):
            raise ValueError("Check progress is not valid for this event kind")
        if not 0 <= payload.passed <= payload.total <= 65535 or payload.total == 0:
            raise ValueError("Check progress counts are invalid")
        if payload.kind == EventKind.CHECKS_FAILED and len(payload.failures) > payload.total - payload.passed:
            raise ValueError("Failure names contradict the complete check counts")
    elif payload.passed != 0 or payload.total != 0:
        raise ValueError("Unavailable progress must not contain numeric measurements")
    if payload.kind == EventKind.CHECKS_PASSED and (not payload.progress_valid or payload.passed != payload.total):
        raise ValueError("checks_passed requires a complete current all-passed check list")
    if (type(payload.pending_question_count) is not int or not 0 <= payload.pending_question_count <= MAX_TICKETS or
            len(payload.pending_questions) > 2 or len(payload.pending_questions) > payload.pending_question_count or
            (payload.kind != EventKind.QUESTION and (payload.pending_question_count or payload.pending_questions))):
        raise ValueError("EVENT pending-question projection is invalid")
    pending_ids = set()
    for entry in payload.pending_questions:
        if (not isinstance(entry, PendingQuestion) or IDENTITY.fullmatch(entry.request_id) is None or
                entry.request_id == "0" * 32 or entry.request_id in pending_ids):
            raise ValueError("EVENT pending-question identity is invalid or ambiguous")
        pending_ids.add(entry.request_id)
        bounded_text(entry.context, "pending context", 24, True)
        bounded_text(entry.title, "pending title", 24)


# payload: Validated immutable interaction data and optional recipient-confirmed choice.
# checkpoint: Uses the existing private question ledger schema, never a wire fallback.
# Returns lowercase hexadecimal bytes with length-prefixed bounded ASCII strings.
# Raises ValueError for incoherent content or an oversized encoded payload.
def encode_payload(payload: EventPayload, *, checkpoint: bool = False) -> str:
    validate_payload(payload)
    if checkpoint and payload.kind != EventKind.QUESTION:
        raise ValueError("Private question encoding requires a semantic question")
    result = bytearray((2 if checkpoint else 6 if payload.pc_severity is not None else 4, int(payload.kind)))
    for text in (payload.context, payload.title, payload.body):
        encoded = text.encode("ascii")
        result.append(len(encoded))
        result.extend(encoded)
    result.append(len(payload.choices))
    for choice in payload.choices:
        for text in (choice.choice_id, choice.label, choice.detail):
            encoded = text.encode("ascii")
            result.append(len(encoded))
            result.extend(encoded)
        result.append(int(choice.tone))
    selected = payload.selected_id.encode("ascii")
    result.append(len(selected))
    result.extend(selected)
    result.append(len(payload.failures))
    for name in payload.failures:
        encoded = name.encode("ascii")
        result.append(len(encoded))
        result.extend(encoded)
    result.append(int(payload.progress_valid))
    result.extend(payload.passed.to_bytes(2, "big"))
    result.extend(payload.total.to_bytes(2, "big"))
    result.extend((payload.pending_question_count, len(payload.pending_questions)))
    for entry in payload.pending_questions:
        for value in (entry.request_id, entry.context, entry.title):
            encoded = value.encode("ascii")
            result.append(len(encoded))
            result.extend(encoded)
    if not checkpoint:
        for text in (payload.origin_title, payload.status):
            encoded = text.encode("ascii")
            result.append(len(encoded))
            result.extend(encoded)
        if payload.pc_severity is not None:
            result.append(int(payload.pc_severity))
    if len(result) > 1728:
        raise ValueError("EVENT content exceeds its bounded binary envelope; use Codex")
    return result.hex()


class PayloadReader:
    # self: Strict bounded decoder; no partially decoded payload is published.
    # value: Candidate lowercase hexadecimal EVENT data.
    # Raises ValueError for malformed encoding or an oversized binary envelope.
    def __init__(self, value: str) -> None:
        if not isinstance(value, str) or not value or len(value) > 3456 or len(value) % 2:
            raise ValueError("EVENT payload length is invalid")
        if any(character not in "0123456789abcdef" for character in value):
            raise ValueError("EVENT payload encoding is invalid")
        self.data = bytes.fromhex(value)
        self.offset = 0

    # self: Decoder cursor whose result is unavailable until the full payload validates.
    # count: Exact number of required bytes.
    # Raises ValueError for a truncated field.
    def take(self, count: int) -> bytes:
        if self.offset + count > len(self.data):
            raise ValueError("EVENT payload is truncated")
        value = self.data[self.offset:self.offset + count]
        self.offset += count
        return value

    # self: Decoder cursor at a required unsigned byte.
    # Raises ValueError for a truncated byte.
    def byte(self) -> int:
        return self.take(1)[0]

    # self: Decoder cursor at a length-prefixed ASCII value.
    # maximum: Per-field wire bound.
    # empty: Whether a zero-length field is meaningful.
    # Raises ValueError for a truncated, oversized or non-ASCII value.
    def text(self, maximum: int, empty: bool = False) -> str:
        count = self.byte()
        if count > maximum:
            raise ValueError("EVENT text exceeds its field bound")
        try:
            value = self.take(count).decode("ascii")
        except UnicodeDecodeError as error:
            raise ValueError("EVENT text is not ASCII") from error
        return bounded_text(value, "EVENT text", maximum, empty)


# text: Complete genuine UTF-8 final answer, never logged or persisted.
# Returns at most 64 sequential chunks, each at most 400 bytes, without losing text.
# Raises ValueError for invalid, empty, oversized or unrepresentable content.
def split_reply_speech(text: str) -> tuple[str, ...]:
    if not isinstance(text, str) or not text:
        raise ValueError("Reply speech must contain genuine text")
    raw = text.encode("utf-8", "strict")
    if len(raw) > 400 * 64:
        raise ValueError("Reply speech exceeds its bounded segment budget")
    segments = []
    while raw:
        end = min(len(raw), 400)
        while end and end < len(raw) and (raw[end] & 0xC0) == 0x80:
            end -= 1
        if end == 0:
            raise ValueError("Reply speech contains an invalid UTF-8 boundary")
        if end < len(raw):
            boundary = raw.rfind(b" ", max(0, end - 40), end)
            if boundary >= 0:
                end = boundary + 1
        segments.append(raw[:end].decode("utf-8", "strict"))
        raw = raw[end:]
    if len(segments) > 64:
        raise ValueError("Reply speech requires too many complete segments")
    return tuple(segments)


# value: Complete hex data authenticated by the enclosing EVENT before decoding.
# checkpoint: Reads only the existing private question ledger format, never an old wire offer.
# Raises ValueError for unknown versions, kinds, tones, trailing bytes or semantic contradictions.
def decode_payload(value: str, *, checkpoint: bool = False) -> EventPayload:
    reader = PayloadReader(value)
    version = reader.byte()
    if version not in ((2,) if checkpoint else (4, 6)):
        raise ValueError("EVENT payload version is unsupported")
    kind = EventKind(reader.byte())
    context, title = reader.text(24, True), reader.text(24)
    body = reader.text(255 if kind == EventKind.APPROVAL_ON_PC else 63)
    count = reader.byte()
    if count > 3:
        raise ValueError("EVENT contains too many choices")
    choices = tuple(Choice(reader.text(12), reader.text(63), reader.text(255), Tone(reader.byte()))
                    for _ in range(count))
    selected = reader.text(12, True)
    failure_count = reader.byte()
    if failure_count > 6:
        raise ValueError("EVENT contains too many failure names")
    failures = tuple(reader.text(48) for _ in range(failure_count))
    progress = reader.byte()
    if progress not in (0, 1):
        raise ValueError("EVENT progress validity is invalid")
    passed, total = int.from_bytes(reader.take(2), "big"), int.from_bytes(reader.take(2), "big")
    pending_count, pending_entries = reader.byte(), reader.byte()
    if pending_entries > 2:
        raise ValueError("EVENT pending viewport contains more than two requests")
    pending = tuple(PendingQuestion(reader.text(32), reader.text(24, True), reader.text(24))
                    for _ in range(pending_entries))
    origin_title, status = ("", "") if checkpoint else (reader.text(255, True), reader.text(63, True))
    severity = PcAlertSeverity(reader.byte()) if version == 6 else None
    if reader.offset != len(reader.data):
        raise ValueError("EVENT payload contains trailing bytes")
    payload = EventPayload(kind, context, title, body, choices, selected, failures, bool(progress), passed, total,
                           pending_count, pending, origin_title, status, severity)
    if checkpoint and kind != EventKind.QUESTION:
        raise ValueError("Private question checkpoint contains a notification")
    validate_payload(payload)
    return payload


# kind: Requested read-only PR presentation, never inferred from lifecycle events.
# metadata: Exact head and explicit completeness/currentness of the caller's real check list.
# Returns whole failure names and progress only when its input proves current completeness.
# Raises ValueError for missing, stale, ambiguous or contradictory check metadata.
def check_metadata(kind: EventKind, metadata: Any) -> tuple[tuple[str, ...], bool, int, int]:
    fields = {"head", "checks_head", "complete", "current", "checks"}
    if not isinstance(metadata, dict) or set(metadata) != fields:
        raise ValueError("PR metadata requires exact head, checks_head, complete, current and checks")
    for name in ("head", "checks_head"):
        if not isinstance(metadata[name], str) or HEAD_ID.fullmatch(metadata[name]) is None:
            raise ValueError("PR head must be an exact lowercase 40- or 64-character commit identity")
    if type(metadata["complete"]) is not bool or type(metadata["current"]) is not bool:
        raise ValueError("PR completeness and currentness must be explicit booleans")
    checks = metadata["checks"]
    if not isinstance(checks, list) or len(checks) > 256:
        raise ValueError("PR check list exceeds its bounded input")
    names = set()
    failures = []
    passed = 0
    for check in checks:
        if not isinstance(check, dict) or set(check) != {"name", "state"}:
            raise ValueError("Every PR check requires its real name and state")
        name = bounded_text(check["name"], "check name", 256)
        if name in names:
            raise ValueError("Duplicate PR check names are ambiguous; inspect them in Codex")
        names.add(name)
        if not isinstance(check["state"], str) or check["state"] not in CHECK_STATES:
            raise ValueError("PR check state is unsupported")
        if check["state"] == "passed":
            passed += 1
        elif check["state"] == "failed":
            failures.append(name)
    exact = metadata["current"] and metadata["head"] == metadata["checks_head"]
    if not exact and kind in (EventKind.CHECKS_FAILED, EventKind.CHECKS_PASSED):
        raise ValueError("PR result does not describe the exact current head; inspect it in Codex")
    if kind == EventKind.PR_PENDING and checks:
        raise ValueError("pr_pending cannot contain a check result list")
    valid = bool(exact and metadata["complete"] and checks and kind != EventKind.PR_PENDING)
    if kind == EventKind.CHECKS_FAILED:
        if not 1 <= len(failures) <= 6:
            raise ValueError("Cody requires one to six complete failure names; inspect this result in Codex")
        for name in failures:
            bounded_text(name, "failure name", 48)
    else:
        failures = []
    if kind == EventKind.CHECKS_PASSED and (not valid or passed != len(checks)):
        raise ValueError("checks_passed requires all checks from the complete current head to have passed")
    return tuple(failures), valid, passed if valid else 0, len(checks) if valid else 0


# arguments: Exact MCP input for either an explicit question or a read-only notification.
# question: Selects the fixed tool purpose; the caller cannot request native approvals.
# Returns a fully validated immutable wire payload.
# Raises ValueError for unsupported fields, action kinds, text, choices or PR evidence.
def payload_from_arguments(arguments: dict[str, Any], question: bool) -> EventPayload:
    context = bounded_text(arguments.get("context", ""), "context", 24, True)
    title = bounded_text(arguments.get("title"), "title", 24)
    body = bounded_text(arguments.get("body"), "body", 63)
    if question:
        raw_choices = arguments.get("choices")
        if not isinstance(raw_choices, list) or len(raw_choices) not in (2, 3):
            raise ValueError("A Cody question requires exactly two or three choices")
        choices = []
        for item in raw_choices:
            if not isinstance(item, dict) or set(item) != {"id", "label", "detail", "tone"}:
                raise ValueError("Every choice requires id, label, detail and tone")
            if not isinstance(item["tone"], str) or item["tone"] not in TONE_NAMES:
                raise ValueError("Choice tone must be neutral, positive, negative or info")
            choices.append(Choice(item["id"], item["label"], item["detail"], TONE_NAMES[item["tone"]]))
        payload = EventPayload(EventKind.QUESTION, context, title, body, tuple(choices))
    else:
        name = arguments.get("kind", "notice")
        if not isinstance(name, str) or name not in KIND_NAMES or name in {"question", "approval_on_pc", "reply_ready"}:
            raise ValueError("Notification kind must be notice or a read-only PR state")
        kind = KIND_NAMES[name]
        if kind == EventKind.NOTICE:
            if "pr" in arguments:
                raise ValueError("A general notice does not accept PR metadata")
            severity = arguments.get("severity")
            if severity is not None and (not isinstance(severity, str) or severity not in PC_ALERT_SEVERITIES):
                raise ValueError("PC alert severity must be information, warning or critical")
            payload = EventPayload(kind, context, title, body,
                                   pc_severity=PC_ALERT_SEVERITIES[severity] if severity is not None else None)
        else:
            if "severity" in arguments:
                raise ValueError("PC alert severity is not valid on PR events")
            failures, valid, passed, total = check_metadata(kind, arguments.get("pr"))
            payload = EventPayload(kind, context, title, body, failures=failures,
                                   progress_valid=valid, passed=passed, total=total)
    payload = replace(payload, origin_title=bounded_text(arguments.get("origin_title", ""), "origin title", 255, True))
    encode_payload(payload)
    return payload


class InteractionStore:
    # clock: Monotonic source for current-process deadlines and terminal retention.
    # storage: Optional atomic authenticated checkpoint provided by the exclusive broker.
    # owner_id: Retained PC identity binding the private question ledger.
    # notification_storage: Independent authenticated unread-notification checkpoint.
    # Raises RegistryStorageError if a configured ledger cannot be safely opened.
    def __init__(self, clock=time.monotonic, *, storage: RegistryStorage | None = None,
                 owner_id: str | None = None, notification_storage: RegistryStorage | None = None) -> None:
        self._clock = clock
        self._condition = threading.Condition(threading.RLock())
        self._tickets: dict[str, Ticket] = {}
        self._storage = storage
        self._owner_id = owner_id
        self._storage_failure: RegistryStorageError | None = None
        self._notification_storage = notification_storage
        self._notification_failure: RegistryStorageError | None = None
        self._selected_notices: dict[tuple[str, str], str] = {}
        self._manual_offers: dict[tuple[str, str], str] = {}
        if notification_storage is not None and (not isinstance(owner_id, str) or IDENTITY.fullmatch(owner_id) is None):
            raise RegistryStorageError("Notification ledger requires a retained PC identity")
        if storage is not None:
            if not isinstance(owner_id, str) or IDENTITY.fullmatch(owner_id) is None:
                raise RegistryStorageError("Question ledger requires a retained PC identity")
            document = storage.load()
            if document is None:
                self._save(self._tickets)
            else:
                self._restore(document)
        if notification_storage is not None:
            document = notification_storage.load()
            if document is None:
                self._save_notifications(self._tickets)
            else:
                self._restore_notifications(document)

    # tickets: Complete candidate ticket set. Only questions are durable.
    # Raises RegistryStorageError if the authenticated commit does not complete.
    def _save(self, tickets: dict[str, Ticket]) -> None:
        if self._storage is None:
            return
        if self._storage_failure is not None:
            raise self._storage_failure
        rows = []
        for ticket in tickets.values():
            if ticket.payload.kind != EventKind.QUESTION:
                continue
            rows.append({
                "request_id": ticket.request_id, "question_id": ticket.question_id,
                "capability_digest": ticket.capability_digest,
                "device_id": ticket.device_id, "association": ticket.association_id,
                "payload": encode_payload(ticket.payload, checkpoint=True), "source": ticket.source,
                "state": ticket.state, "question_state": ticket.question_state,
                "answer_id": ticket.answer_id, "selected_id": ticket.selected_id,
                "published": ticket.published, "active": ticket.active_on_device,
                "device_terminal_state": ticket.device_terminal_state,
                "device_closure_evidence": ticket.device_closure_evidence,
                "chat_id": ticket.chat_id, "turn_id": ticket.turn_id,
                "state_exposed": ticket.state_exposed, "state_terminal_seen": ticket.state_terminal_seen,
            })
        try:
            self._storage.save({"version": 2, "owner": self._owner_id, "questions": rows})
        except RegistryStorageError as error:
            self._storage_failure = error
            raise

    # row: Exact retained semantic question, original ticket and optional answer.
    # now: New process clock, used only for closed retention, never for reviving deadlines.
    # version: Admitted authenticated checkpoint format.
    # Raises ValueError for inconsistent identity, immutable content or acknowledgement.
    def _stored_question(self, row: Any, now: float, version: int) -> Ticket:
        expected = {
            "request_id", "question_id", "capability_digest", "device_id", "association",
            "payload", "source", "state", "question_state", "answer_id", "selected_id",
            "published", "active", "device_terminal_state", "device_closure_evidence",
        }
        flags = {"published", "active"}
        if version == 2:
            flags |= {"state_exposed", "state_terminal_seen"}
            expected |= {"chat_id", "turn_id", *flags}
        if not isinstance(row, dict) or set(row) != expected:
            raise ValueError("Invalid question checkpoint fields")
        for name in expected - flags:
            if not isinstance(row[name], str):
                raise ValueError("Invalid question checkpoint value type")
        if any(type(row[name]) is not bool for name in flags):
            raise ValueError("Invalid question presentation flags")
        chat_id, turn_id = row.get("chat_id", ""), row.get("turn_id", "")
        if chat_id or turn_id:
            require_id(chat_id, "question chat_id")
            require_id(turn_id, "question turn_id")
        state_exposed = row.get("state_exposed", False)
        state_terminal_seen = row.get("state_terminal_seen", False)
        if state_terminal_seen and (not state_exposed or row["question_state"] == "open"):
            raise ValueError("Invalid question state acknowledgement")
        if (IDENTITY.fullmatch(row["request_id"]) is None or row["request_id"] == ZERO_TICKET
                or IDENTITY.fullmatch(row["question_id"]) is None or row["question_id"] == ZERO_TICKET
                or row["question_id"] == row["request_id"]
                or CAPABILITY.fullmatch(row["capability_digest"]) is None
                or DEVICE_ID.fullmatch(row["device_id"]) is None
                or CAPABILITY.fullmatch(row["association"]) is None
                or row["source"] not in {"LAN", "SIMULATED"}):
            raise ValueError("Invalid question checkpoint identity")
        payload = decode_payload(row["payload"], checkpoint=True)
        if (payload.kind != EventKind.QUESTION or payload.selected_id
                or payload.pending_question_count or payload.pending_questions
                or encode_payload(payload, checkpoint=True) != row["payload"]):
            raise ValueError("Question checkpoint payload is not an immutable original question")
        selected = row["selected_id"]
        answer_id = row["answer_id"]
        if bool(selected) != bool(answer_id) or (selected and (
                IDENTITY.fullmatch(answer_id) is None or answer_id == ZERO_TICKET
                or selected not in {choice.choice_id for choice in payload.choices})):
            raise ValueError("Question checkpoint answer has no exact immutable choice")
        state = row["state"]
        semantic = row["question_state"]
        device_state = row["device_terminal_state"]
        closure_evidence = row["device_closure_evidence"]
        if (state not in CLOSED_TICKETS | {"pending", "received"}
                or semantic not in {"open", "resolved", "cancelled"}
                or (state == "delivered") != (semantic == "resolved")
                or (state in {"pending", "received"} and semantic != "open")
                or (state == "cancelled" and semantic != "cancelled")
                or (state == "pending" and selected)
                or (state in {"received", "delivered"} and not selected)
                or (selected and not row["published"])
                or (row["active"] and not row["published"])
                or bool(device_state) != bool(closure_evidence)
                or (device_state and (
                    device_state not in DEVICE_TERMINAL_STATES or state not in CLOSED_TICKETS
                    or (device_state == "delivered" and state != "delivered")
                    or closure_evidence not in {"event_ack", "device_observation"}
                    or (closure_evidence == "device_observation" and state != "unavailable")
                    or not row["published"]))):
            raise ValueError("Question checkpoint lifecycle is inconsistent")
        # Monotonic ticket deadlines cannot reattach across broker processes.
        # Preserve the attempt and semantic identity, but close the old delivery path.
        if state in {"pending", "received"}:
            state = "unavailable"
        return Ticket(
            row["request_id"], "", row["device_id"], payload, row["source"], now, now,
            state=state, answer_id=answer_id, selected_id=selected, terminal_at=now,
            association_id=row["association"], published=row["published"],
            device_terminal_state=device_state, active_on_device=row["active"],
            question_id=row["question_id"], question_state=semantic,
            capability_digest=row["capability_digest"], device_closure_evidence=closure_evidence,
            chat_id=chat_id, turn_id=turn_id, state_exposed=state_exposed,
            state_terminal_seen=state_terminal_seen, state_restored=True,
        )

    # document: Authenticated complete checkpoint bound to the retained PC.
    # Raises RegistryStorageError for an untrustworthy ledger or restart transition.
    def _restore(self, document: dict[str, Any]) -> None:
        try:
            if (set(document) != {"version", "owner", "questions"}
                    or type(document["version"]) is not int or document["version"] not in {1, 2}
                    or document["owner"] != self._owner_id
                    or not isinstance(document["questions"], list)
                    or len(document["questions"]) > MAX_TICKETS):
                raise ValueError("Invalid question ledger version, owner or bounds")
            tickets: dict[str, Ticket] = {}
            identities: set[str] = set()
            active_associations: set[tuple[str, str]] = set()
            unavailable = False
            now = self._clock()
            for row in document["questions"]:
                ticket = self._stored_question(row, now, document["version"])
                present = {ticket.request_id, ticket.question_id}
                if ticket.answer_id:
                    present.add(ticket.answer_id)
                if len(present) != 2 + bool(ticket.answer_id) or present & identities:
                    raise ValueError("Duplicate question, ticket or answer checkpoint identity")
                identities.update(present)
                if ticket.active_on_device:
                    association = (ticket.device_id, ticket.association_id)
                    if association in active_associations:
                        raise ValueError("Question checkpoint has competing active presentations")
                    active_associations.add(association)
                tickets[ticket.request_id] = ticket
                unavailable |= row["state"] != ticket.state
        except ValueError as error:
            raise RegistryStorageError(f"Question ledger validation failed: {error}") from error
        if unavailable:
            self._save(tickets)
        self._tickets = tickets

    # tickets: Complete candidate registry; only unread informational metadata is durable here.
    # Raises RegistryStorageError before publishing a notification mutation that was not retained.
    def _save_notifications(self, tickets: dict[str, Ticket]) -> None:
        if self._notification_storage is None:
            return
        if self._notification_failure is not None:
            raise self._notification_failure
        rows = [{"request_id": item.request_id, "device_id": item.device_id,
                 "association": item.association_id, "payload": encode_payload(item.payload),
                 "source": item.source, "published": item.published, "parked": item.parked,
                 "native_session": item.native_session, "capability_digest": item.capability_digest}
                for item in tickets.values() if item.payload.kind != EventKind.QUESTION and item.state == "pending"]
        origins = [{"request_id": item.request_id, "title": item.payload.origin_title}
                   for item in tickets.values() if item.payload.kind == EventKind.QUESTION and item.payload.origin_title]
        try:
            self._notification_storage.save({"version": 1, "owner": self._owner_id,
                                             "notifications": rows, "question_origins": origins})
        except RegistryStorageError as error:
            self._notification_failure = error
            raise

    # document: Exact authenticated unread metadata; speech and old monotonic deadlines are never restored.
    # Raises RegistryStorageError for invalid, duplicate, foreign or over-capacity records.
    def _restore_notifications(self, document: dict[str, Any]) -> None:
        try:
            if (set(document) != {"version", "owner", "notifications", "question_origins"} or type(document["version"]) is not int
                    or document["version"] != 1 or document["owner"] != self._owner_id
                    or not isinstance(document["notifications"], list)
                    or len(document["notifications"]) + len(self._tickets) > MAX_TICKETS
                    or not isinstance(document["question_origins"], list)
                    or len(document["question_origins"]) > MAX_TICKETS):
                raise ValueError("Invalid notification ledger version, owner or bounds")
            now = self._clock()
            notices = {}
            for row in document["notifications"]:
                expected = {"request_id", "device_id", "association", "payload", "source", "published",
                            "native_session", "capability_digest"}
                if (not isinstance(row, dict) or set(row) - {"parked"} != expected
                        or type(row.get("parked", False)) is not bool
                        or any(not isinstance(row[name], str) for name in expected - {"published"})
                        or type(row["published"]) is not bool
                        or IDENTITY.fullmatch(row["request_id"]) is None or row["request_id"] == ZERO_TICKET
                        or row["request_id"] in self._tickets or row["request_id"] in notices
                        or DEVICE_ID.fullmatch(row["device_id"]) is None
                        or CAPABILITY.fullmatch(row["association"]) is None
                        or CAPABILITY.fullmatch(row["capability_digest"]) is None
                        or row["source"] not in {"LAN", "SIMULATED"}):
                    raise ValueError("Invalid notification checkpoint identity or fields")
                if row["native_session"]:
                    require_id(row["native_session"], "notification native_session")
                payload = decode_payload(row["payload"])
                if payload.kind == EventKind.QUESTION or encode_payload(payload) != row["payload"]:
                    raise ValueError("Invalid notification checkpoint payload")
                notices[row["request_id"]] = Ticket(
                    row["request_id"], "", row["device_id"], payload, row["source"], now, now,
                    association_id=row["association"], native_session=row["native_session"],
                    published=row["published"], parked=row.get("parked", False),
                    capability_digest=row["capability_digest"], state_restored=True)
            origins = {}
            for row in document["question_origins"]:
                if (not isinstance(row, dict) or set(row) != {"request_id", "title"}
                        or not isinstance(row["request_id"], str) or IDENTITY.fullmatch(row["request_id"]) is None
                        or row["request_id"] == ZERO_TICKET or row["request_id"] in origins):
                    raise ValueError("Invalid question origin metadata")
                title = bounded_text(row["title"], "question origin", 255)
                origins[row["request_id"]] = title
        except ValueError as error:
            raise RegistryStorageError(f"Notification ledger validation failed: {error}") from error
        self._tickets.update(notices)
        for request_id, title in origins.items():
            ticket = self._tickets.get(request_id)
            # Metadata can lag an independently committed question deletion after
            # a process interruption; it never revives or rebinds that question.
            if ticket is not None and ticket.payload.kind == EventKind.QUESTION:
                ticket.payload = replace(ticket.payload, origin_title=title)

    # changes: Whole replacements/deletions prepared under the condition lock.
    # Raises RegistryStorageError before publishing an uncommitted durable mutation.
    def _commit(self, changes: dict[str, Ticket | None]) -> None:
        if not changes:
            return
        staged = self._tickets.copy()
        durable = False
        notification_durable = False
        for identity, candidate in changes.items():
            prior = staged.get(identity)
            if candidate == prior:
                continue
            ticket = candidate if candidate is not None else prior
            durable |= ticket is not None and ticket.payload.kind == EventKind.QUESTION
            notification_durable |= ticket is not None and ticket.payload.kind != EventKind.QUESTION
            if ticket is not None and ticket.payload.kind == EventKind.QUESTION:
                previous_origin = prior.payload.origin_title if prior is not None else ""
                next_origin = candidate.payload.origin_title if candidate is not None else ""
                notification_durable |= previous_origin != next_origin
            if candidate is None:
                staged.pop(identity, None)
            else:
                if candidate.payload.kind == EventKind.QUESTION and (
                    prior is None or (prior.state, prior.question_state, prior.selected_id, prior.chat_id, prior.turn_id)
                    != (candidate.state, candidate.question_state, candidate.selected_id,
                        candidate.chat_id, candidate.turn_id)
                ):
                    candidate = replace(candidate, state_observed_ns=time.monotonic_ns(), state_restored=False)
                staged[identity] = candidate
        if durable:
            self._save(staged)
        if notification_durable:
            self._save_notifications(staged)
        self._tickets = staged
        self._manual_offers = {key: identity for key, identity in self._manual_offers.items()
                               if identity in staged and staged[identity].state == "pending"
                               and (staged[identity].device_id, staged[identity].association_id) == key}
        self._selected_notices = {key: identity for key, identity in self._selected_notices.items()
                                  if identity in staged and staged[identity].state == "pending"
                                  and staged[identity].payload.kind != EventKind.QUESTION
                                  and (staged[identity].device_id, staged[identity].association_id) == key}
        self._condition.notify_all()

    # No parameters: expire delivery tickets without resolving their semantic questions.
    # Raises RegistryStorageError if the terminal transport transition cannot be retained.
    def _expire(self) -> None:
        now = self._clock()
        changes: dict[str, Ticket | None] = {}
        for identity, ticket in self._tickets.items():
            if ticket.reply_preview is not None and (ticket.state != "pending" or now >= ticket.preview_deadline):
                ticket.reply_preview = None
            if (ticket.payload.kind != EventKind.QUESTION and ticket.reply_speech
                    and ticket.reply_deadline > 0 and now >= ticket.reply_deadline):
                changes[identity] = replace(ticket, reply_speech=(), reply_deadline=0.0,
                    payload=replace(ticket.payload, status="Voice delivery expired"))
            if (ticket.payload.kind == EventKind.QUESTION and ticket.state not in CLOSED_TICKETS
                    and now >= ticket.expires_at):
                changes[identity] = replace(ticket, state="expired", terminal_at=now,
                                            reply_speech=(), reply_deadline=0.0)
                continue
            if ticket.terminal_at is None or now - ticket.terminal_at < TERMINAL_RETENTION_SECONDS:
                continue
            if ticket.payload.kind == EventKind.QUESTION and ticket.active_on_device:
                continue
            if self._storage is not None and ticket.payload.kind == EventKind.QUESTION:
                if (ticket.question_state == "open"
                        or (ticket.state_exposed and not ticket.state_terminal_seen)):
                    continue
            changes[identity] = None
        self._commit(changes)

    # No parameters: produce a unique opaque identity in the bounded interaction registry.
    def _new_id(self) -> str:
        used = {identity for ticket in self._tickets.values()
                for identity in (ticket.request_id, ticket.question_id, ticket.answer_id)}
        identity = secrets.token_hex(16)
        while identity == ZERO_TICKET or identity in used:
            identity = secrets.token_hex(16)
        return identity

    # self: Sole interaction owner, independent of the activity snapshot.
    # device_id: Explicit retained target identity.
    # payload: Complete immutable request already admitted by the tool or genuine native hook.
    # source: LAN or SIMULATED source label derived from the authenticated target observation.
    # ttl_seconds: Bounded complete request/recipient-acknowledgement lifetime.
    # association_id: Internal digest binding this ticket to the active association, never a wire identity.
    # native_session: Genuine origin identity; resumed activity never deletes unread notices.
    # reply_preview: Volatile excerpts of the genuine prompt and final answer for this exact completed turn.
    # Raises ValueError if the target/content/TTL is invalid or a bounded queue is occupied.
    def enqueue(self, device_id: str, payload: EventPayload, source: str, ttl_seconds: int = 180,
                association_id: str = "", native_session: str = "", reply_speech: str = "",
                reply_preview: ReplyPreview | None = None) -> dict[str, Any]:
        if not isinstance(device_id, str) or DEVICE_ID.fullmatch(device_id) is None:
            raise ValueError("A retained Cody device_id is required")
        if source not in {"LAN", "SIMULATED", "UNOBSERVED"}:
            raise ValueError("Interaction target source is invalid")
        if type(ttl_seconds) is not int or not 15 <= ttl_seconds <= MAX_TTL_SECONDS:
            raise ValueError("ttl_seconds must be between 15 and 180")
        if association_id and CAPABILITY.fullmatch(association_id) is None:
            raise ValueError("Interaction association identity is invalid")
        if (not isinstance(reply_speech, str) or
                (reply_speech and (payload.kind != EventKind.REPLY_READY or not native_session or
                 not association_id))):
            raise ValueError("Reply speech requires a bounded native reply and active association")
        if reply_preview is not None:
            if (source != "LAN" or payload.kind != EventKind.REPLY_READY or not association_id or not native_session
                    or not isinstance(reply_preview, ReplyPreview) or not (reply_preview.prompt or reply_preview.answer)):
                raise ValueError("Reply preview requires a native physical reply and active association")
            for text, truncated in ((reply_preview.prompt, reply_preview.prompt_truncated),
                                    (reply_preview.answer, reply_preview.answer_truncated)):
                if (not isinstance(text, str) or len(text) > PREVIEW_LIMIT or type(truncated) is not bool
                        or (not text and truncated) or any(not 32 <= ord(c) <= 126 for c in text)):
                    raise ValueError("Invalid native reply display excerpt")
        segments = split_reply_speech(reply_speech) if reply_speech else ()
        question = payload.kind == EventKind.QUESTION
        durable_store = self._storage if question else self._notification_storage
        if durable_store is not None and (not association_id or source == "UNOBSERVED"):
            raise ValueError("Durable interaction requires a confirmed active association")
        if question and (payload.selected_id or payload.pending_question_count or payload.pending_questions):
            raise ValueError("Question admission requires the original unanswered payload")
        encoded = encode_payload(payload)
        # Reserve the worst-case selected answer and envelope before mutating the queue.
        if len(encoded) + 740 > MAX_EVENT_DATAGRAM_BYTES:
            raise ValueError("EVENT exceeds the 4096-byte envelope including queue summaries; use Codex")
        with self._condition:
            self._expire()
            if len(self._tickets) >= MAX_TICKETS:
                raise ValueError("CCP request registry is full; read or dismiss retained notifications and close settled questions")
            changes: dict[str, Ticket | None] = {}
            now = self._clock()
            # Every unsettled question may resolve while Cody is offline.
            # Keep enough room to publish all terminal states before removing them.
            if question and association_id and sum(
                owns_question(device_id, association_id, item) and retains_question_state(item)
                for item in self._tickets.values()
            ) >= QUESTION_LIMITS["resolved_questions"]:
                raise ValueError("Cody's unsettled question pool is full")
            request_id = self._new_id()
            question_id = self._new_id() if question else ""
            while question and question_id == request_id:
                question_id = self._new_id()
            capability = secrets.token_hex(32)
            durable = durable_store is not None
            ticket = Ticket(
                request_id, "" if durable else capability, device_id, payload, source, now, now + ttl_seconds,
                association_id=association_id, native_session=native_session,
                reply_preview=reply_preview, preview_deadline=now + 3600.0 if reply_preview else 0.0,
                reply_speech=segments,
                reply_deadline=now + 3600.0 if segments else 0.0,
                question_id=question_id, question_state="open" if question else "",
                capability_digest=hashlib.sha256(bytes.fromhex(capability)).hexdigest() if durable else "",
            )
            changes[request_id] = ticket
            self._commit(changes)
            result = self._public(ticket)
            result["capability"] = capability
            return result

    # device_id: Authenticated physical target of this same reply.
    # association_id: Current active key digest for the target.
    # request_id: Published reply ticket; lookup never substitutes another turn or device.
    def reply_preview(self, device_id: str, association_id: str, request_id: str) -> ReplyPreview | None:
        with self._condition:
            self._expire()
            ticket = self._tickets.get(request_id)
            if (ticket is None or ticket.source != "LAN" or ticket.device_id != device_id or not ticket.published
                    or ticket.state != "pending" or ticket.payload.kind != EventKind.REPLY_READY
                    or not association_id or not hmac.compare_digest(ticket.association_id, association_id)):
                return None
            return ticket.reply_preview

    # device_id: Authenticated current recipient.
    # association_id: Digest of that recipient's current active key.
    # request_id: Exact currently published reply ticket.
    # Returns the current volatile segment, index and total while the notice remains pending.
    def reply_speech(self, device_id: str, association_id: str, request_id: str) -> tuple[str, int, int] | None:
        with self._condition:
            self._expire()
            ticket = self._tickets.get(request_id)
            if (ticket is None or ticket.device_id != device_id or ticket.state != "pending" or
                    not ticket.published or ticket.payload.kind != EventKind.REPLY_READY or
                    not hmac.compare_digest(ticket.association_id, association_id)):
                return None
            if ticket.reply_segment >= len(ticket.reply_speech):
                return None
            return ticket.reply_speech[ticket.reply_segment], ticket.reply_segment, len(ticket.reply_speech)

    # Record only the exact segment whose encrypted EVENT is about to be sent.
    # A socket error is ambiguous, so a subsequent valid acknowledgement is accepted.
    def mark_reply_speech_sent(self, device_id: str, association_id: str, request_id: str, index: int) -> None:
        with self._condition:
            self._expire()
            ticket = self._tickets.get(request_id)
            if (ticket is None or ticket.device_id != device_id or ticket.state != "pending" or
                    not ticket.published or ticket.reply_segment != index or
                    index >= len(ticket.reply_speech) or
                    not hmac.compare_digest(ticket.association_id, association_id)):
                raise ValueError("Reply speech segment is no longer current")
            ticket.reply_sent_segment = index

    # device_id: Authenticated current recipient.
    # association_id: Active pairing digest.
    # request_id: Exact retained native ReplyReady ticket.
    # index: Device-confirmed completed segment index.
    # Raises ValueError for a foreign or out-of-order acknowledgement.
    def acknowledge_reply_speech(self, device_id: str, association_id: str, request_id: str, index: int) -> None:
        with self._condition:
            self._expire()
            ticket = self._tickets.get(request_id)
            if (ticket is None or ticket.device_id != device_id or ticket.state != "pending" or
                    not ticket.published or ticket.payload.kind != EventKind.REPLY_READY or
                    not ticket.reply_speech or
                    not hmac.compare_digest(ticket.association_id, association_id)):
                return  # A dismissed, expired or superseded notice cannot advance anything.
            if index == ticket.reply_segment - 1:
                return
            if (index != ticket.reply_segment or index != ticket.reply_sent_segment or
                    index >= len(ticket.reply_speech)):
                raise ValueError("Reply speech acknowledgement is out of order")
            ticket.reply_segment += 1
            if ticket.reply_segment == len(ticket.reply_speech):
                ticket.reply_speech = ()
                ticket.reply_deadline = 0.0
            else:
                ticket.expires_at = min(ticket.reply_deadline, self._clock() + MAX_TTL_SECONDS)

    # device_id: Authenticated recipient that has disabled speech.
    # association_id: Digest of the active pairing.
    # Clears volatile reply content without deleting or changing the visible notice.
    def clear_reply_speech(self, device_id: str, association_id: str) -> None:
        with self._condition:
            for ticket in self._tickets.values():
                if (ticket.device_id == device_id and ticket.reply_speech and
                        hmac.compare_digest(ticket.association_id, association_id)):
                    ticket.reply_speech = ()
                    ticket.reply_deadline = 0.0

    # request_id: Exact successful question ticket returned to the documented Codex tool hook.
    # chat_id: Native chat identity from that hook.
    # turn_id: Native turn identity from the same invocation.
    # Raises ValueError on a conflicting association and preserves storage failures.
    def associate_question(self, request_id: str, chat_id: str, turn_id: str) -> None:
        if not isinstance(request_id, str) or IDENTITY.fullmatch(request_id) is None:
            raise ValueError("Invalid Codex question ticket")
        require_id(chat_id, "question chat_id")
        require_id(turn_id, "question turn_id")
        with self._condition:
            ticket = self._tickets.get(request_id)
            if ticket is None or ticket.payload.kind != EventKind.QUESTION:
                raise ValueError("Codex hook question ticket is no longer retained")
            if self._storage_failure is not None:
                raise self._storage_failure
            if ticket.chat_id:
                if (ticket.chat_id, ticket.turn_id) != (chat_id, turn_id):
                    raise ValueError("Codex hook question already belongs to a different invocation")
                return
            self._commit({request_id: replace(ticket, chat_id=chat_id, turn_id=turn_id)})

    # request_id: Exact ticket correlated by the native tool hook.
    # title: Actual admitted originating chat title; an empty source never erases a known title.
    # project: Bounded project label observed on the same native invocation.
    # Raises ValueError for an unknown or uncorrelated question, or invalid display text.
    def set_question_origin(self, request_id: str, title: str, project: str = "") -> None:
        bounded_text(title, "origin title", 255, True)
        bounded_text(project, "origin project", 24, True)
        if not title and not project:
            return
        with self._condition:
            ticket = self._tickets.get(request_id)
            if ticket is None or ticket.payload.kind != EventKind.QUESTION or not ticket.chat_id:
                raise ValueError("Origin title requires a correlated native question")
            # Context is immutable once offered. Origin title can be refined by a later
            # correlated hook even when the first offer reached Cody before the hook.
            context = ticket.payload.context if ticket.published else project or ticket.payload.context
            payload = replace(ticket.payload, origin_title=title or ticket.payload.origin_title, context=context)
            if payload != ticket.payload:
                self._commit({request_id: replace(ticket, payload=payload)})

    # Returns sessions needed for unfinished replies, unresolved questions or pending native approvals.
    # Raises RegistryStorageError if the ledger cannot safely establish the pending set.
    def pinned_activity_sessions(self) -> frozenset[str]:
        with self._condition:
            if self._storage_failure is not None:
                raise self._storage_failure
            self._expire()
            pins = set()
            for ticket in self._tickets.values():
                if ticket.chat_id and retains_question_state(ticket):
                    pins.add(ticket.chat_id)
                if (ticket.native_session and ticket.state not in CLOSED_TICKETS
                        and ticket.payload.kind in {EventKind.APPROVAL_ON_PC, EventKind.REPLY_READY}
                        and ticket.payload.status not in {"No longer pending on PC", "Earlier reply"}):
                    pins.add(ticket.native_session)
            return frozenset(pins)

    # No parameters: exact turn identities pinned by retained semantic questions.
    def associated_question_turns(self) -> frozenset[tuple[str, str]]:
        with self._condition:
            return frozenset((item.chat_id, item.turn_id) for item in self._tickets.values()
                             if item.chat_id and retains_question_state(item))

    # device_id: Authenticated retained recipient used by the state peer.
    # association_id: Digest of that peer's exact active key.
    # Raises RegistryStorageError on durable expiry or read failure.
    # Raises RegistryRejection if a legacy backlog cannot fit without losing unresolved state.
    def state_questions(self, device_id: str, association_id: str) -> tuple[QuestionProjection, ...]:
        with self._condition:
            if self._storage_failure is not None:
                raise self._storage_failure
            self._expire()
            owned = [item for item in self._tickets.values()
                     if owns_question(device_id, association_id, item) and retains_question_state(item)]
            if len(owned) > QUESTION_LIMITS["resolved_questions"]:
                raise RegistryRejection("capacity_exceeded",
                    "Retained question backlog exceeds safe terminal capacity", "resolved_questions")
            return tuple(QuestionProjection(
                item.question_id, item.device_id, item.association_id, item.chat_id, item.turn_id,
                item.payload.title, item.payload.choices, item.question_state, item.state,
                item.answer_id, item.selected_id, item.state_observed_ns, item.state_restored,
            ) for item in owned)

    # device_id: Authenticated physical or simulated recipient.
    # association_id: Digest of its currently paired key.
    # Returns only native chat IDs with an unanswered, unexpired ticket for this recipient.
    # Raises RegistryStorageError if the ledger cannot safely establish pending status.
    def pending_chat_observations(self, device_id: str, association_id: str) -> dict[str, int]:
        with self._condition:
            if self._storage_failure is not None:
                raise self._storage_failure
            self._expire()
            rows: dict[str, int] = {}
            for ticket in self._tickets.values():
                if (ticket.chat_id and ticket.question_state == "open" and ticket.state == "pending"
                        and owns_question(device_id, association_id, ticket)):
                    observed = 0 if ticket.state_restored else ticket.state_observed_ns
                    rows[ticket.chat_id] = max(rows.get(ticket.chat_id, 0), observed)
            return rows

    # device_id: Authenticated retained recipient, scoped to the transfer.
    # association_id: Exact digest of the session's paired key.
    # open_ids: Public state IDs that will be put on the wire as open.
    # terminal_ids: Public IDs committed as terminal by the same device.
    # Raises RegistryStorageError if the conservative publication markers cannot be retained.
    # Raises RegistryRejection if a frozen open row can no longer be retained safely.
    def record_state_delivery(self, device_id: str, association_id: str,
                              open_ids: frozenset[str] = frozenset(),
                              terminal_ids: frozenset[str] = frozenset()) -> None:
        if not open_ids and not terminal_ids:
            return
        with self._condition:
            changes = {}
            unmatched_open = set(open_ids)
            unsettled = 0
            for request_id, item in self._tickets.items():
                if not owns_question(device_id, association_id, item):
                    continue
                public_id = token("question", (item.question_id,))
                if public_id in open_ids and not item.state_terminal_seen:
                    unmatched_open.discard(public_id)
                    if not item.state_exposed:
                        item = replace(item, state_exposed=True)
                        changes[request_id] = item
                elif (public_id in terminal_ids and item.state_exposed and not item.state_terminal_seen
                      and item.question_state != "open"):
                    item = replace(item, state_terminal_seen=True)
                    changes[request_id] = item
                unsettled += retains_question_state(item)
            if unmatched_open:
                raise RegistryRejection("need_snapshot", "An open question was retired before publication")
            if open_ids and unsettled > QUESTION_LIMITS["resolved_questions"]:
                # A frozen open ticket may have since closed. Retry with the
                # current graph instead of exceeding terminal capacity.
                raise RegistryRejection("need_snapshot", "Question admission changed before publication")
            self._commit(changes)

    # self: Locked request registry protecting the creator's response and cancellation capability.
    # request_id: Opaque ticket returned to one MCP caller.
    # capability: Caller-held 256-bit bearer capability, never sent to Cody or logs.
    # Raises ValueError for unknown, expired-retention or unauthorized lookup.
    def _owned(self, request_id: str, capability: str) -> Ticket:
        if not isinstance(request_id, str) or IDENTITY.fullmatch(request_id) is None:
            raise ValueError("Invalid request ticket")
        if not isinstance(capability, str) or CAPABILITY.fullmatch(capability) is None:
            raise ValueError("Invalid request capability")
        ticket = self._tickets.get(request_id)
        if ticket is None:
            raise ValueError("Unknown or unauthorized request ticket")
        expected, supplied = ticket.capability, capability
        if ticket.capability_digest:
            expected = ticket.capability_digest
            supplied = hashlib.sha256(bytes.fromhex(capability)).hexdigest()
        if not hmac.compare_digest(expected, supplied):
            raise ValueError("Unknown or unauthorized request ticket")
        if ticket.payload.kind == EventKind.QUESTION and self._storage_failure is not None:
            raise self._storage_failure
        return ticket

    # self: Owner returning the exact answer only to the original tool recipient.
    # ticket: Capability-authorized record, read while holding the condition lock.
    def _public(self, ticket: Ticket) -> dict[str, Any]:
        result: dict[str, Any] = {"request_id": ticket.request_id, "state": ticket.state,
                                  "source": ticket.source, "kind": ticket.payload.kind.name.lower(),
                                  "expires_in_seconds": max(0, math.ceil(ticket.expires_at - self._clock()))}
        if ticket.payload.kind != EventKind.QUESTION:
            result["retained_until_read"] = ticket.state == "pending"
            result["expires_in_seconds"] = None
        if ticket.payload.kind == EventKind.QUESTION:
            if ticket.state == "delivered":
                delivery = "recipient_confirmed"
            elif ticket.state == "received":
                delivery = "broker_received"
            elif ticket.question_state == "cancelled":
                delivery = "cancelled"
            elif ticket.state == "pending":
                delivery = "pending"
            else:
                delivery = "unconfirmed" if ticket.selected_id else "unavailable"
            result.update(question_id=ticket.question_id, question_state=ticket.question_state,
                          delivery_state=delivery,
                          chat_id=token("chat", (ticket.chat_id,)) if ticket.chat_id else None,
                          turn_id=token("turn", (ticket.chat_id, ticket.turn_id)) if ticket.turn_id else None,
                          device_closure={"state": ticket.device_terminal_state,
                                          "evidence": ticket.device_closure_evidence}
                          if ticket.device_terminal_state else None)
        if ticket.selected_id and ticket.state in {"received", "delivered"}:
            choice = next(choice for choice in ticket.payload.choices if choice.choice_id == ticket.selected_id)
            result["answer"] = {"id": choice.choice_id, "label": choice.label, "detail": choice.detail}
            result["answer_id"] = ticket.answer_id
            result["recipient_acknowledged"] = ticket.state == "delivered"
        return result

    # self: Store whose condition permits UDP replies while a tool waits without the global MCP lock.
    # request_id: Immutable ticket owned by this caller.
    # capability: Creator capability protecting response contents and acknowledgements.
    # wait_ms: Optional bounded long-poll; zero returns the current state immediately.
    # acknowledge_answer_id: Previously read answer identity, never guessed or inferred from a UDP receipt.
    # Raises ValueError for invalid ownership, wait bounds or acknowledgement state.
    def poll(self, request_id: str, capability: str, wait_ms: int = 0,
             acknowledge_answer_id: str | None = None) -> dict[str, Any]:
        if type(wait_ms) is not int or not 0 <= wait_ms <= 15000:
            raise ValueError("wait_ms must be between 0 and 15000")
        deadline = time.monotonic() + wait_ms / 1000.0
        with self._condition:
            self._expire()
            ticket = self._owned(request_id, capability)
            if acknowledge_answer_id is not None:
                if (not isinstance(acknowledge_answer_id, str) or IDENTITY.fullmatch(acknowledge_answer_id) is None or not ticket.answer_id
                        or not hmac.compare_digest(ticket.answer_id, acknowledge_answer_id)):
                    raise ValueError("Recipient acknowledgement does not match the previously read answer")
                if ticket.state not in {"received", "delivered"}:
                    raise ValueError("The answer is no longer available for recipient acknowledgement")
                if ticket.state == "received":
                    ticket = replace(ticket, state="delivered", terminal_at=self._clock(), question_state="resolved")
                    self._commit({ticket.request_id: ticket})
            while ticket.state == "pending" and time.monotonic() < deadline:
                remaining = min(deadline - time.monotonic(), max(0.0, ticket.expires_at - self._clock()))
                if remaining <= 0:
                    break
                self._condition.wait(remaining)
                self._expire()
                ticket = self._owned(request_id, capability)
            self._expire()
            return self._public(self._owned(request_id, capability))

    # self: Request owner receiving an explicit cancellation from its original caller.
    # request_id: Ticket whose state may be retired, never implicitly answered.
    # capability: Creator capability; a background chat cannot cancel another caller's question.
    # Raises ValueError for invalid ownership or cancellation after confirmed delivery.
    def cancel(self, request_id: str, capability: str) -> dict[str, Any]:
        with self._condition:
            self._expire()
            ticket = self._owned(request_id, capability)
            if ticket.state == "delivered":
                raise ValueError("A recipient-confirmed answer cannot be cancelled")
            if ticket.payload.kind == EventKind.QUESTION and ticket.question_state == "open":
                state = ticket.state if ticket.state in CLOSED_TICKETS else "cancelled"
                ticket = replace(ticket, state=state, question_state="cancelled", terminal_at=self._clock())
                self._commit({ticket.request_id: ticket})
            elif ticket.state not in CLOSED_TICKETS:
                ticket = replace(ticket, state="cancelled", terminal_at=self._clock(),
                                 reply_speech=(), reply_deadline=0.0)
                self._commit({ticket.request_id: ticket})
            return self._public(ticket)

    # self: Authenticated UDP answer owner; no application work is executed by receiving this value.
    # device_id: Peer identity whose active key authenticated the reply.
    # request_id: Immutable request shown by that peer.
    # choice_id: Stable semantic option ID selected and explicitly confirmed on Cody.
    # association_id: Active peer-key digest; a new association cannot answer an old ticket.
    # Returns a receipt state; delivered requires a separate creator poll acknowledgement.
    def answer(self, device_id: str, request_id: str, choice_id: str, association_id: str = "") -> str:
        with self._condition:
            self._expire()
            ticket = self._tickets.get(request_id)
            if ticket is None or ticket.device_id != device_id or ticket.payload.kind != EventKind.QUESTION:
                return "unknown"
            if self._storage_failure is not None:
                raise self._storage_failure
            if (ticket.association_id and (association_id or self._storage is not None)
                    and not hmac.compare_digest(association_id, ticket.association_id)):
                if association_id and ticket.state not in CLOSED_TICKETS:
                    retired = self._retire_association(ticket, self._clock())
                    self._commit({ticket.request_id: retired})
                return "unknown"
            if choice_id not in {choice.choice_id for choice in ticket.payload.choices}:
                return "conflict"
            if ticket.selected_id and ticket.selected_id != choice_id:
                return "conflict"
            if ticket.state == "unavailable":
                return "unknown"
            if ticket.state in {"cancelled", "expired"}:
                return ticket.state
            if self._storage is not None and not ticket.published:
                return "unknown"
            changes: dict[str, Ticket | None] = {}
            if ticket.published:
                for item in self._tickets.values():
                    if (item.device_id == device_id and item.association_id == ticket.association_id
                            and item.payload.kind == EventKind.QUESTION):
                        active = item.request_id == ticket.request_id
                        if item.active_on_device != active:
                            changes[item.request_id] = replace(item, active_on_device=active)
                ticket = changes.get(ticket.request_id, ticket)
            if not ticket.selected_id:
                ticket = replace(ticket, selected_id=choice_id, answer_id=self._new_id(), state="received")
                changes[ticket.request_id] = ticket
            # Receipt is emitted only after the exact immutable answer was committed.
            self._commit(changes)
            return ticket.state

    # ticket: Ticket bound to the retired active key.
    # now: Same-process monotonic time of the observed association replacement.
    def _retire_association(self, ticket: Ticket, now: float) -> Ticket:
        if self._storage is not None and ticket.payload.kind == EventKind.QUESTION:
            state = ticket.state if ticket.state in CLOSED_TICKETS else "unavailable"
            return replace(ticket, state=state, terminal_at=ticket.terminal_at or now,
                           active_on_device=False)
        if ticket.state in CLOSED_TICKETS:
            return replace(ticket, active_on_device=False)
        return replace(ticket, state="cancelled", terminal_at=now, reply_speech=(), reply_deadline=0.0)

    # self: Automatic-notice owner; lifecycle changes stop speech without deleting unread events.
    # session_id: Genuine native session, or None for all native notice origins.
    # kind: Optional informational kind whose current context changed.
    # Raises RegistryStorageError if updated advisory status cannot be retained.
    def retire_native(self, session_id: str | None, kind: EventKind | None = None) -> None:
        with self._condition:
            self._expire()
            changes = {}
            for ticket in self._tickets.values():
                if (ticket.payload.kind != EventKind.QUESTION and ticket.native_session
                        and (session_id is None or ticket.native_session == session_id)
                        and (kind is None or ticket.payload.kind == kind)
                        and ticket.state not in CLOSED_TICKETS):
                    status = "No longer pending on PC" if ticket.payload.kind == EventKind.APPROVAL_ON_PC else "Earlier reply"
                    changes[ticket.request_id] = replace(ticket, payload=replace(ticket.payload, status=status),
                                                         reply_speech=(), reply_deadline=0.0)
            self._commit(changes)

    # self: Owner recording authenticated device retirement separately from recipient delivery.
    # device_id: Active peer identity authenticated by the UDP responder.
    # request_id: Exact ticket previously published to this device.
    # state: Actual terminal device state, including local expiry or rejection.
    # association_id: Current active-key digest; a replacement cannot close another association's ticket.
    # Raises ValueError for unknown, unrelated, unpublished or nonterminal acknowledgements.
    def acknowledge_terminal(self, device_id: str, request_id: str, state: str,
                             association_id: str) -> None:
        with self._condition:
            self._expire()
            ticket = self._tickets.get(request_id)
            if (ticket is None or ticket.device_id != device_id or not ticket.published
                    or ticket.payload.kind != EventKind.QUESTION or ticket.state not in CLOSED_TICKETS):
                raise ValueError("Terminal acknowledgement has no published closed question")
            if state not in DEVICE_TERMINAL_STATES:
                raise ValueError("Terminal acknowledgement cannot close a live device request")
            if state == "delivered" and ticket.state != "delivered":
                raise ValueError("Device closure cannot claim delivery without recipient confirmation")
            if not association_id or not hmac.compare_digest(association_id, ticket.association_id):
                raise ValueError("Terminal acknowledgement belongs to a different association")
            if ticket.device_terminal_state and ticket.device_terminal_state != state:
                raise ValueError("Conflicting device terminal acknowledgement")
            # An expired device can have missed Delivered. Preserve its actual
            # local closure independently of the recipient-confirmed result.
            closed = replace(ticket, device_terminal_state=state, device_closure_evidence="event_ack")
            self._commit({ticket.request_id: closed})

    # device_id: Confirmed physical or simulated recipient.
    # association_id: Authenticated pairing which owns the current presentation.
    # request_id: Exact manual history selection released by Back. Its content remains unread.
    # Raises RegistryStorageError if recording this change failed.
    def park_presentation(self, device_id: str, association_id: str, request_id: str) -> None:
        with self._condition:
            self._expire()
            ticket = self._tickets.get(request_id)
            key = (device_id, association_id)
            if (ticket is None or not association_id or (ticket.device_id, ticket.association_id) != key or
                    ticket.state != "pending" or ticket.selected_id or not ticket.published):
                return
            # A signed device request can also leave the automatic card it reopened from history.
            active = (self._manual_offers.get(key) == request_id or self._selected_notices.get(key) == request_id
                      or (ticket.payload.kind == EventKind.QUESTION and ticket.active_on_device))
            if not active:
                return
            self._commit({request_id: replace(ticket, parked=True, active_on_device=False)})
            if self._manual_offers.get(key) == request_id:
                self._manual_offers.pop(key)
            if self._selected_notices.get(key) == request_id:
                self._selected_notices.pop(key)

    # self: Informational queue owner retiring only a notice actually dismissed on Cody.
    # device_id: Authenticated peer identity.
    # request_id: Exact published informational ticket, never a question.
    # association_id: Active authenticated association; receipt alone cannot retire another peer's notice.
    # Raises ValueError for unknown, unpublished, unrelated or question tickets.
    def acknowledge_notice(self, device_id: str, request_id: str, association_id: str) -> None:
        with self._condition:
            self._expire()
            ticket = self._tickets.get(request_id)
            if (ticket is None or ticket.device_id != device_id or not ticket.published
                    or ticket.payload.kind == EventKind.QUESTION or not association_id
                    or not hmac.compare_digest(association_id, ticket.association_id)):
                raise ValueError("Informational dismissal has no published notice in this association")
            if ticket.state == "pending":
                self._commit({ticket.request_id: replace(ticket, state="cancelled", terminal_at=self._clock(),
                                                        reply_speech=(), reply_deadline=0.0)})
            if self._selected_notices.get((device_id, association_id)) == request_id:
                self._selected_notices.pop((device_id, association_id), None)

    # self: Publisher choosing a complete request snapshot without changing caller ownership.
    # device_id: Exact retained Cody recipient.
    # association_id: Digest of the confirmed active pairing.
    # current_id: Question reported by the authenticated peer.
    # current_state: Authenticated lifecycle of that question.
    # selection_id: Explicit signed queue selection, or all zeroes.
    # Returns whether the same selection precedence as snapshot may choose a PC alert.
    def should_defer_pc_alert(self, device_id: str, association_id: str,
                              current_id: str, current_state: str, selection_id: str) -> bool:
        with self._condition:
            relevant = [item for item in self._tickets.values()
                        if item.device_id == device_id and
                        hmac.compare_digest(item.association_id, association_id)]
            current = next((item for item in relevant if item.request_id == current_id), None)
            if current_state in OPEN_DEVICE_STATES and (current is None or not current.published or
                    current.payload.kind != EventKind.QUESTION or current.state == "unavailable"):
                return False
            questions = [item for item in relevant if item.payload.kind == EventKind.QUESTION and item.state not in CLOSED_TICKETS]
            if any(item.payload.kind == EventKind.QUESTION and item.active_on_device and item.published and
                   item.state in TERMINAL_STATES and not item.device_terminal_state for item in relevant):
                return False
            notices = [item for item in relevant if item.payload.kind != EventKind.QUESTION and item.state == "pending"]
            if (selection_id != ZERO_TICKET and (current_state == "none" or
                    (current is not None and current.state == "pending" and not current.selected_id))):
                target = next((item for item in questions + notices if item.request_id == selection_id and
                               item.state == "pending" and not item.selected_id), None)
                if target is not None:
                    return target.payload.pc_severity is not None
            if current_state in {"sending", "received"} and current in questions:
                return False
            retained_id = self._selected_notices.get((device_id, association_id))
            retained = next((item for item in notices if item.request_id == retained_id), None)
            if retained is not None:
                return retained.payload.pc_severity is not None
            if (any(item.active_on_device for item in questions) or current in questions or
                    (current is not None and current.payload.kind == EventKind.QUESTION and current.state in TERMINAL_STATES)):
                return False
            next_event = next((item for item in relevant if not item.parked and item.state not in CLOSED_TICKETS), None)
            return next_event is not None and next_event.payload.pc_severity is not None

    # device_id: Authenticated active Cody peer.
    # association_id: Current active-key digest.
    # offset: Requested first row, clamped if the queue has shrunk.
    # dismiss: Exact previously published informational event, or the all-zero no-op.
    # Raises ValueError for a foreign dismissal. Returns a bounded binary summary.
    # supports_pc_alert: Current nonce has explicitly authenticated typed PC alerts.
    def inbox_page(self, device_id: str, association_id: str, offset: int, dismiss: str,
                   supports_pc_alert: bool = False) -> str:
        with self._condition:
            self._expire()
            if dismiss != "0" * 32:
                ticket = self._tickets.get(dismiss)
                if ticket is not None:
                    if ticket.payload.kind == EventKind.QUESTION:
                        raise ValueError("Questions cannot be dismissed through Notifications")
                    self.acknowledge_notice(device_id, dismiss, association_id)
            questions = []
            notices = []
            for ticket in self._tickets.values():
                if (ticket.device_id != device_id or ticket.state != "pending"
                        or not hmac.compare_digest(ticket.association_id, association_id)
                        or (ticket.payload.pc_severity is not None and not supports_pc_alert)):
                    continue
                if ticket.payload.kind == EventKind.QUESTION:
                    questions.append(ticket)
                else:
                    notices.append(ticket)
            tickets = questions + list(reversed(notices))
            total = len(tickets)
            start = min(offset, max(0, total - INBOX_PAGE_SIZE))
            page = tickets[start:start + INBOX_PAGE_SIZE]
            encoded = bytearray((total, start, len(page)))
            for ticket in page:
                payload = ticket.payload
                question = payload.kind == EventKind.QUESTION
                title = payload.origin_title or "Chat title unavailable"
                if len(title) > 63:
                    title = title[:60] + "..."
                preview = payload.body if question else ""
                label_bytes, title_bytes, preview_bytes = payload.title.encode("ascii"), title.encode("ascii"), preview.encode("ascii")
                if payload.kind == EventKind.APPROVAL_ON_PC and payload.status == "No longer pending on PC":
                    label_bytes = b"Earlier approval"
                encoded.append(int(payload.kind))
                encoded.extend(bytes.fromhex(ticket.request_id))
                encoded.append(len(label_bytes))
                encoded.extend(label_bytes)
                encoded.append(len(title_bytes))
                encoded.extend(title_bytes)
                encoded.append(len(preview_bytes))
                encoded.extend(preview_bytes)
            changes = {ticket.request_id: replace(ticket, published=True) for ticket in page
                       if ticket.payload.kind != EventKind.QUESTION and not ticket.published}
            self._commit(changes)
            return encoded.hex()

    # device_id: Authenticated active Cody peer.
    # association_id: Current active-key digest; replacement retires old requests without exposing their payload.
    # current_id: Question identity reported by the authenticated device, or all zeros for absence.
    # current_state: Actual device state; an unknown open question is retired before publishing a successor.
    # selection_request_id: Explicit signed queue navigation; zero means retain current ownership.
    # supports_pc_alert: Current nonce has authenticated support for schema 6.
    # Returns request identity, lifecycle state, remaining TTL and immutable encoded payload.
    # Raises ValueError for an incoherent device observation.
    def snapshot(self, device_id: str, association_id: str = "",
                 current_id: str = "0" * 32, current_state: str = "none",
                 selection_request_id: str = "0" * 32,
                 supports_pc_alert: bool = False) -> tuple[str, str, str, str]:
        if (IDENTITY.fullmatch(current_id) is None or current_state not in DEVICE_STATES
                or (current_id == "0" * 32) != (current_state == "none")):
            raise ValueError("Device question observation is incoherent")
        if (IDENTITY.fullmatch(selection_request_id) is None or
                (selection_request_id != "0" * 32 and current_state not in {"none", "pending"})):
            raise ValueError("Device pending-question selection is incoherent")
        with self._condition:
            self._expire()
            now = self._clock()
            for key in tuple(self._selected_notices):
                if key[0] == device_id and key[1] != association_id:
                    self._selected_notices.pop(key)
            changes: dict[str, Ticket | None] = {}
            relevant: dict[str, Ticket] = {}
            for item in self._tickets.values():
                if item.device_id != device_id:
                    continue
                if (item.association_id and (association_id or self._storage is not None)
                        and not hmac.compare_digest(association_id, item.association_id)):
                    if association_id and (item.state not in CLOSED_TICKETS or item.active_on_device):
                        changes[item.request_id] = self._retire_association(item, now)
                    continue
                if item.payload.kind == EventKind.QUESTION and self._storage_failure is not None:
                    raise self._storage_failure
                if (current_id == ZERO_TICKET and item.active_on_device and
                        (item.state == "unavailable" or item.device_terminal_state)):
                    # The authenticated peer has left the question. Keep its
                    # exact transport result and release only the presentation.
                    item = replace(item, active_on_device=False)
                    changes[item.request_id] = item
                relevant[item.request_id] = item

            current = relevant.get(current_id)
            if current_state in OPEN_DEVICE_STATES and (
                    current is None or not current.published or current.payload.kind != EventKind.QUESTION
                    or current.state == "unavailable"):
                self._commit(changes)
                return current_id, "unavailable", "0", "-"
            if current is not None and current.published and current.payload.kind == EventKind.QUESTION:
                if current.state == "unavailable":
                    # A recovered ticket has no live delivery path. Its
                    # authenticated terminal FIND can establish device closure,
                    # without creating recipient confirmation or replaying data.
                    if (current_state in DEVICE_TERMINAL_STATES - {"delivered"}
                            and not current.device_terminal_state):
                        current = replace(current, active_on_device=False, device_terminal_state=current_state,
                                          device_closure_evidence="device_observation")
                        changes[current_id] = current
                        relevant[current_id] = current
                else:
                    for identity, item in relevant.items():
                        if item.payload.kind == EventKind.QUESTION and item.active_on_device != (identity == current_id):
                            item = replace(item, active_on_device=identity == current_id)
                            changes[identity] = item
                            relevant[identity] = item
                    current = relevant[current_id]

            questions = [item for item in relevant.values() if item.payload.kind == EventKind.QUESTION
                         and item.state not in CLOSED_TICKETS]
            closing = [item for item in relevant.values() if item.payload.kind == EventKind.QUESTION
                       and item.active_on_device and item.published and item.state in TERMINAL_STATES
                       and not item.device_terminal_state]
            notices = [item for item in relevant.values() if item.payload.kind != EventKind.QUESTION
                       and item.state == "pending" and (supports_pc_alert or item.payload.pc_severity is None)]
            target = None
            if selection_request_id != ZERO_TICKET:
                if current_state == "none" or (current is not None and current.state == "pending" and not current.selected_id):
                    target = next((item for item in questions + notices if item.request_id == selection_request_id
                                   and item.state == "pending" and not item.selected_id), None)
                if target is None:
                    print("CCP interactions: requested notification is no longer selectable", file=sys.stderr)
                elif target.payload.kind != EventKind.QUESTION:
                    self._selected_notices[(device_id, association_id)] = target.request_id
                    for item in questions:
                        if item.active_on_device:
                            changes[item.request_id] = replace(item, active_on_device=False)
                else:
                    self._selected_notices.pop((device_id, association_id), None)
            retained_notice_id = self._selected_notices.get((device_id, association_id))
            retained_notice = relevant.get(retained_notice_id)
            if retained_notice is not None and retained_notice.state != "pending":
                retained_notice = None
            # A signed terminal receipt records transport closure. A subsequent
            # FIND still naming that question means Cody has not left its result.
            current_question = current if (current is not None and current.payload.kind == EventKind.QUESTION
                and (current in questions or current.state in TERMINAL_STATES)) else None
            current_reply = current_question if current_state in {"sending", "received"} else None
            offered_question = next((item for item in questions if item.active_on_device), None)
            # Informational records remain in the inbox until an explicit signed selection.
            # A pending answerable question takes precedence over a previously opened notice.
            first_question = next((item for item in questions if not item.parked), None)
            ticket = (closing[0] if closing else current_reply or target or current_question or
                      offered_question or first_question or retained_notice)
            # A missed capability handshake cannot downgrade an already offered typed alert.
            if ticket is not None and ticket.payload.pc_severity is not None and not supports_pc_alert:
                ticket = None
            if ticket is None:
                self._commit(changes)
                return ZERO_TICKET, "none", "0", "-"

            payload = replace(ticket.payload, selected_id=ticket.selected_id)
            if ticket.payload.kind == EventKind.QUESTION:
                if current_id == ZERO_TICKET:
                    for identity, item in relevant.items():
                        if item.payload.kind == EventKind.QUESTION and item.active_on_device != (identity == ticket.request_id):
                            changes[identity] = replace(item, active_on_device=identity == ticket.request_id)
                pending = [item for item in questions if item.state == "pending" and not item.selected_id]
                if ticket in pending:
                    first = pending.index(ticket)
                    pending = pending[first:] + pending[:first]
                entries = tuple(PendingQuestion(item.request_id, item.payload.context, item.payload.title)
                                for item in pending[:2])
                payload = replace(payload, pending_question_count=len(questions), pending_questions=entries)
            ticket = replace(changes.get(ticket.request_id, ticket), published=True)
            changes[ticket.request_id] = ticket
            # Pin the admitted offer until its exact read acknowledgement or signed selection.
            # Publishing the same packet again never marks a notice as read.
            self._commit(changes)
            key = (device_id, association_id)
            if target is ticket or (target is not None and target.request_id == ticket.request_id):
                self._manual_offers[key] = ticket.request_id
            elif self._manual_offers.get(key) != ticket.request_id:
                self._manual_offers.pop(key, None)
            if ticket.payload.kind != EventKind.QUESTION:
                self._selected_notices[key] = ticket.request_id
            ttl = (max(0, min(MAX_TTL_SECONDS, math.ceil(ticket.expires_at - now)))
                   if ticket.payload.kind == EventKind.QUESTION else MAX_TTL_SECONDS)
            return ticket.request_id, ticket.state, str(ttl), encode_payload(payload)


# No parameters: exposes semantic requests, private response access and read-only PR notifications.
def tool_catalog() -> list[dict[str, Any]]:
    text24 = {"type": "string", "minLength": 1, "maxLength": 24, "pattern": "^[ -~]+$"}
    text63 = {"type": "string", "minLength": 1, "maxLength": 63, "pattern": "^[ -~]+$"}
    common = {
        "device_id": {"type": "string", "pattern": "^[0-9a-f]{12}$"},
        "context": {"type": "string", "maxLength": 24, "pattern": "^[ -~]*$",
                    "description": "Caller-declared label only; never an authenticated chat identity or focus claim."},
        "title": text24, "body": text63,
        "origin_title": {"type": "string", "minLength": 1, "maxLength": 255, "pattern": "^[ -~]+$",
                         "description": "Known originating chat title, never a project label or opaque ID; omit when unavailable."},
        "ttl_seconds": {"type": "integer", "minimum": 15, "maximum": 180, "default": 180},
        "include_simulator": {"type": "boolean", "default": False,
                              "description": "Enable only for an explicitly requested SIMULATED Cody Studio target."},
    }
    ownership = {
        "request_id": {"type": "string", "pattern": "^[0-9a-f]{32}$"},
        "capability": {"type": "string", "pattern": "^[0-9a-f]{64}$",
                       "description": "Private capability returned only to the creating tool call; never print it for the user."},
    }
    annotations = {"readOnlyHint": False, "destructiveHint": False, "openWorldHint": False}
    return [
        {
            "name": "ccp_ask_question", "title": "Ask a question on Cody",
            "description": "Send a self-contained semantic question with 2 or 3 choices. Not a native permission approval. Keep ticket/capability; poll and explicitly acknowledge the returned answer before acting.",
            "inputSchema": {"type": "object", "properties": {**common,
                "choices": {"type": "array", "minItems": 2, "maxItems": 3, "items": {
                    "type": "object", "properties": {
                        "id": {"type": "string", "pattern": "^[a-z][a-z0-9_]{0,11}$"},
                        "label": {"type": "string", "minLength": 1, "maxLength": 63, "pattern": "^[ -~]+$"},
                        "detail": {"type": "string", "minLength": 1, "maxLength": 255, "pattern": "^[ -~]+$"},
                        "tone": {"type": "string", "enum": list(TONE_NAMES)},
                    }, "required": ["id", "label", "detail", "tone"], "additionalProperties": False}}},
                "required": ["device_id", "title", "body", "choices"], "additionalProperties": False},
            "annotations": annotations,
        },
        {
            "name": "ccp_publish_notification", "title": "Notify Cody",
            "description": "Publish a real notification or read-only PR/check snapshot from known evidence. PR results require exact head and real check metadata; no merge, approval, retry, comments or logs. Never infer success from Stop.",
            "inputSchema": {"type": "object", "properties": {**common,
                "kind": {"type": "string", "enum": ["notice", "pr_pending", "checks_running", "checks_failed", "checks_passed"], "default": "notice"},
                "pr": {"type": "object", "properties": {
                    "head": {"type": "string", "pattern": "^(?:[0-9a-f]{40}|[0-9a-f]{64})$"},
                    "checks_head": {"type": "string", "pattern": "^(?:[0-9a-f]{40}|[0-9a-f]{64})$"},
                    "complete": {"type": "boolean"}, "current": {"type": "boolean"},
                    "checks": {"type": "array", "maxItems": 256, "items": {
                        "type": "object", "properties": {
                            "name": {"type": "string", "minLength": 1, "maxLength": 256, "pattern": "^[ -~]+$"},
                            "state": {"type": "string", "enum": sorted(CHECK_STATES)},
                        }, "required": ["name", "state"], "additionalProperties": False}},
                }, "required": ["head", "checks_head", "complete", "current", "checks"], "additionalProperties": False}},
                "required": ["device_id", "title", "body"], "additionalProperties": False},
            "annotations": annotations,
        },
        {
            "name": "ccp_poll_request", "title": "Read or acknowledge Cody's reply",
            "description": "Read the owned question, transport and device closure. After receiving answer_id, acknowledge that exact ID before acting. Only recipient_confirmed records a delivered answer. Unavailable or unconfirmed delivery can leave the question open.",
            "inputSchema": {"type": "object", "properties": {**ownership,
                "wait_ms": {"type": "integer", "minimum": 0, "maximum": 15000, "default": 0},
                "acknowledge_answer_id": {"type": "string", "pattern": "^[0-9a-f]{32}$"},
            }, "required": ["request_id", "capability"], "additionalProperties": False},
            "annotations": annotations,
        },
        {
            "name": "ccp_cancel_request", "title": "Cancel an owned Cody request",
            "description": "Explicitly cancel this caller's unresolved semantic question, including one whose transport expired. Recipient-confirmed answers cannot be cancelled.",
            "inputSchema": {"type": "object", "properties": ownership,
                            "required": ["request_id", "capability"], "additionalProperties": False},
            "annotations": annotations,
        },
    ]
