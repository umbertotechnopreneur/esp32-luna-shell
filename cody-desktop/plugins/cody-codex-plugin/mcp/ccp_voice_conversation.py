"""Bounded voice sessions for an authenticated Cody microphone.

Install requirements-conversation.txt in the plugin interpreter to enable this feature.
Credentials and WebSocket state belong to the PC worker. Receiver methods never wait
for network I/O, backend calls or worker shutdown. Playback callbacks only update
local bounded memory and must never re-enter the conversation lock.
"""

from __future__ import annotations

from collections import deque
from importlib import import_module
import json
import logging
import os
import re
import threading
import time

from ccp_voice_providers import AskProtocol, LiveProtocol, VoiceProtocolError
from ccp_voice_transcription import QUESTION_PCM_BYTES, transcribe_question

CHUNK_BYTES = 3200
MAX_PENDING_FRAMES = 2048
PCM_BYTES_PER_SECOND = 32000
OPEN_TIMEOUT_SECONDS = 8
SESSION_START_TIMEOUT_SECONDS = 10
LIVE_STEADY_BYTES = 3 * PCM_BYTES_PER_SECOND
LIVE_STARTUP_BYTES = (OPEN_TIMEOUT_SECONDS + SESSION_START_TIMEOUT_SECONDS) * PCM_BYTES_PER_SECOND


# mode: Explicit user-selected mode, either ask or live.
# Exceptions: None. Missing optional setup is reported without opening a connection.
def readiness_error(mode):
    if mode not in ("ask", "live"):
        return "Unknown Cody voice mode"
    if not os.environ.get("OPENAI_API_KEY", "").strip():
        return "OPENAI_API_KEY is missing from the plugin process"
    try:
        import_module("websockets.sync.client").connect
    except (ImportError, AttributeError):
        return "The plugin interpreter needs websockets from requirements-conversation.txt"
    return ""


# exc: Provider transport exception, possibly containing credentials or a response body.
# Exceptions: None. Only a numeric HTTP status, public error or exception type is exposed.
def safe_error(exc):
    if isinstance(exc, VoiceProtocolError):
        return str(exc)
    status = getattr(getattr(exc, "response", None), "status_code", None)
    if type(status) is int:
        return f"Voice provider connection failed (HTTP {status})"
    return f"Voice conversation failed ({type(exc).__name__})"


class VoiceConversation:
    # mode: ask for one bounded question, live for a continuously streamed conversation.
    # emit_pcm: Enqueue ordered 16 kHz mono PCM16LE for the paired device.
    # on_error: Report a sanitized terminal error from the worker.
    # on_done: Notify the host after successful completion, independently of hardware drain.
    # clear_playback: Bounded local-memory callback that flushes the device output queue.
    # on_turn_done: Release the Live speaker segment on an acoustic boundary or session end.
    # Exceptions: ValueError for unavailable setup; RuntimeError if a worker cannot start.
    def __init__(self, mode, emit_pcm, on_error, *, on_done=None, clear_playback=None, on_turn_done=None):
        error = readiness_error(mode)
        if error:
            raise ValueError(error)
        self.mode = mode
        self.emit_pcm = emit_pcm
        self.on_error = on_error
        self.on_done = on_done
        self.clear_playback = clear_playback
        self.on_turn_done = on_turn_done
        self.lock = threading.Lock()
        self.stopped = threading.Event()
        self.ready = threading.Event()
        self.capture_done = threading.Event()
        self.inbox = deque()
        self.pending_bytes = 0
        self.max_pending = QUESTION_PCM_BYTES if mode == "ask" else LIVE_STARTUP_BYTES
        self.input_finished = False
        self.interrupted_at = None
        self.input_error = ""
        self.last_input = time.monotonic()
        self.worker = threading.Thread(target=self._run, name=f"Cody-voice-{mode}", daemon=True)
        self.worker.start()

    # pcm: A contiguous complete-sample chunk authenticated by the Cody receiver.
    # Exceptions: ValueError for invalid PCM, RuntimeError for a closed or overloaded session.
    def feed_pcm_16k(self, pcm):
        if not isinstance(pcm, (bytes, bytearray, memoryview)) or len(pcm) % 2:
            raise ValueError("Expected whole mono PCM16 samples")
        with self.lock:
            if self.stopped.is_set() or self.input_finished or self.input_error:
                raise RuntimeError("The voice input is closed")
            if self.pending_bytes + len(pcm) > self.max_pending or len(self.inbox) >= MAX_PENDING_FRAMES:
                self.input_error = ("The spoken question exceeds the audio limit" if self.mode == "ask" else
                                    "The voice network worker could not accept microphone audio in time")
                self.capture_done.set()
                raise RuntimeError(self.input_error)
            if pcm:
                self.inbox.append(memoryview(bytes(pcm)))
                self.pending_bytes += len(pcm)
                self.last_input = time.monotonic()

    # Exceptions: None. The worker processes all previously accepted audio before END.
    def finish_input(self):
        with self.lock:
            self.input_finished = True
            self.capture_done.set()

    # played_ms: Duration acknowledged by the device for the currently playing answer.
    # Exceptions: ValueError for invalid duration; local queue callback errors propagate.
    def interrupt(self, played_ms):
        if type(played_ms) is not int or played_ms < 0:
            raise ValueError("Playback duration must be a nonnegative integer")
        with self.lock:
            self.interrupted_at = played_ms
            if self.clear_playback:
                self.clear_playback()

    # Exceptions: None. The worker releases the socket asynchronously.
    def close(self):
        with self.lock:
            self.stopped.set()
            self.capture_done.set()
            self.inbox.clear()
            self.pending_bytes = 0

    # pcm: Provider audio, converted to mono PCM16LE at 16 kHz.
    # Exceptions: Output callback errors propagate to the worker.
    def play(self, pcm):
        with self.lock:
            if pcm and not self.stopped.is_set() and self.interrupted_at is None:
                self.emit_pcm(pcm)

    # Exceptions: Host callback errors propagate to the worker.
    def clear_output(self):
        with self.lock:
            if not self.stopped.is_set() and self.clear_playback:
                self.clear_playback()

    # Exceptions: Host callback errors propagate to the worker.
    def turn_done(self):
        with self.lock:
            if not self.stopped.is_set() and self.interrupted_at is None and self.on_turn_done:
                self.on_turn_done()

    # No parameters. Wait for explicit Send without opening a provider connection.
    # Returns the completed clip or no value on cancellation.
    # Exceptions: VoiceProtocolError for overflow or abandoned microphone input.
    def _capture_question(self):
        while not self.stopped.is_set():
            self.capture_done.wait(1)
            with self.lock:
                if self.stopped.is_set():
                    return None
                if self.input_error:
                    raise VoiceProtocolError(self.input_error)
                if self.input_finished:
                    frames, self.inbox = self.inbox, deque()
                    self.pending_bytes = 0
                    break
                if time.monotonic() - self.last_input > 15:
                    raise VoiceProtocolError("Cody stopped supplying microphone audio")
        else:
            return None
        return b"".join(frames)

    # Exceptions: VoiceProtocolError if the receiver detected an overflow or abandoned input.
    def _take_input(self):
        with self.lock:
            if self.stopped.is_set():
                return "", None
            if self.input_error:
                raise VoiceProtocolError(self.input_error)
            if self.interrupted_at is not None:
                played = self.interrupted_at
                self.interrupted_at = None
                return "interrupt", played
            if self.inbox:
                entry = self.inbox[0]
                frame = entry[:CHUNK_BYTES]
                if len(entry) == len(frame):
                    self.inbox.popleft()
                else:
                    self.inbox[0] = entry[len(frame):]
                self.pending_bytes -= len(frame)
                if self.mode == "live" and self.pending_bytes <= LIVE_STEADY_BYTES - CHUNK_BYTES:
                    self.max_pending = LIVE_STEADY_BYTES
                return "pcm", frame
            if self.input_finished:
                return "end", None
            if time.monotonic() - self.last_input > 15:
                raise VoiceProtocolError("Cody stopped supplying microphone audio")
            return "", None

    # ws: Worker-owned authenticated socket.
    # protocol: The selected Realtime or Live wire implementation.
    # Exceptions: Transport, callback and provider protocol errors propagate to _run.
    def _exchange(self, ws, protocol):
        deadline = time.monotonic() + SESSION_START_TIMEOUT_SECONDS
        end_sent = False
        if self.stopped.is_set():
            return
        if self.mode == "live":
            protocol.start(ws.send)
        while not self.stopped.is_set() and not protocol.done:
            now = time.monotonic()
            if deadline and now >= deadline:
                raise VoiceProtocolError("The voice provider did not respond in time")
            if self.mode == "live":
                protocol.tick(now)
            if protocol.ready and self.mode == "ask":
                action, value = self._take_input()
                if action == "interrupt":
                    protocol.interrupt(ws.send, value)
            elif protocol.ready:
                for _ in range(8):
                    action, value = self._take_input()
                    if self.stopped.is_set():
                        break
                    if action == "interrupt":
                        protocol.interrupt(ws.send, value)
                    elif action == "pcm":
                        protocol.feed(ws.send, value)
                    elif action == "end" and not end_sent:
                        end_sent = True
                        protocol.finish(ws.send)
                        deadline = now + 5
                    else:
                        break
                    if self.stopped.is_set() or protocol.done:
                        break
            if protocol.done or self.stopped.is_set():
                break
            try:
                message = ws.recv(timeout=0.015)
            except TimeoutError:
                continue
            if self.stopped.is_set():
                break
            event = json.loads(message)
            if event.get("type") == "error":
                code = event.get("error", {}).get("code", "")
                label = code if isinstance(code, str) and re.fullmatch(r"[a-z_]{1,64}", code) else "request_error"
                raise VoiceProtocolError(f"Voice provider rejected a request ({label})")
            if self.mode == "ask" and event.get("type") == "session.created":
                protocol.start(ws.send)
            was_ready = protocol.ready
            protocol.handle(ws.send, event)
            if protocol.ready and not was_ready:
                self.ready.set()
                deadline = time.monotonic() + 45 if self.mode == "ask" else None

    # Exceptions: All worker errors become a single sanitized terminal callback.
    def _run(self):
        error = ""
        try:
            if self.stopped.is_set():
                return
            key = os.environ.get("OPENAI_API_KEY", "").strip()
            if not key:
                raise VoiceProtocolError("OPENAI_API_KEY is missing from the plugin process")
            if self.mode == "ask":
                pcm = self._capture_question()
                if pcm is None or self.stopped.is_set():
                    return
                transcript = transcribe_question(pcm, key, self.stopped)
                del pcm
                if self.stopped.is_set():
                    return
                protocol = AskProtocol(self, transcript)
                del transcript
            else:
                protocol = LiveProtocol(self)
            if self.stopped.is_set():
                return
            connect = import_module("websockets.sync.client").connect
            # Per-connection debug logging can include handshake headers and audio messages.
            transport_log = logging.Logger("cody.voice.private")
            transport_log.disabled = True
            with connect(protocol.url, additional_headers={"Authorization": "Bearer " + key},
                         compression=None, logger=transport_log, open_timeout=OPEN_TIMEOUT_SECONDS, close_timeout=1,
                         max_size=2 * 1024 * 1024, max_queue=16) as ws:
                self._exchange(ws, protocol)
                if self.stopped.is_set() and self.mode == "live" and protocol.ready and not protocol.closing:
                    protocol.finish(ws.send)
        except Exception as exc:
            error = safe_error(exc)
        finally:
            with self.lock:
                cancelled = self.stopped.is_set()
                self.stopped.set()
                self.inbox.clear()
                self.pending_bytes = 0
            if not cancelled:
                if error:
                    self.on_error(error)
                elif self.on_done:
                    self.on_done()
