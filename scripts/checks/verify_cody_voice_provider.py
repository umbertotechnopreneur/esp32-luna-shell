"""Offline contract checks for the voice worker, provider messages and PCM rates."""

import base64
import io
import json
import os
from pathlib import Path
from queue import Empty, Queue
import socket
import struct
import sys
import threading
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch
import wave

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "cody-device/simulator/windows"))
from cody_external_peer import external_peer_root
sys.path.insert(0, str(external_peer_root() / "mcp"))

import ccp_voice_conversation as conversation
import ccp_voice_playback as playback
from ccp_voice_pcm import PcmRateConverter
from ccp_voice_providers import AskProtocol, LiveProtocol, VoiceProtocolError
import ccp_voice_transcription as transcription


class FakeWebSocket:
    """In-memory provider peer with the sync WebSocket operations used by the worker."""

    # Exceptions: None.
    def __init__(self):
        self.outgoing = Queue()
        self.incoming = Queue()
        self.closed = threading.Event()

    # Exceptions: None.
    def __enter__(self):
        return self

    # details: Context-manager exception details.
    # Exceptions: None.
    def __exit__(self, *details):
        self.closed.set()

    # payload: Text WebSocket frame emitted by the worker.
    # Exceptions: ValueError for invalid JSON.
    def send(self, payload):
        self.outgoing.put(json.loads(payload))

    # timeout: Worker receive deadline.
    # Exceptions: TimeoutError matches the public WebSocket client contract.
    def recv(self, timeout):
        try:
            return json.dumps(self.incoming.get(timeout=timeout))
        except Empty:
            raise TimeoutError from None

    # kind: Expected next event type on the wire.
    # Exceptions: AssertionError when an event is missing or out of order.
    def expect(self, kind):
        event = self.outgoing.get(timeout=2)
        if event.pop("type") != kind:
            raise AssertionError(f"Unexpected voice event while waiting for {kind}: {event}")
        if not event.pop("event_id"):
            raise AssertionError("Missing voice event identifier")
        return event


class ProviderChecks(unittest.TestCase):
    # Exceptions: None. Every worker uses an isolated synthetic environment and transport.
    def setUp(self):
        self.ws = FakeWebSocket()
        self.connect = Mock(return_value=self.ws)
        self.importer = patch.object(conversation, "import_module", return_value=SimpleNamespace(connect=self.connect))
        self.importer.start()
        self.addCleanup(self.importer.stop)
        settings = patch.dict(os.environ, {"OPENAI_API_KEY": "synthetic-offline-token"}, clear=True)
        settings.start()
        self.addCleanup(settings.stop)
        self.transcript = "Tell me why the sky is blue."
        transcriber = patch.object(conversation, "transcribe_question", return_value=self.transcript)
        self.transcribe = transcriber.start()
        self.addCleanup(transcriber.stop)
        self.audio = []
        self.errors = []
        self.clear = Mock()
        self.segments = Mock()
        self.finished = threading.Event()

    # mode: Supported conversation mode.
    # Exceptions: Startup errors propagate to the check.
    def start(self, mode):
        instance = conversation.VoiceConversation(mode, self.audio.append, self.errors.append,
                                                   on_done=self.finished.set, clear_playback=self.clear,
                                                   on_turn_done=self.segments)
        self.addCleanup(instance.worker.join, 2)
        self.addCleanup(instance.close)
        return instance

    # Exceptions: AssertionError on incorrect setup checks or unexpected connection attempts.
    def test_readiness_never_connects(self):
        self.assertEqual(conversation.readiness_error("live"), "")
        with self.assertRaisesRegex(ValueError, "Unknown Cody voice mode"):
            self.start("invalid")
        with patch.dict(os.environ, {"OPENAI_API_KEY": ""}):
            self.assertIn("OPENAI_API_KEY", conversation.readiness_error("ask"))
        with patch.object(conversation, "import_module", side_effect=ImportError):
            self.assertIn("requirements-conversation.txt", conversation.readiness_error("live"))
        self.connect.assert_not_called()

    # No parameters. Verifies capture, transcription and a single audio reply in order.
    # Raises AssertionError if live audio or a tool request is sent in the batch workflow.
    def test_ask_transcribes_only_after_send_and_plays_one_answer(self):
        instance = self.start("ask")
        pcm = b"\x01\x00" * 1600
        instance.feed_pcm_16k(pcm)
        self.transcribe.assert_not_called()
        self.connect.assert_not_called()
        instance.finish_input()
        self.ws.incoming.put({"type": "session.created"})
        session = self.ws.expect("session.update")["session"]
        self.transcribe.assert_called_once_with(pcm, "synthetic-offline-token", instance.stopped)
        self.assertEqual(session["audio"]["output"]["format"], {"type": "audio/pcm", "rate": 24000})
        self.assertNotIn("input", session["audio"])
        self.assertNotIn("tools", session)
        self.ws.incoming.put({"type": "session.updated"})
        item = self.ws.expect("conversation.item.create")["item"]
        self.assertEqual(item, {"type": "message", "role": "user",
                               "content": [{"type": "input_text", "text": self.transcript}]})
        self.assertEqual(self.ws.expect("response.create")["response"],
                         {"tool_choice": "none", "output_modalities": ["audio"]})
        self.ws.incoming.put({"type": "response.output_audio.delta", "item_id": "s1", "content_index": 0,
                              "delta": base64.b64encode(b"\x01\x00" * 2400).decode()})
        self.ws.incoming.put({"type": "response.done", "response": {"status": "completed", "output": []}})
        self.assertTrue(self.finished.wait(2))
        self.assertEqual(len(b"".join(self.audio)), 3200)
        self.assertFalse(self.errors)
        self.assertTrue(self.ws.outgoing.empty())
        self.connect.assert_called_once()

    # No parameters. Exercises the actual HTTP multipart boundary without a live request.
    # Raises AssertionError if PCM bytes, validation, or the selected API contract differ.
    def test_transcription_sends_only_a_bounded_mono_wav(self):
        pcm = b"\x46\x00" * 1600
        connection = Mock()
        response = connection.getresponse.return_value
        response.status = 200
        response.read.return_value = b'{"text":"A spoken question"}'
        stopped = threading.Event()
        with patch.object(transcription, "TranscriptionConnection", return_value=connection) as factory:
            self.assertEqual(transcription.transcribe_question(pcm, "test-only", stopped),
                             "A spoken question")
            with self.assertRaisesRegex(VoiceProtocolError, "at least 100 ms"):
                transcription.transcribe_question(pcm[:4], "test-only", stopped)
        factory.assert_called_once_with(stopped)
        response.close.assert_called_once_with()
        request = connection.request.call_args
        self.assertEqual(request.args, ("POST", "/v1/audio/transcriptions"))
        self.assertIn(b"\r\n\r\ngpt-transcribe\r\n", request.kwargs["body"])
        data = request.kwargs["body"].split(b"Content-Type: audio/wav\r\n\r\n")[1]
        with wave.open(io.BytesIO(data), "rb") as wav:
            self.assertEqual((wav.getnchannels(), wav.getsampwidth(), wav.getframerate()), (1, 2, 16000))
            self.assertEqual(wav.readframes(wav.getnframes()), pcm)
        connection.close_wire.assert_called_once_with()

    # No parameters. Both cancellation windows avoid a Realtime request.
    # Raises AssertionError if a stopped session still transcribes or creates a reply.
    def test_stop_during_recording_or_transcription(self):
        instance = self.start("ask")
        pcm = b"\x46\x00" * 1600
        instance.feed_pcm_16k(pcm)
        instance.close()
        instance.worker.join(2)
        self.assertFalse(instance.worker.is_alive())
        self.transcribe.assert_not_called()
        entered = threading.Event()
        release = threading.Event()

        # recorded: Completed fixture audio.
        # key: Synthetic test credential.
        # stopped: The local cancellation flag owned by the conversation.
        # Raises AssertionError if the test never releases the mock request.
        def transcribe(recorded, key, stopped):
            entered.set()
            self.assertTrue(release.wait(2))
            return self.transcript

        self.transcribe.side_effect = transcribe
        instance = self.start("ask")
        instance.feed_pcm_16k(pcm)
        instance.finish_input()
        try:
            self.assertTrue(entered.wait(2))
            instance.close()
        finally:
            release.set()
        instance.worker.join(2)
        self.assertFalse(instance.worker.is_alive())
        self.connect.assert_not_called()
        self.assertFalse(self.finished.is_set())

    # No parameters. Uses real socket operations with controlled TCP and TLS setup.
    # Exceptions: AssertionError if Stop leaves a TLS handshake or HTTP read blocked.
    def test_ask_stop_interrupts_transcription_socket(self):
        self.transcribe.side_effect = transcription.transcribe_question
        client = transcription.http.client
        native_select = transcription.select.select
        for stage in ("tls", "headers", "body"):
            with self.subTest(stage=stage):
                sender, peer = socket.socketpair()
                blocked = threading.Event()

                class LocalTLS(socket.socket):
                    # No parameters. Mimics a TLS handshake waiting for its peer's reply.
                    # Exceptions: SSLWantReadError until the peer supplies a response.
                    def do_handshake(self):
                        if stage == "tls":
                            raise transcription.ssl.SSLWantReadError()

                    # buffer: Destination passed by the production TLS reader.
                    # size: Maximum bytes requested from the stream.
                    # Exceptions: SSLWantReadError if the nonblocking socket has no bytes.
                    def recv_into(self, buffer, size=0):
                        try:
                            return super().recv_into(buffer, size)
                        except BlockingIOError:
                            raise transcription.ssl.SSLWantReadError() from None

                # connection: HTTPS owner under test; replace outbound dialing with a private socket.
                # Exceptions: Local socket configuration errors propagate.
                def dial_local(connection):
                    sender.settimeout(10)
                    connection.sock = sender

                # transport: Connected, borrowed TCP socket transferred to the TLS wrapper.
                # options: Production hostname and handshake options retained for assertion.
                # Exceptions: Local socket construction errors propagate.
                def wrap_local(transport, **options):
                    timeout = transport.gettimeout()
                    wrapped = LocalTLS(fileno=transport.detach())
                    wrapped.settimeout(timeout)
                    return wrapped

                # readers: Sockets monitored for reads.
                # writers: Sockets monitored for writes.
                # errors: Sockets monitored for errors.
                # timeout: Deadline of this select invocation.
                # Exceptions: Real socket selection errors propagate.
                def observe_wait(readers, writers, errors, timeout):
                    result = native_select(readers, writers, errors, timeout)
                    if readers and not result[0]:
                        blocked.set()
                    return result

                tls = Mock()
                tls.wrap_socket.side_effect = wrap_local
                with (sender, peer,
                      patch.object(transcription.ssl, "create_default_context", return_value=tls),
                      patch.object(client.HTTPConnection, "connect", dial_local),
                      patch.object(transcription.select, "select", observe_wait)):
                    if stage == "body":
                        peer.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: 40\r\nConnection: close\r\n\r\n")
                    instance = self.start("ask")
                    instance.feed_pcm_16k(bytes(3200))
                    instance.finish_input()
                    self.assertTrue(blocked.wait(2))
                    instance.close()
                    instance.worker.join(2)
                    self.assertFalse(instance.worker.is_alive())
                    tls.wrap_socket.assert_called_once_with(sender, server_hostname="api.openai.com",
                                                            do_handshake_on_connect=False)
                    self.connect.assert_not_called()
                    self.assertFalse(self.finished.is_set())
                    self.assertFalse(self.errors)

    # Exceptions: AssertionError if truncation uses generated time in place of played time.
    def test_ask_interrupt_uses_played_time(self):
        owner = Mock()
        provider = AskProtocol(owner, self.transcript)
        provider.handle(self.ws.send, {"type": "response.created", "response": {"id": "r1"}})
        provider.handle(self.ws.send, {"type": "response.output_audio.delta", "item_id": "s1",
                                       "content_index": 0, "delta": base64.b64encode(bytes(4800)).decode()})
        provider.interrupt(self.ws.send, 17)
        self.assertEqual(self.ws.expect("response.cancel")["response_id"], "r1")
        trim = self.ws.expect("conversation.item.truncate")
        self.assertEqual((trim["item_id"], trim["content_index"], trim["audio_end_ms"]), ("s1", 0, 17))
        owner.clear_output.assert_not_called()

    # No parameters. Streams PCM both ways and closes after explicit device END.
    # Raises AssertionError on dangling sessions, wrong format or accidental app delegation.
    def test_live_speaks_directly_and_closes(self):
        instance = self.start("live")
        session = self.ws.expect("session.start")["session"]
        self.assertNotIn("delegation", session)
        self.assertEqual(session["audio"]["format"], {"type": "audio/pcm", "rate": 16000})
        self.ws.incoming.put({"type": "session.started"})
        pcm = b"\x6e\x00" * 320
        instance.feed_pcm_16k(pcm)
        self.assertEqual(base64.b64decode(self.ws.expect("session.input_audio.append")["audio"]), pcm)
        spoken = threading.Event()
        instance.emit_pcm = lambda value: (self.audio.append(value), spoken.set())
        self.ws.incoming.put({"type": "session.output_audio.delta", "delta": base64.b64encode(pcm).decode()})
        self.assertTrue(spoken.wait(2))
        instance.finish_input()
        self.ws.expect("session.close")
        self.ws.incoming.put({"type": "session.closed"})
        self.assertTrue(self.finished.wait(2))
        self.assertEqual(b"".join(self.audio), pcm)
        self.clear.assert_called_once()
        self.segments.assert_not_called()
        self.assertFalse(self.errors)
        self.transcribe.assert_not_called()
        self.connect.assert_called_once()

    # Exceptions: AssertionError if an interrupted frame or segment marker survives the flush.
    def test_interrupt_serializes_local_playback_even_after_worker_shutdown(self):
        instance = self.start("ask")
        entered = threading.Event()
        release = threading.Event()
        interrupting = threading.Event()
        cleared = threading.Event()
        lock_observations = []

        # pcm: Frame deliberately delayed inside the bounded sink to expose the ordering.
        # Exceptions: None.
        def append_frame(pcm):
            lock_observations.append(instance.lock.locked())
            entered.set()
            release.wait(2)
            self.audio.append(pcm)

        # Exceptions: None.
        def clear_frames():
            self.audio.clear()
            cleared.set()

        # Exceptions: Invalid playback duration would fail this check.
        def interrupt_playback():
            interrupting.set()
            instance.interrupt(10)

        instance.emit_pcm = append_frame
        instance.clear_playback = clear_frames
        appending = threading.Thread(target=instance.play, args=(b"old",))
        stopping = threading.Thread(target=interrupt_playback)
        appending.start()
        try:
            self.assertTrue(entered.wait(2))
            stopping.start()
            self.assertTrue(interrupting.wait(2))
            self.assertFalse(cleared.is_set())
        finally:
            release.set()
            appending.join(2)
            if stopping.ident is not None:
                stopping.join(2)
        self.assertEqual(lock_observations, [True])
        self.assertTrue(cleared.is_set())
        instance.play(b"late")
        instance.turn_done()
        self.assertFalse(self.audio)
        self.segments.assert_not_called()

        # A short answer can finish at the provider before the physical queue drains.
        instance.close()
        instance.worker.join(2)
        self.assertFalse(instance.worker.is_alive())
        cleared.clear()
        self.audio.append(b"generated before Stop")
        instance.interrupt(15)
        self.assertTrue(cleared.is_set())
        self.assertFalse(self.audio)

    # Exceptions: AssertionError if first words are lost or the startup capacity survives its drain.
    def test_live_holds_five_seconds_before_started_and_applies_steady_limit_afterwards(self):
        instance = self.start("live")
        self.ws.expect("session.start")
        self.assertFalse(instance.ready.is_set())
        pcm = b"\x2a\x00" * 80000
        instance.feed_pcm_16k(pcm)
        self.assertTrue(self.ws.outgoing.empty())
        self.ws.incoming.put({"type": "session.started"})
        self.assertTrue(instance.ready.wait(2))
        received = bytearray()
        for _ in range(len(pcm) // conversation.CHUNK_BYTES):
            packet = self.ws.expect("session.input_audio.append")
            received.extend(base64.b64decode(packet["audio"]))
        self.assertEqual(received, pcm)
        self.assertEqual(instance.max_pending, conversation.LIVE_STEADY_BYTES)

    # No parameters. A short new utterance already uploaded on the old socket is replayed
    # once, including its first sample. All new reply audio is audible without any transcript.
    # Exceptions: AssertionError if any old PCM escapes, context roles change or new audio is clipped.
    def test_live_interrupt_reconnects_with_exact_microphone_onset(self):
        new = FakeWebSocket()
        self.connect.side_effect = [self.ws, new]
        instance = self.start("live")
        self.ws.expect("session.start")
        self.ws.incoming.put({"type": "session.started"})
        prefix = b"\x62\x00" * 3200
        utterance = b"\x21\x01" * 960
        instance.feed_pcm_16k(prefix + utterance)
        outgoing = bytearray()
        while len(outgoing) < len(prefix + utterance):
            outgoing.extend(base64.b64decode(self.ws.expect("session.input_audio.append")["audio"]))
        self.assertEqual(outgoing, prefix + utterance)

        # Confirm the old socket handled all transcript events before the local button arrives.
        for speaker, start, end, text in (("input", 0, 80, "first question"),
                                          ("output", 80, 150, "first answer"),
                                          ("input", 205, 245, "already replayed")):
            self.ws.incoming.put({"type": "session." + speaker + "_transcript.delta",
                                  "delta": text, "start_ms": start, "end_ms": end})
        old_frame = b"\x1a\x01" * 320
        old_seen = threading.Event()
        instance.emit_pcm = lambda pcm: (self.audio.append(pcm), old_seen.set())
        instance.clear_playback = self.audio.clear
        self.ws.incoming.put({"type": "session.output_audio.delta", "delta": base64.b64encode(old_frame).decode()})
        self.assertTrue(old_seen.wait(2))

        instance.interrupt_live(len(prefix) // 2)
        self.ws.expect("session.close")
        self.ws.incoming.put({"type": "session.output_audio.delta", "delta": base64.b64encode(old_frame).decode()})
        self.ws.incoming.put({"type": "session.closed"})
        startup = new.expect("session.start")["session"]
        self.assertTrue(self.ws.closed.is_set())
        self.assertFalse(startup["store"])
        self.assertEqual(startup["input"], [
            {"type": "message", "role": "user", "content": [{"type": "input_text", "text": "first question"}]},
            {"type": "message", "role": "assistant", "content": [{"type": "output_text", "text": "first answer"}]},
        ])
        new.incoming.put({"type": "session.started"})
        replay = new.expect("session.input_audio.append")
        self.assertEqual(base64.b64decode(replay["audio"]), utterance)
        tail = b"\x13\x03" * 320
        instance.feed_pcm_16k(tail)
        self.assertEqual(base64.b64decode(new.expect("session.input_audio.append")["audio"]), tail)
        self.assertTrue(new.outgoing.empty())

        # Delayed old PCM and old turn-end callbacks can race the clear and the new socket readiness.
        instance.play(old_frame, 0)
        instance.turn_done(0)
        self.assertFalse(self.audio)
        self.segments.assert_not_called()
        audible = threading.Event()
        first, rest = b"\x27\x01" * 320, b"\xd4\x02" * 320
        total_frames = 190

        # pcm: One new 20 ms production frame. Signal only after the complete response is audible.
        def record(pcm):
            self.audio.append(pcm)
            if len(self.audio) == total_frames:
                audible.set()

        instance.emit_pcm = record
        full = first + rest * (total_frames - 1)
        new.incoming.put({"type": "session.output_audio.delta", "delta": base64.b64encode(full).decode()})
        self.assertTrue(audible.wait(2))
        self.assertEqual(b"".join(self.audio), full)
        self.assertFalse(self.errors)

    # No parameters. Simulate CTL arriving before its microphone DATA window.
    # Exceptions: AssertionError if any prefix preceding the device's sample cursor crosses the new session.
    def test_live_interrupt_precedes_microphone_packets(self):
        new = FakeWebSocket()
        self.connect.side_effect = [self.ws, new]
        instance = self.start("live")
        self.ws.expect("session.start")
        self.ws.incoming.put({"type": "session.started"})
        self.assertTrue(instance.ready.wait(2))
        instance.interrupt_live(480)
        new.expect("session.start")
        instance.feed_pcm_16k(b"\x01\x01" * 300)
        instance.feed_pcm_16k(b"\x02\x02" * 180 + b"\x03\x03" * 250)
        new.incoming.put({"type": "session.started"})
        self.assertEqual(base64.b64decode(new.expect("session.input_audio.append")["audio"]), b"\x03\x03" * 250)
        self.assertTrue(new.outgoing.empty())

    # No parameters. Finish or Cancel during reconnection must never send a new session.start or audio.
    # Exceptions: AssertionError if a new provider session starts after the local terminal action.
    def test_terminal_action_while_live_reconnects(self):
        for finish in (False, True):
            with self.subTest(finish=finish):
                old, new = FakeWebSocket(), FakeWebSocket()
                entered, release = threading.Event(), threading.Event()
                sockets = iter((old, new))

                # url: Unopened provider address.
                # options: Production connection configuration.
                # Exceptions: A test timeout is a bounded fixture failure.
                def connect(url, **options):
                    ws = next(sockets)
                    if ws is new:
                        entered.set()
                        self.assertTrue(release.wait(2))
                    return ws

                self.connect.side_effect = connect
                instance = self.start("live")
                old.expect("session.start")
                old.incoming.put({"type": "session.started"})
                self.assertTrue(instance.ready.wait(2))
                instance.interrupt_live(0)
                try:
                    self.assertTrue(entered.wait(2))
                    instance.feed_pcm_16k(bytes(640))
                    if finish:
                        instance.finish_input()
                    else:
                        instance.close()
                finally:
                    release.set()
                instance.worker.join(2)
                self.assertFalse(instance.worker.is_alive())
                self.assertTrue(new.closed.is_set())
                self.assertTrue(new.outgoing.empty())
                self.assertFalse(self.audio)
                self.assertFalse(self.errors)

    # No parameters. Finish discards generated audio even before the provider confirms closure.
    # Exceptions: AssertionError if any stale PCM or duplicate reset is pulled.
    def test_live_finish_discards_backlog_and_late_pcm(self):
        queue = playback.VoicePlayback()
        instance = self.start("live")
        instance.emit_pcm = queue.emit
        instance.clear_playback = queue.clear
        instance.on_turn_done = queue.segment_end
        instance.on_done = queue.finish
        self.ws.expect("session.start")
        self.ws.incoming.put({"type": "session.started"})
        self.assertTrue(instance.ready.wait(2))
        instance.play(bytes(64000))
        instance.finish_input()
        instance.finish_input()
        self.assertEqual(queue.pull(0), (playback.RESET, b""))
        instance.play(bytes(640))
        self.ws.expect("session.close")
        self.ws.incoming.put({"type": "session.output_audio.delta", "delta": base64.b64encode(bytes(640)).decode()})
        self.ws.incoming.put({"type": "session.closed"})
        instance.worker.join(2)
        self.assertFalse(instance.worker.is_alive())
        self.assertEqual(queue.pull(0), (playback.EOF, b""))

    # No parameters. Capture duration is independent of UDP packet boundaries.
    # Exceptions: AssertionError if any valid sample is lost or the duration cap is bypassed.
    def test_ask_accepts_sixty_seconds_in_twenty_ms_packets(self):
        instance = self.start("ask")
        frame = struct.pack("<h", 1000) * 320
        for _ in range(3000):
            instance.feed_pcm_16k(frame)
        self.assertEqual(instance.pending_bytes, conversation.QUESTION_PCM_BYTES)
        self.transcribe.assert_not_called()
        instance.finish_input()
        self.ws.incoming.put({"type": "session.created"})
        self.ws.expect("session.update")
        self.assertEqual(self.transcribe.call_args.args[0], frame * 3000)
        instance.close()
        second = self.start("ask")
        second.feed_pcm_16k(bytes(conversation.QUESTION_PCM_BYTES))
        with self.assertRaisesRegex(RuntimeError, "exceeds the audio limit"):
            second.feed_pcm_16k(bytes(2))

    # No parameters. A slow but progressing Ask reply and a stalled one use a virtual clock.
    # Exceptions: AssertionError if a long reply expires or a stalled provider remains open.
    def test_ask_timeout_tracks_audio_progress(self):
        for stalled in (False, True):
            with self.subTest(stalled=stalled):
                now = [0]
                events = [(0, {"type": "session.created"}), (1, {"type": "session.updated"})]
                audio = {"type": "response.output_audio.delta", "item_id": "item", "content_index": 0,
                         "delta": base64.b64encode(bytes(480)).decode()}
                events.extend([(38, audio), (74, audio)])
                if not stalled:
                    events.append((79, {"type": "response.done", "response": {"status": "completed"}}))

                # timeout: Bounded worker read wait. Advance only on deterministic fixture events.
                # Exceptions: TimeoutError after the last supplied event.
                def receive(timeout):
                    if not events:
                        now[0] += 46
                        raise TimeoutError
                    now[0], event = events.pop(0)
                    return json.dumps(event)

                self.ws.recv = receive
                self.finished.clear()
                self.errors.clear()
                with patch.object(conversation, "time", SimpleNamespace(monotonic=lambda: now[0])):
                    instance = self.start("ask")
                    instance.feed_pcm_16k(bytes(3200))
                    instance.finish_input()
                    instance.worker.join(2)
                    self.assertFalse(instance.worker.is_alive())
                    self.assertEqual(self.finished.is_set(), not stalled)
                    self.assertEqual(self.errors, ["The voice provider did not respond in time"] if stalled else [])

    # No parameters. Exercise the worker-owned socket abort with a blocked real OS write.
    # Exceptions: AssertionError if cancellation or Finish leaves the writer blocked.
    def test_live_retires_a_blocked_writer(self):
        for action in ("cancel", "finish", "interrupt"):
            with self.subTest(action=action):
                sender, peer = socket.socketpair()
                self.addCleanup(sender.close)
                self.addCleanup(peer.close)
                sender.setsockopt(socket.SOL_SOCKET, socket.SO_SNDBUF, 4096)
                peer.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
                ws = FakeWebSocket()
                blocked = threading.Event()
                reconnecting = threading.Event()
                replacement = FakeWebSocket()
                normal_send = ws.send

                # payload: Complete provider command; only the microphone write stalls.
                # Exceptions: OSError when the owning session aborts the local socket.
                def send(payload):
                    if json.loads(payload)["type"] == "session.input_audio.append":
                        blocked.set()
                        sender.sendall(bytes(2 * 1024 * 1024))
                    else:
                        normal_send(payload)

                # url: Synthetic connection URL, never opened by this fixture.
                # options: Production factory which retains the exact transport used for this session.
                # Exceptions: Factory failures propagate.
                def connect(url, **options):
                    if reconnecting.is_set():
                        return replacement
                    return options["create_connection"](sender, None)

                ws.send = send
                self.connect.side_effect = connect
                client = SimpleNamespace(connect=self.connect, ClientConnection=Mock(return_value=ws))
                with patch.object(conversation, "import_module", return_value=client), \
                        patch.object(conversation, "LIVE_CLOSE_TIMEOUT_SECONDS", 0.15):
                    instance = self.start("live")
                    ws.expect("session.start")
                    ws.incoming.put({"type": "session.started"})
                    instance.feed_pcm_16k(bytes(640))
                    try:
                        self.assertTrue(blocked.wait(2))
                        if action == "finish":
                            instance.finish_input()
                        elif action == "interrupt":
                            reconnecting.set()
                            instance.interrupt_live(0)
                            replacement.expect("session.start")
                            self.assertTrue(ws.closed.is_set())
                            instance.close()
                        else:
                            instance.close()
                        instance.worker.join(2)
                        self.assertFalse(instance.worker.is_alive())
                    finally:
                        peer.close()

    # Exceptions: AssertionError if closing during handshake opens a billed Live session.
    def test_close_during_handshake_never_starts_or_reopens(self):
        connecting = threading.Event()
        release = threading.Event()

        # args: Unused fake connection arguments.
        # kwargs: Unused fake connection options.
        # Exceptions: AssertionError if the test does not release its synthetic handshake.
        def hold_connect(*args, **kwargs):
            connecting.set()
            self.assertTrue(release.wait(2))
            return self.ws

        self.connect.side_effect = hold_connect
        instance = self.start("live")
        self.assertTrue(connecting.wait(2))
        instance.close()
        instance.close()
        release.set()
        self.assertTrue(self.ws.closed.wait(2))
        self.assertTrue(self.ws.outgoing.empty())
        self.transcribe.assert_not_called()
        self.connect.assert_called_once()

    # Exceptions: AssertionError on sample loss, discontinuity or unexpected DC attenuation.
    def test_resampling_preserves_chunk_boundaries(self):
        for source, target in ((16000, 24000), (24000, 16000)):
            with self.subTest(source=source):
                pcm = struct.pack("<h", 12345) * 2400
                expected = PcmRateConverter(source, target).convert(pcm)
                converter = PcmRateConverter(source, target)
                actual = b"".join(converter.convert(pcm[i:i+94]) for i in range(0, len(pcm), 94))
                self.assertEqual(expected, actual)
                self.assertEqual(len(actual), len(pcm) * target // source)
                self.assertLessEqual(abs(struct.unpack_from("<h", actual, len(actual) - 2)[0] - 12345), 1)


if __name__ == "__main__":
    unittest.main()
