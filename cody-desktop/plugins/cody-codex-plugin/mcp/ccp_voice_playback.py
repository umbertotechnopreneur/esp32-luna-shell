"""Bounded PC-to-device speech and read-only projections for the frozen Codex chat."""

from collections import deque
import hashlib
import threading

from ccp_activity import ACTIVITY_LEASE_SECONDS

PENDING, PCM, EOF, FAILED, RESET, SEGMENT_END = range(6)
CHUNK_BYTES = 960
MAX_QUEUED_BYTES = 60 * 16000 * 2


# activity: Canonical PC hook/telemetry owner.
# thread_id: Chat frozen and authenticated when recording began.
# name: One of the two read-only voice tools.
# Raises ValueError for an unrecognized tool.
def read_voice_tool(activity, thread_id, name):
    if name not in ("read_activity", "read_context"):
        raise ValueError("Unknown Cody voice read")
    state, tech = activity.snapshot_bundle()
    digest = hashlib.sha256(thread_id.encode("ascii")).hexdigest()
    if not thread_id or state["chat"] != digest or tech["chat"] != digest:
        return {"available": False, "reason": "The followed chat changed"}
    age_field = "activityage" if name == "read_activity" else "usageage"
    age = tech[age_field]
    if age == "-" or int(age) >= ACTIVITY_LEASE_SECONDS * 1000:
        return {"available": False, "reason": "No fresh observation for this chat"}
    result = {"available": True, "age_ms": int(age)}
    if name == "read_activity":
        result.update(phase=state["phase"], description=bytes.fromhex(state["description"]).decode("ascii"))
        return result
    if tech["compaction"] == "active" or "-" in (tech["capacity"], tech["used"]):
        return {"available": False, "reason": "Context counters are unavailable or compacting"}
    capacity, used = int(tech["capacity"]), int(tech["used"])
    if capacity <= 0 or used > capacity:
        return {"available": False, "reason": "Last call exceeds the reported context window"}
    result.update(capacity=capacity, last_call=used, free_at_last_call=capacity-used,
                  percent_free_at_last_call=round(100 * (capacity-used) / capacity, 1))
    return result


class VoicePlayback:
    # No parameters. Only acknowledged device pulls advance the logical block cursor.
    def __init__(self):
        self.lock = threading.Lock()
        self.blocks = deque()
        self.tail = bytearray()
        self.index = 0
        self.reset_pending = False
        self.done = False
        self.error = ""

    # pcm: Resampled, interleaved-free signed PCM16 mono at 16 kHz.
    # Raises RuntimeError if backlog exceeds its bound; never drop speech silently.
    def emit(self, pcm):
        if len(pcm) % 2:
            raise ValueError("Incomplete PCM16 sample")
        with self.lock:
            if self.done or self.error:
                return
            if len(self.blocks) * CHUNK_BYTES + len(self.tail) + len(pcm) > MAX_QUEUED_BYTES:
                self.error = "Voice playback backlog exceeded"
                raise RuntimeError(self.error)
            self.tail.extend(pcm)
            end = len(self.tail) // CHUNK_BYTES * CHUNK_BYTES
            self.blocks.extend((PCM, bytes(self.tail[pos:pos + CHUNK_BYTES])) for pos in range(0, end, CHUNK_BYTES))
            del self.tail[:end]

    # No parameters. Caller holds the playback lock; preserve a final short block.
    def _flush(self):
        if self.tail:
            self.blocks.append((PCM, bytes(self.tail)))
            self.tail.clear()

    # No parameters. Boundaries release the physical speaker between Live segments.
    def segment_end(self):
        with self.lock:
            if not self.done and not self.error:
                self._flush()
                if len(self.blocks) >= MAX_QUEUED_BYTES // CHUNK_BYTES:
                    self.error = "Voice playback backlog exceeded"
                elif not self.blocks or self.blocks[-1][0] != SEGMENT_END:
                    self.blocks.append((SEGMENT_END, b""))

    # No parameters. EOF is only published after every queued sample was pulled.
    def finish(self):
        with self.lock:
            self._flush()
            self.done = True

    # reason: Non-secret provider error for the local status view.
    def fail(self, reason):
        with self.lock:
            self.blocks.clear()
            self.tail.clear()
            self.error = reason or "Voice session failed"

    # No parameters. Old in-flight packets are rejected by the device control sequence.
    def clear(self):
        with self.lock:
            self.blocks.clear()
            self.tail.clear()
            self.reset_pending = True

    # index: Zero-based device cursor; transport caches a lost response to the same request.
    # Raises ValueError if the receiver skips or repeats a consumed index with a new request.
    def pull(self, index):
        with self.lock:
            if index != self.index:
                raise ValueError("Voice playback cursor is out of order")
            if self.error:
                return FAILED, b""
            if self.reset_pending:
                self.reset_pending = False
                return RESET, b""
            if self.blocks:
                self.index += 1
                return self.blocks.popleft()
            return (EOF if self.done else PENDING), b""
