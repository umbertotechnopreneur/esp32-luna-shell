"""Bounded projections served to the round display over authenticated CCP1 requests."""

from __future__ import annotations

import base64
import struct

from ccp_state_registry import LEASE_MS, ZERO, fact_at, token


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


# records: Current immutable records borrowed under the PC registry lock.
# epoch, now_ns: Broker epoch and its receive-time monotonic clock.
# questions: Exact source chats with a pending question owned by this device.
# source: Negotiated source ID, shared with the firmware's bookmark.
# blocked: An admission failure can hide a genuinely active chat from this generation.
# colors: Native session IDs mapped to the Codex project color if known.
def directory(records, epoch: str, now_ns: int, questions: dict, source: str, blocked: bool,
              colors: dict[str, int]) -> str:
    candidates = []
    for (kind, chat_id), row in records.items():
        if kind != "chat":
            continue
        pending = chat_id in questions
        latest = questions.get(chat_id, 0)
        current = fact_at(row, "current_turn").value
        turn = records.get(("turn", current))
        working = False
        if turn is not None and fact_at(row, "lifecycle").value == "open":
            execution = fact_at(turn, "execution")
            evidence = execution.observation
            if (evidence is not None and evidence.origin_epoch == epoch and execution.value == "running"
                    and 0 <= now_ns - evidence.observed_ns <= LEASE_MS * 1_000_000):
                working = True
                latest = max(latest, evidence.observed_ns)
        if pending or working:
            candidates.append((pending, latest, chat_id, row))
    if not candidates and (blocked or questions):
        return pack_page(source, 2)
    candidates.sort(key=lambda item: item[:3], reverse=True)
    rows = []
    for pending, _, identity, chat in candidates[:DIRECTORY_LIMIT]:
        project = fact_at(chat, "project").value
        title = fact_at(chat, "title").value
        color = colors.get(chat.native_id[0], 0)
        rows.append(struct.pack("!QBB", int(identity, 16), pending, color) + _text(project, 64) + _text(title, 96))
    return pack_page(source, 0, total=len(rows), rows=rows)


# records: Current bounded registry containing the explicitly opened chat.
# epoch: Current source epoch for ordering live evidence before retained observations.
# chat_id: Exact selected chat; other chats' events are excluded.
# offset: Requested page position when no stable anchor is supplied.
# anchor: Optional inclusive group identity captured on the displayed activity page.
# source: Authenticated source ID used for row ownership.
def events(records, epoch: str, chat_id: str, offset: int, anchor: str, source: str) -> str:
    if ("chat", chat_id) not in records:
        return pack_page(source, 1)
    groups = []
    for (kind, identity), row in records.items():
        if kind == "tool_call" and row.activity_key:
            turn = records.get(("turn", row.body["turn"]))
            if turn is None or turn.body["chat"] != chat_id:
                continue
            state = fact_at(row, "state")
            definition = records[("tool_definition", row.body["definition"])]
            label = fact_at(row, "activity_label").value or fact_at(definition, "display_label").value
            if label and label.startswith("Tool: "):
                label = label[6:]
            projected = (row.activity_key, 0, {"running": 1, "returned": 2}.get(state.value, 0),
                         row.activity_count, label)
            evidence = state.observation
        elif kind == "turn" and row.body["chat"] == chat_id and "compaction" in row.body:
            evidence = fact_at(row, "compaction").observation
            projected = (token("chat-activity-compaction", row.native_id), 1, 3, 1, "Context compacted")
        else:
            continue
        if evidence is not None:
            # Revisions advance across restarts; a monotonic clock is comparable only within its epoch.
            order = (evidence.origin_epoch == epoch, evidence.revision, evidence.observed_ns, projected[0])
            groups.append((order, projected))
    groups.sort(key=lambda item: item[0], reverse=True)
    if anchor != ZERO:
        position = next((i for i, (_, item) in enumerate(groups) if item[0] == anchor), -1)
        if position < 0:
            return pack_page(source, 1)
        offset += position
    first = min(offset, len(groups))
    page = []
    for _, (identity, kind, state, repeats, label) in groups[first:first + FEED_PAGE_SIZE]:
        page.append(EVENT_ROW.pack(int(identity, 16), kind, state, repeats) + _text(label, 96))
    return pack_page(source, 0, first, len(groups), page)
