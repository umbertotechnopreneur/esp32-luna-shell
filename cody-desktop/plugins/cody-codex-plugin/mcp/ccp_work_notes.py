"""Local, durable Cody work-note inbox and revision-bound PC review tools."""

from __future__ import annotations

import base64
from contextlib import closing, contextmanager
import hashlib
import io
import json
import os
from pathlib import Path
import re
import secrets
import sqlite3
import sys
import threading
import time
import wave

import ccp_work_note_provider as provider


MAX_PCM = 16000 * 2 * 60
MAX_WAV = MAX_PCM + 44
MAX_STORED_BYTES = 64 * 1024 * 1024
LEASE_SECONDS = 180
STAGES = ("queued", "transcribed")
NOTE_ID = r"^[0-9a-f]{12}-[0-9a-f]{32}$"
PUBLIC_FIELDS = "id AS note_id, json_extract(draft, '$.title') AS title, status, revision, created_at, error, blocked, retry_at"
SCHEMA = """
CREATE TABLE IF NOT EXISTS notes (
    seq INTEGER PRIMARY KEY,
    id TEXT UNIQUE NOT NULL, digest TEXT NOT NULL, status TEXT NOT NULL,
    revision INTEGER NOT NULL DEFAULT 1, created_at INTEGER NOT NULL,
    audio BLOB, transcript TEXT, draft TEXT, error TEXT,
    attempts INTEGER NOT NULL DEFAULT 0, blocked INTEGER NOT NULL DEFAULT 0,
    retry_at INTEGER NOT NULL DEFAULT 0, lease TEXT, lease_until INTEGER NOT NULL DEFAULT 0
);
"""


# No parameters: reports only whether note capture and remote processing were opted in.
# Exceptions: None.
def enabled() -> bool:
    return os.environ.get("CODY_WORK_NOTES") == "1"


# No parameters: all mutation tools use an exact revision returned by the local note store.
# Exceptions: None.
def note_tool_definitions() -> list[dict]:
    identity = {"note_id": {"type": "string", "pattern": NOTE_ID}}
    revision = {**identity, "revision": {"type": "integer", "minimum": 1}}
    options = (
        ("list", "List local work notes by creation order. Returns metadata and a paging cursor.",
         {"before": {"type": "integer", "minimum": 1}, "limit": {"type": "integer", "minimum": 1, "maximum": 50}}, []),
        ("read", "Read one private work note, its transcript, review draft and processing status.", identity, ["note_id"]),
        ("edit", "Correct a transcript or replace its title, summary and actions as a complete draft. "
         "A changed transcript without a replacement draft queues fresh summarization. "
         "Use regenerate to request a new summary without changing the transcript. Keep evidence verbatim.",
         {**revision, "draft": provider.DRAFT_SCHEMA, "transcript": {"type": "string", "maxLength": provider.MAX_TRANSCRIPT},
          "regenerate": {"type": "boolean"}},
         ["note_id", "revision"]),
        ("confirm", "Save the approved revision locally, optionally including final transcript and draft edits. Requires explicit user approval.",
         {**revision, "transcript": {"type": "string"}, "draft": provider.DRAFT_SCHEMA}, ["note_id", "revision"]),
        ("discard", "Discard the selected local note and its content after explicit user request.",
         revision, ["note_id", "revision"]),
        ("retry", "Retry a failed processing stage after user request. An unconfirmed request may have been billed.",
         revision, ["note_id", "revision"]),
    )
    return [{"name": "ccp_work_note_" + name, "description": description, "inputSchema": {
        "type": "object", "properties": properties, "required": required, "additionalProperties": False,
    }} for name, description, properties, required in options]


class WorkNotesService:
    # runtime_dir: Existing per-user CCP runtime storage owner.
    # is_enabled: Callable providing the current capture and processing preference.
    # Exceptions: None; no storage or network is opened by construction.
    def __init__(self, runtime_dir: Path, is_enabled=enabled):
        self.database = Path(runtime_dir) / "work-notes" / "inbox.sqlite3"
        self.stop = threading.Event()
        self.wake = threading.Event()
        self.worker = None
        self.worker_error = None

        self.enabled = is_enabled

    # No parameters: start at most one background worker in this broker.
    # Raises RuntimeError if thread startup fails.
    def start(self):
        if self.enabled() and self.worker is None:
            self.stop.clear()
            self.worker = threading.Thread(target=self._run, name="CCP-work-notes", daemon=True)
            self.worker.start()

    # No parameters: stop admitting background work, allowing a current bounded HTTP operation to finish.
    # Raises RuntimeError if the worker does not retire before its deadline.
    def close(self):
        self.stop.set()
        self.wake.set()
        if self.worker is not None:
            self.worker.join(35)
            if self.worker.is_alive():
                raise RuntimeError("Work note worker did not retire within its deadline")
            self.worker = None

    # write: Acquire a write transaction before reading state for a mutation.
    # Raises RuntimeError for a SQLite failure or OSError when private storage is unavailable.
    @contextmanager
    def _transaction(self, write=False):
        self.database.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
        try:
            with closing(sqlite3.connect(self.database, timeout=5)) as database:
                database.row_factory = sqlite3.Row
                database.execute("PRAGMA secure_delete=ON")
                database.execute(SCHEMA)
                database.execute("CREATE TABLE IF NOT EXISTS original_transcripts(note_id TEXT PRIMARY KEY, transcript TEXT NOT NULL)")
                database.execute("CREATE TABLE IF NOT EXISTS note_approvals(note_id TEXT PRIMARY KEY, digest TEXT NOT NULL)")
                with database:
                    database.execute("BEGIN IMMEDIATE" if write else "BEGIN")
                    yield database
        except sqlite3.Error as error:
            raise RuntimeError("Work note storage failed: " + str(error)) from error

    # device_id: Authenticated Cody device ID in lowercase hexadecimal.
    # recording_id: Stable 16-byte capture identity in lowercase hexadecimal.
    # pcm: Complete bounded mono PCM16 little-endian capture at 16 kHz.
    # Raises ValueError for invalid capture data; SQLite failures preserve the prior inbox state.
    def accept_pcm(self, device_id: str, recording_id: str, pcm: bytes) -> dict:
        if not pcm or len(pcm) > MAX_PCM or len(pcm) % 2:
            raise ValueError("Work note PCM is empty, incomplete or longer than 60 seconds")
        with io.BytesIO() as stream:
            with wave.open(stream, "wb") as output:
                output.setparams((1, 2, 16000, 0, "NONE", "not compressed"))
                output.writeframes(pcm)
            return self._save(device_id, recording_id, stream.getvalue())

    # device_id: Authenticated Cody device ID.
    # recording_id: Stable capture identity.
    # path: Final local WAV written by the audio receiver.
    # Raises OSError, ValueError, wave.Error or EOFError on invalid input; callers own the source path.
    def accept_wav(self, device_id: str, recording_id: str, path: Path) -> dict:
        with Path(path).open("rb") as source:
            data = source.read(MAX_WAV + 1)
        if len(data) > MAX_WAV:
            raise ValueError("Work note WAV exceeds the 60-second capture limit")
        with wave.open(io.BytesIO(data), "rb") as audio:
            if (audio.getframerate(), audio.getsampwidth(), audio.getnchannels(), audio.getcomptype()) != (16000, 2, 1, "NONE"):
                raise ValueError("Work note WAV must use uncompressed 16 kHz mono PCM16")
            frames = audio.getnframes()
            pcm = audio.readframes(frames)
            if len(pcm) != frames * 2:
                raise ValueError("Work note WAV is incomplete")
        return self.accept_pcm(device_id, recording_id, pcm)

    # device_id: Authenticated Cody device ID.
    # recording_id: Stable identity, shared across transport retries.
    # audio: Canonical WAV owned by the private inbox once this transaction commits.
    # Raises ValueError for invalid or conflicting identity and RuntimeError for capacity/opt-in failures.
    def _save(self, device_id: str, recording_id: str, audio: bytes) -> dict:
        if not self.enabled():
            raise RuntimeError("Work notes are disabled")
        note_id = f"{device_id}-{recording_id}"
        if not re.fullmatch(NOTE_ID, note_id):
            raise ValueError("Work note recording identity is invalid")
        digest = hashlib.sha256(audio).hexdigest()
        with self._transaction(write=True) as database:
            existing = database.execute("SELECT digest FROM notes WHERE id=?", (note_id,)).fetchone()
            if existing is not None:
                if existing["digest"] != digest:
                    raise ValueError("Work note recording identity has conflicting audio")
            else:
                count, size = database.execute(
                    "SELECT COUNT(*), COALESCE(SUM(length(audio)),0) FROM notes WHERE status != 'discarded'"
                ).fetchone()
                if count >= 1024 or size + len(audio) > MAX_STORED_BYTES:
                    raise RuntimeError("Work note inbox is full; review or discard notes on the PC")
                database.execute(
                    "INSERT INTO notes(id,digest,status,created_at,audio) VALUES(?,?,'queued',?,?)",
                    (note_id, digest, int(time.time()), audio),
                )
            receipt = dict(database.execute(
                "SELECT id AS note_id,status,revision FROM notes WHERE id=?", (note_id,)
            ).fetchone())
        self.wake.set()
        return receipt

    # No parameters: coverage is one bounded paid stage per durable claim.
    # Raises sqlite3.Error or OSError when the local work queue is unavailable.
    def _claim(self):
        now = int(time.time())
        with self._transaction(write=True) as database:
            # A crashed process may have transmitted its request. Require manual retry before resending.
            database.execute(
                "UPDATE notes SET blocked=1, lease=NULL, lease_until=0, revision=revision+1,"
                " error='Provider outcome unconfirmed after broker interruption; review before retry' "
                "WHERE lease IS NOT NULL AND lease_until<=?", (now,),
            )
            row = database.execute(
                "SELECT id,status,attempts,audio,transcript FROM notes WHERE status IN ('queued','transcribed') "
                "AND lease IS NULL AND blocked=0 AND retry_at<=? ORDER BY seq LIMIT 1", (now,),
            ).fetchone()
            if row is None:
                return None
            claim = secrets.token_hex(16)
            database.execute("UPDATE notes SET lease=?,lease_until=? WHERE id=?", (claim, now + LEASE_SECONDS, row["id"]))
            return row, claim

    # row: Claimed capture or completed transcription.
    # claim: Unique lease token; edits and dismissal invalidate stale completions.
    # Raises sqlite3.Error or OSError if completed results cannot be committed.
    def _process(self, row, claim):
        note_id = row["id"]
        try:
            if row["status"] == "queued":
                values = ("transcribed", provider.transcribe(row["audio"]), None)
            else:
                values = ("review", row["transcript"], json.dumps(provider.summarize(row["transcript"]), ensure_ascii=False))
        except provider.ProviderError as error:
            delay = error.retry_after
            retry_at = 0 if delay is None else int(time.time()) + max(delay, min(300, 5 * 2 ** min(6, row["attempts"])))
            with self._transaction(write=True) as database:
                database.execute(
                    "UPDATE notes SET error=?, blocked=?,retry_at=?,attempts=attempts+1,lease=NULL,lease_until=0,"
                    " revision=revision+1 WHERE id=? AND lease=?",
                    (str(error), int(delay is None), retry_at, note_id, claim),
                )
            return
        with self._transaction(write=True) as database:
            database.execute(
                "UPDATE notes SET status=?,transcript=?,draft=?,error=NULL,blocked=0,retry_at=0,attempts=0,"
                " lease=NULL,lease_until=0, revision=revision+1 WHERE id=? AND lease=?",
                (*values, note_id, claim),
            )

    # No parameters: background errors remain visible without exposing audio, transcripts, or credentials.
    # Exceptions: expected transport and local storage failures are reported to inbox readers.
    def _run(self):
        while not self.stop.is_set():
            try:
                if self.enabled() and self.database.exists():
                    job = self._claim()
                    if job:
                        self._process(*job)
                        self.worker_error = None
                        continue
                self.worker_error = None
            except (OSError, sqlite3.Error, RuntimeError, ValueError) as error:
                message = "Work note worker failed: " + type(error).__name__
                if message != self.worker_error:
                    print(message, file=sys.stderr, flush=True)
                self.worker_error = message
            self.wake.wait(5)
            self.wake.clear()

    # arguments: Exact local-only request with one validated note identity.
    # Raises ValueError if the source was removed or does not exist; local storage errors propagate.
    def original_audio(self, arguments: dict) -> dict:
        if not isinstance(arguments, dict) or set(arguments) != {"note_id"}:
            raise ValueError("Original audio requires one work note identity")
        note_id = arguments["note_id"]
        if not isinstance(note_id, str) or not re.fullmatch(NOTE_ID, note_id):
            raise ValueError("Invalid work note identity")
        if not self.database.exists():
            raise ValueError("Unknown work note")
        with self._transaction() as database:
            row = database.execute("SELECT audio FROM notes WHERE id=?", (note_id,)).fetchone()
        if row is None or row["audio"] is None:
            raise ValueError("Original audio is no longer available for this note")
        audio = row["audio"]
        if not isinstance(audio, bytes) or not 44 < len(audio) <= MAX_WAV:
            raise RuntimeError("Stored work note audio is invalid")
        return {"wav": base64.b64encode(audio).decode("ascii")}

    # name: Exact advertised MCP tool name.
    # arguments: Schema-conforming MCP arguments; validated again at this public seam.
    # Raises ValueError for unknown tools, stale edits or malformed arguments; storage errors propagate.
    def run_tool(self, name: str, arguments: dict) -> dict:
        catalog = {item["name"]: item["inputSchema"] for item in note_tool_definitions()}
        if name not in catalog or not isinstance(arguments, dict):
            raise ValueError("Invalid work note tool or arguments")
        schema = catalog[name]
        if set(arguments) - schema["properties"].keys() or set(schema["required"]) - arguments.keys():
            raise ValueError("Invalid work note tool arguments")
        operation = name.removeprefix("ccp_work_note_")
        if operation == "list":
            return self._list(arguments)
        note_id = arguments["note_id"]
        if not isinstance(note_id, str) or not re.fullmatch(NOTE_ID, note_id):
            raise ValueError("Invalid work note identity")
        if not self.database.exists():
            raise ValueError("Unknown work note")
        with self._transaction(write=operation != "read") as database:
            row = database.execute(
                "SELECT " + PUBLIC_FIELDS +
                ",transcript,draft,lease,audio IS NOT NULL AS recorded_audio FROM notes WHERE id=?", (note_id,)
            ).fetchone()
            if row is None:
                raise ValueError("Unknown work note")
            if operation == "read":
                result = dict(row)
                result["processing"] = bool(result.pop("lease"))
                result["recorded_audio"] = bool(result["recorded_audio"])
                original = database.execute("SELECT transcript FROM original_transcripts WHERE note_id=?", (note_id,)).fetchone()
                result["original_transcript"] = original["transcript"] if original else result["transcript"]
                if result["draft"] is not None:
                    result["draft"] = json.loads(result["draft"])
                return result
            revision = arguments["revision"]
            if type(revision) is not int or revision < 1:
                raise ValueError("Work note revision must be a positive integer")
            if operation == "confirm":
                # A receipt binds a retry to its original revision and reviewed fields.
                fingerprint = hashlib.sha256(
                    json.dumps(arguments, sort_keys=True, separators=(",", ":")).encode("ascii")
                ).hexdigest()
                if row["status"] == "confirmed":
                    receipt = database.execute("SELECT digest FROM note_approvals WHERE note_id=?", (note_id,)).fetchone()
                    if receipt is not None and receipt["digest"] == fingerprint:
                        return {"note_id": note_id, "status": "confirmed", "revision": row["revision"]}
                    raise ValueError("The work note was already approved with a different request; read the current revision")
            if operation == "discard" and row["status"] == "discarded" and revision in (row["revision"], row["revision"] - 1):
                return {"note_id": note_id, "status": "discarded", "revision": row["revision"]}
            if revision != row["revision"]:
                raise ValueError("The work note changed; read the current revision before editing")
            if operation == "discard":
                database.execute("DELETE FROM original_transcripts WHERE note_id=?", (note_id,))
                database.execute("DELETE FROM note_approvals WHERE note_id=?", (note_id,))
                database.execute(
                    "UPDATE notes SET status='discarded',audio=NULL,transcript=NULL,draft=NULL,error=NULL,"
                    "blocked=0,lease=NULL,lease_until=0,retry_at=0,revision=revision+1 WHERE id=?", (note_id,),
                )
            elif operation == "retry":
                if row["status"] not in STAGES or row["lease"] or not row["error"]:
                    raise ValueError("Only a failed or deferred processing stage can be retried")
                database.execute("UPDATE notes SET blocked=0,retry_at=0,error=NULL,attempts=0,revision=revision+1 WHERE id=?", (note_id,))
            elif operation == "edit":
                self._edit(database, row, arguments)
            elif operation == "confirm":
                if row["status"] != "review":
                    raise ValueError("Only a work note awaiting review can be confirmed")
                if "transcript" in arguments and "draft" not in arguments:
                    raise ValueError("Approval with a corrected transcript requires a reviewed draft")
                if "draft" in arguments:
                    self._edit(database, row, arguments)
                    database.execute("UPDATE notes SET status='confirmed',audio=NULL WHERE id=?", (note_id,))
                else:
                    database.execute("UPDATE notes SET status='confirmed',audio=NULL,revision=revision+1 WHERE id=?", (note_id,))
                database.execute("INSERT INTO note_approvals(note_id,digest) VALUES(?,?)", (note_id, fingerprint))
            result = dict(database.execute("SELECT id AS note_id,status,revision FROM notes WHERE id=?", (note_id,)).fetchone())
        if operation in ("retry", "edit"):
            self.wake.set()
        return result

    # database: Write transaction serializing this revision and its source copy.
    # row: Note with the revision the caller actually reviewed.
    # arguments: Corrected transcript, complete replacement draft, or explicit regeneration.
    # Raises ValueError when the source is unavailable or quoted actions contradict the correction.
    def _edit(self, database, row, arguments):
        if row["status"] not in ("review", "transcribed") or not row["transcript"]:
            raise ValueError("Only a transcribed work note awaiting a draft or review can be edited")
        regenerate = arguments.get("regenerate", False)
        if type(regenerate) is not bool or regenerate and "draft" in arguments:
            raise ValueError("Regeneration and a replacement draft are mutually exclusive")
        if "transcript" not in arguments and "draft" not in arguments and not regenerate:
            raise ValueError("Work note edit requires a transcript, a draft, or regeneration")
        if regenerate and row["lease"]:
            raise ValueError("Wait for the current work note processing to finish")
        transcript = provider.checked_text(arguments["transcript"], provider.MAX_TRANSCRIPT) if "transcript" in arguments else row["transcript"]
        changed = transcript != row["transcript"]
        draft = provider.validate_draft(arguments["draft"], transcript) if "draft" in arguments else None
        if not changed and draft is None and not regenerate:
            return
        if changed:
            database.execute("INSERT OR IGNORE INTO original_transcripts(note_id,transcript) VALUES(?,?)",
                             (row["note_id"], row["transcript"]))
        # Supersede any request already in flight against the old text. Its result cannot publish.
        database.execute(
            "UPDATE notes SET transcript=?,draft=?,status=?,error=NULL,blocked=0,attempts=0,retry_at=0,"
            "lease=NULL,lease_until=0,revision=revision+1 WHERE id=?",
            (transcript, json.dumps(draft, ensure_ascii=False) if draft else None,
             "review" if draft else "transcribed", row["note_id"]),
        )

    # arguments: Optional exclusive creation-order cursor and bounded page length.
    # Raises ValueError for invalid limits or cursors; SQLite errors propagate.
    def _list(self, arguments: dict) -> dict:
        limit = arguments.get("limit", 20)
        before = arguments.get("before", 2**63 - 1)
        if type(limit) is not int or not 1 <= limit <= 50 or type(before) is not int or not 1 <= before < 2**63:
            raise ValueError("Invalid work note limit or cursor")
        rows = []
        if self.database.exists():
            with self._transaction() as database:
                rows = database.execute(
                    "SELECT seq," + PUBLIC_FIELDS + " FROM notes WHERE seq<? AND status!='discarded' ORDER BY seq DESC LIMIT ?",
                    (before, limit + 1),
                ).fetchall()
        return {"enabled": self.enabled(), "worker_error": self.worker_error,
                "notes": [{key: row[key] for key in row.keys() if key != "seq"} for row in rows[:limit]],
                "next_before": rows[limit-1]["seq"] if len(rows) > limit else None}
