"""Bounded projections served to the round display over authenticated CCP1 requests."""

from __future__ import annotations

import base64
import struct
from dataclasses import dataclass

from ccp_state_registry import Fact, LEASE_MS, ZERO, fact_at, token


DIRECTORY_LIMIT = 5
FEED_PAGE_SIZE = 3
PAGE_HEADER = struct.Struct("!BBHHBQ")
EVENT_ROW = struct.Struct("!QBBH")


# text: Optional validated printable ASCII display string.
# limit: Maximum byte length of its preview, including an ellipsis when needed.
def _text(text: str | None, limit: int) -> bytes:
    value = (text or "").encode("ascii")
    if len(value) > limit:
        value = value[:limit - 3].rstrip() + b"..."
    return bytes((len(value),)) + value


# source: State-v1 source identity owning the row and bookmark tokens.
# status: Available, missing row/anchor or unavailable source.
# first, total: Exact first visible index and total selectable rows.
# rows: Complete bounded binary rows for this single datagram.
def pack_page(source: str, status: int, first: int = 0, total: int = 0, rows: tuple = ()) -> str:
    body = PAGE_HEADER.pack(1, status, first, total, len(rows), int(source, 16)) + b"".join(rows)
    return base64.urlsafe_b64encode(body).rstrip(b"=").decode("ascii")


@dataclass(frozen=True)
class ChatObservation:
    native_id: str
    observed_ns: int
    active: bool
    project: str
    title: str


@dataclass(frozen=True)
class Group:
    identity: str
    kind: int
    state: int
    count: int
    label: str
    current_epoch: bool
    order: int

    def priority(self):
        return self.current_epoch, self.order, self.identity


# records: Current immutable records borrowed under the PC registry lock.
# epoch, now_ns: Broker epoch and its receive-time monotonic clock.
# questions: Exact source chats with a pending question owned by this device.
# source: Negotiated source ID, shared with the firmware's bookmark.
# blocked: An admission failure can hide an active chat when neither owner has a live observation.
# colors: Native session IDs mapped to the Codex project color if known.
# observed: Actual current-process hooks retained by the activity owner, including stops.
def directory(records, epoch: str, now_ns: int, questions: dict, source: str, blocked: bool,
              colors: dict[str, int], observed: dict[str, ChatObservation]) -> str:
    facts = {}
    for (kind, chat_id), row in records.items():
        if kind != "chat":
            continue
        turn = records.get(("turn", fact_at(row, "current_turn").value))
        active = False
        stamp = 0
        if turn is not None and fact_at(row, "lifecycle").value == "open":
            execution = fact_at(turn, "execution")
            ev = execution.observation
            if ev is not None and ev.origin_epoch == epoch and execution.value == "running":
                stamp = ev.observed_ns
                active = 0 <= now_ns - stamp <= LEASE_MS * 1_000_000
        facts[chat_id] = ChatObservation(row.native_id[0], stamp, active,
            row.body.get("project", Fact()).value or "", fact_at(row, "title").value or "")
    # The hook owner accepts real turns independently of the durable registry's capacity.
    # Its explicit Stop/Interrupt also prevents a stale running record from reopening the row.
    facts.update(observed)
    candidates = [(identity, item) for identity, item in facts.items() if item.active or identity in questions]
    if not candidates and (blocked or questions):
        return pack_page(source, 2)
    candidates.sort(key=lambda pair: (pair[0] in questions,
        max(questions.get(pair[0], 0), pair[1].observed_ns), pair[0]), reverse=True)
    rows = []
    for identity, chat in candidates[:DIRECTORY_LIMIT]:
        color = colors.get(chat.native_id, 0)
        rows.append(struct.pack("!QBB", int(identity, 16), identity in questions, color)
                    + _text(chat.project, 64) + _text(chat.title, 96))
    return pack_page(source, 0, total=len(rows), rows=rows)


# session: The exact originating activity owner, borrowed only while its lock is held.
# Returns grouped call boundaries from the current turn and its last completed compaction.
def observed_groups(session) -> tuple[Group, ...]:
    if not session.turn_id:
        return ()
    native = (session.session_id, session.turn_id)
    turn = token("turn", native)
    calls = {}
    for call in session.tool_calls.values():
        calls.setdefault(call.tool_name, []).append(call)
    groups = []
    for name, members in calls.items():
        recent = max(members, key=lambda item: (item.finished_ns or item.started_ns, item.tool_use_id))
        identity = token("chat-activity-call", (turn, token("tool_definition", (name,))))
        label = recent.display_label.removeprefix("Tool: ")
        groups.append(Group(identity, 0, 2 if recent.finished_ns is not None else 1, len(members),
                            label, True, recent.finished_ns or recent.started_ns))
    if session.compact_last_event == "PostCompact" and session.compact_observed_at > 0:
        groups.append(Group(token("chat-activity-compaction", native), 1, 3, 1, "Context compacted",
                            True, int(session.compact_observed_at * 1_000_000_000)))
    return tuple(groups)


# records: Current bounded registry containing the explicitly opened chat.
# epoch: Current source epoch for ordering live evidence before retained observations.
# chat_id: Exact selected chat; other chats' events are excluded.
# offset: Requested page position when no stable anchor is supplied.
# anchor: Optional inclusive group identity captured on the displayed activity page.
# source: Authenticated source ID used for row ownership.
# observed: Latest genuine groups from this chat's active turn, or None when unknown to the hook owner.
def events(records, epoch: str, chat_id: str, offset: int, anchor: str, source: str,
           observed: tuple[Group, ...] | None) -> str:
    if ("chat", chat_id) not in records and observed is None:
        return pack_page(source, 1)
    merged = {}
    for (kind, _), row in records.items():
        if kind == "tool_call" and row.activity_key:
            turn = records.get(("turn", row.body["turn"]))
            if turn is None or turn.body["chat"] != chat_id:
                continue
            state = fact_at(row, "state")
            definition = records[("tool_definition", row.body["definition"])]
            label = row.body.get("activity_label", Fact()).value or fact_at(definition, "display_label").value
            fields = (row.activity_key, 0, {"running": 1, "returned": 2}.get(state.value, 0),
                      row.activity_count, (label or "").removeprefix("Tool: "))
            ev = state.observation
        elif kind == "turn" and row.body["chat"] == chat_id and "compaction" in row.body:
            ev = fact_at(row, "compaction").observation
            fields = (token("chat-activity-compaction", row.native_id), 1, 3, 1, "Context compacted")
        else:
            continue
        if ev is not None:
            current = ev.origin_epoch == epoch
            group = Group(*fields, current, ev.observed_ns if current else ev.revision)
            merged[group.identity] = group
    for group in observed or ():
        earlier = merged.get(group.identity)
        if earlier is None or group.priority() > earlier.priority():
            merged[group.identity] = group
    ordered = sorted(merged.values(), key=Group.priority, reverse=True)
    if anchor != ZERO:
        position = next((i for i, item in enumerate(ordered) if item.identity == anchor), -1)
        if position < 0:
            return pack_page(source, 1)
        offset += position
    first = min(offset, len(ordered))
    page = [EVENT_ROW.pack(int(row.identity, 16), row.kind, row.state, row.count) + _text(row.label, 96)
            for row in ordered[first:first + FEED_PAGE_SIZE]]
    return pack_page(source, 0, first, len(ordered), page)
