"""Bounded voice sessions for an authenticated Cody microphone.

Install requirements-conversation.txt in the plugin interpreter to enable this feature.
Credentials and network connections belong to the PC worker. Receiver methods never wait
for network I/O, backend calls or worker shutdown. Playback callbacks only update
local bounded memory and must never re-enter the conversation lock.
"""

from __future__ import annotations

from functools import partial
from importlib import import_module
import json
import logging
import os
import re
import socket
import threading
import time

from ccp_voice_providers import AskProtocol, LiveHistory, LiveProtocol, VoiceProtocolError
from ccp_voice_transcription import QUESTION_PCM_BYTES, transcribe_question

CHUNK_BYTES = 3200
PCM_BYTES_PER_SECOND = 32000
OPEN_TIMEOUT_SECONDS = 8
SESSION_START_TIMEOUT_SECONDS = 10
ASK_IDLE_TIMEOUT_SECONDS = 45
LIVE_CLOSE_TIMEOUT_SECONDS = 5
LIVE_RETIRE_SECONDS = 0.25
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
        self.generation = self.live_origin = 0
        self.live_end = self.live_read = 0  # Absolute byte offsets in the device microphone stream.
        self.recent_pcm = bytearray()
        self.question = bytearray()
        self.connection_socket = None
        self.close_timer = None
        self.retire_timer = None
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
            end = self.live_end + len(pcm)
            pending = self.pending_bytes + len(pcm) if self.mode == "ask" else max(0, end - self.live_read)
            if pending > self.max_pending or (self.mode == "live" and len(pcm) > LIVE_STARTUP_BYTES):
                self.input_error = ("The spoken question exceeds the audio limit" if self.mode == "ask" else
                                    "The voice network worker could not accept microphone audio in time")
                self.capture_done.set()
                raise RuntimeError(self.input_error)
            if pcm:
                if self.mode == "ask":
                    self.question.extend(pcm)
                else:
                    # This single rolling buffer also owns the short prefix needed when
                    # the authenticated interrupt arrives after its microphone packets.
                    self.recent_pcm.extend(pcm)
                    overflow = len(self.recent_pcm) - LIVE_STARTUP_BYTES
                    if overflow > 0:
                        del self.recent_pcm[:overflow]
                    self.live_end = end
                self.pending_bytes = pending
                self.last_input = time.monotonic()

    # No parameters. Ask commits the recording; Live stops both directions at once.
    # Exceptions: Local playback callback errors propagate to the receiver.
    def finish_input(self):
        with self.lock:
            if self.input_finished:
                return
            self.input_finished = True
            self.capture_done.set()
            if self.mode == "live":
                self.recent_pcm.clear()
                self.pending_bytes = 0
                self.interrupted_at = None
                if self.clear_playback:
                    self.clear_playback()
                if not self.stopped.is_set():
                    # A wedged send cannot service session.close. Abort the transport
                    # if the worker doesn't finish the graceful close in time.
                    self.close_timer = threading.Timer(LIVE_CLOSE_TIMEOUT_SECONDS, self._abort_transport)
                    self.close_timer.daemon = True
                    self.close_timer.start()

    # No parameters. Interrupt socket I/O without waiting on a WebSocket writer lock.
    # Exceptions: A concurrently closed or unconnected socket is already retired.
    def _abort_transport(self):
        with self.lock:
            transport = self.connection_socket
        self._shutdown(transport)

    # transport: Exact socket to retire. A later generation may already own another socket.
    # Exceptions: A concurrently closed or unconnected socket is already retired.
    @staticmethod
    def _shutdown(transport):
        if transport is not None:
            try:
                transport.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass

    # sock: Connected transport passed by the public websockets connection factory.
    # protocol: Negotiated WebSocket protocol object.
    # generation: Provider socket identity selected by the worker.
    # options: ClientConnection options supplied by websockets.
    # Exceptions: Library construction and transport setup failures propagate.
    def _create_connection(self, sock, protocol, *, generation, **options):
        connection = import_module("websockets.sync.client").ClientConnection(sock, protocol, **options)
        with self.lock:
            self.connection_socket = sock
            cancelled = (self.stopped.is_set() or generation != self.generation
                         or (self.mode == "live" and self.input_finished))
        if cancelled:
            self._shutdown(sock)
        return connection

    # played_ms: Duration acknowledged by the device for the currently playing answer.
    # Exceptions: ValueError for invalid duration; local queue callback errors propagate.
    def interrupt(self, played_ms):
        if type(played_ms) is not int or played_ms < 0:
            raise ValueError("Playback duration must be a nonnegative integer")
        if self.mode == "live":
            self.interrupt_live()
            return
        with self.lock:
            self.interrupted_at = played_ms
            if self.clear_playback:
                self.clear_playback()

    # start_sample: Absolute device sample at speech onset. Legacy controls use a 60 ms lookback.
    # Exceptions: ValueError for an invalid sample coordinate. Expired audio is reported explicitly.
    def interrupt_live(self, start_sample=None):
        if start_sample is not None and (type(start_sample) is not int or not 0 <= start_sample <= 5 * 60 * 16000):
            raise ValueError("Invalid Cody microphone sample offset")
        with self.lock:
            if self.stopped.is_set() or self.input_finished:
                return
            if start_sample is None:
                start_sample = max(0, self.live_end // 2 - 960)
            self.live_read = 2 * start_sample
            if self.live_read < self.live_end - len(self.recent_pcm):
                self.input_error = "The microphone audio for this interruption is no longer available"
            self.pending_bytes = max(0, self.live_end - self.live_read)
            self.generation += 1
            self.live_origin = start_sample
            self.max_pending = LIVE_STARTUP_BYTES
            self.ready.clear()
            if self.clear_playback:
                self.clear_playback()
            if self.connection_socket is not None and self.retire_timer is None:
                # Give a healthy session time to finalize. A stalled writer must never
                # retain the microphone cursor past this bounded connection handoff.
                self.retire_timer = threading.Timer(LIVE_RETIRE_SECONDS, self._shutdown, (self.connection_socket,))
                self.retire_timer.daemon = True
                self.retire_timer.start()

    # Exceptions: None. The worker releases the socket asynchronously.
    def close(self):
        with self.lock:
            self.stopped.set()
            self.capture_done.set()
            self.recent_pcm.clear()
            self.question.clear()
            self.pending_bytes = 0
        self._abort_transport()

    # pcm: Provider audio, converted to mono PCM16LE at 16 kHz.
    # generation: Exact Live socket identity, or absent for the single Ask response.
    # Exceptions: Output callback errors propagate to the worker.
    def play(self, pcm, generation=None):
        with self.lock:
            if (pcm and (generation is None or generation == self.generation)
                    and not self.stopped.is_set() and self.interrupted_at is None
                    and not (self.mode == "live" and self.input_finished)):
                self.emit_pcm(pcm)

    # Exceptions: Host callback errors propagate to the worker.
    def clear_output(self):
        with self.lock:
            if (not self.stopped.is_set() and self.clear_playback
                    and not (self.mode == "live" and self.input_finished)):
                self.clear_playback()

    # generation: Current Live connection which observed this speaker boundary.
    # Exceptions: Host callback errors propagate to the worker.
    def turn_done(self, generation=None):
        with self.lock:
            if ((generation is None or generation == self.generation) and not self.stopped.is_set()
                    and not self.input_finished and self.interrupted_at is None and self.on_turn_done):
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
                    pcm, self.question = self.question, bytearray()
                    self.pending_bytes = 0
                    return pcm
                if time.monotonic() - self.last_input > 15:
                    raise VoiceProtocolError("Cody stopped supplying microphone audio")
        return None

    # generation: Only the current generation may advance the retained microphone cursor.
    # Exceptions: VoiceProtocolError if the receiver detected an overflow or abandoned input.
    def _take_input(self, generation):
        with self.lock:
            if generation != self.generation:
                return "retired", None
            if self.stopped.is_set():
                return "", None
            if self.input_error:
                raise VoiceProtocolError(self.input_error)
            if self.interrupted_at is not None:
                played = self.interrupted_at
                self.interrupted_at = None
                return "interrupt", played
            if self.pending_bytes and self.mode == "live":
                offset = self.live_read - (self.live_end - len(self.recent_pcm))
                if offset < 0:
                    raise VoiceProtocolError("Cody microphone replay exceeded its memory limit")
                frame = self.recent_pcm[offset:offset + CHUNK_BYTES]
                self.live_read += len(frame)
                self.pending_bytes -= len(frame)
                if self.pending_bytes <= LIVE_STEADY_BYTES - CHUNK_BYTES:
                    self.max_pending = LIVE_STEADY_BYTES
                return "pcm", frame
            if self.input_finished:
                return "end", None
            if time.monotonic() - self.last_input > 15:
                raise VoiceProtocolError("Cody stopped supplying microphone audio")
            return "", None

    # ws: Worker-owned authenticated socket.
    # protocol: The selected Realtime or Live wire implementation.
    # generation: Immutable connection identity used during receive and upload.
    # Exceptions: Transport, callback and provider protocol errors propagate to _run.
    def _exchange(self, ws, protocol, generation):
        deadline = time.monotonic() + SESSION_START_TIMEOUT_SECONDS
        end_sent = False
        if self.stopped.is_set() or generation != self.generation or (self.mode == "live" and self.input_finished):
            return
        if self.mode == "live":
            protocol.start(ws.send)
        while generation == self.generation and not self.stopped.is_set() and not protocol.done:
            now = time.monotonic()
            if deadline and now >= deadline:
                raise VoiceProtocolError("The voice provider did not respond in time")
            if self.mode == "live":
                protocol.tick(now)
            if protocol.ready and self.mode == "ask":
                action, value = self._take_input(generation)
                if action == "interrupt":
                    protocol.interrupt(ws.send, value)
            elif protocol.ready:
                for _ in range(8):
                    action, value = self._take_input(generation)
                    if self.stopped.is_set() or action == "retired":
                        break
                    if action == "pcm":
                        protocol.feed(ws.send, value)
                    elif action == "end" and not end_sent:
                        end_sent = True
                        protocol.finish(ws.send)
                        deadline = now + LIVE_CLOSE_TIMEOUT_SECONDS
                    else:
                        break
                    if self.stopped.is_set() or protocol.done:
                        break
            if protocol.done or generation != self.generation or self.stopped.is_set():
                break
            try:
                message = ws.recv(timeout=0.015)
            except TimeoutError:
                continue
            if self.stopped.is_set() or generation != self.generation:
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
                with self.lock:
                    if generation == self.generation:
                        self.ready.set()
                deadline = time.monotonic() + ASK_IDLE_TIMEOUT_SECONDS if self.mode == "ask" else None
            elif (self.mode == "ask" and protocol.ready
                  and event.get("type") == "response.output_audio.delta" and event.get("delta")):
                deadline = time.monotonic() + ASK_IDLE_TIMEOUT_SECONDS

    # ws: Superseded connection; output PCM can no longer reach the speaker.
    # protocol: Old Live context. Only final transcript fragments may amend its text history.
    # Exceptions: Transport failures on this old generation are handled by the rotation owner.
    def _retire_live(self, ws, protocol):
        protocol.finish(ws.send)
        deadline = time.monotonic() + LIVE_RETIRE_SECONDS
        while not self.stopped.is_set() and not self.input_finished:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                return
            try:
                event = json.loads(ws.recv(timeout=min(remaining, 0.025)))
            except TimeoutError:
                continue
            kind = event.get("type")
            if kind == "session.closed":
                return
            if kind in ("session.input_transcript.delta", "session.output_transcript.delta"):
                role = "user" if kind == "session.input_transcript.delta" else "assistant"
                protocol.history.append(role, event, protocol.origin)

    # key: Worker-scoped credential, never retained by the device or history.
    # ask: Completed recorded-question protocol, or None for a Live conversation.
    # Exceptions: Connection errors propagate unless the user has already retired that connection.
    def _serve(self, key, ask):
        connect = import_module("websockets.sync.client").connect
        history = LiveHistory()
        transport_log = logging.Logger("cody.voice.private")
        transport_log.disabled = True
        while True:
            with self.lock:
                if self.stopped.is_set() or (ask is None and self.input_finished):
                    return
                if self.input_error:
                    raise VoiceProtocolError(self.input_error)
                generation = self.generation
                protocol = ask or LiveProtocol(self, generation, self.live_origin, history)
            try:
                with connect(protocol.url, additional_headers={"Authorization": "Bearer " + key},
                             compression=None, logger=transport_log, open_timeout=OPEN_TIMEOUT_SECONDS,
                             close_timeout=1, max_size=2 * 1024 * 1024, max_queue=16,
                             create_connection=partial(self._create_connection, generation=generation)) as ws:
                    self._exchange(ws, protocol, generation)
                    if (ask is None and protocol.ready and not protocol.closing and generation != self.generation
                            and not self.stopped.is_set() and not self.input_finished):
                        self._retire_live(ws, protocol)
            except Exception:
                with self.lock:
                    if generation == self.generation and not self.stopped.is_set():
                        if not (self.mode == "live" and self.input_finished and not protocol.ready):
                            raise
            finally:
                with self.lock:
                    self.connection_socket = None
                    if self.retire_timer is not None:
                        self.retire_timer.cancel()
                        self.retire_timer = None
            with self.lock:
                if self.stopped.is_set() or generation == self.generation:
                    return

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
                protocol = None
            self._serve(key, protocol)
        except Exception as exc:
            error = safe_error(exc)
        finally:
            with self.lock:
                cancelled = self.stopped.is_set()
                self.connection_socket = None
                if self.close_timer is not None:
                    self.close_timer.cancel()
                self.stopped.set()
                self.recent_pcm.clear()
                self.question.clear()
                self.pending_bytes = 0
            if not cancelled:
                if error:
                    self.on_error(error)
                elif self.on_done:
                    self.on_done()
