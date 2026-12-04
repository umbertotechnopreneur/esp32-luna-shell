"""Bounded PCM playback queue for the paired Cody."""

from collections import deque
import threading

PENDING, PCM, EOF, FAILED, RESET, SEGMENT_END = range(6)
CHUNK_BYTES = 960
MAX_QUEUED_BYTES = 60 * 16000 * 2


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
