"""Offline contract checks for the voice worker, provider messages and PCM rates."""

import base64
import io
import json
import os
from pathlib import Path
from queue import Empty, Queue
import struct
import sys
import threading
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch
import wave

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "cody-desktop/plugins/cody-codex-plugin/mcp"))

import ccp_voice_conversation as conversation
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
        with patch.object(transcription.http.client, "HTTPSConnection", return_value=connection) as factory:
            self.assertEqual(transcription.transcribe_question(pcm, "test-only", threading.Event()),
                             "A spoken question")
            with self.assertRaisesRegex(VoiceProtocolError, "at least 100 ms"):
                transcription.transcribe_question(pcm[:4], "test-only", threading.Event())
        factory.assert_called_once_with("api.openai.com", timeout=20)
        request = connection.request.call_args
        self.assertEqual(request.args, ("POST", "/v1/audio/transcriptions"))
        self.assertIn(b"\r\n\r\ngpt-transcribe\r\n", request.kwargs["body"])
        data = request.kwargs["body"].split(b"Content-Type: audio/wav\r\n\r\n")[1]
        with wave.open(io.BytesIO(data), "rb") as wav:
            self.assertEqual((wav.getnchannels(), wav.getsampwidth(), wav.getframerate()), (1, 2, 16000))
            self.assertEqual(wav.readframes(wav.getnframes()), pcm)
        connection.close.assert_called_once_with()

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
        self.segments.assert_called_once()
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

    # No parameters. A mute remains active across silence, delayed old chunks and steering ACK.
    # Raises AssertionError if resuming playback does not require fresh caller speech and a new gap.
    def test_live_interrupt_needs_fresh_caller_speech_and_a_gap(self):
        owner = Mock()
        protocol = LiveProtocol(owner)
        sound = struct.pack("<h", 1000) * 320
        send = Mock()
        protocol.handle(send, {"type": "session.input_transcript.delta",
                               "start_ms": 10, "end_ms": 40, "delta": "First question"})
        protocol.audio(sound)
        owner.play.assert_called_once_with(sound)
        protocol.interrupt(send, 5)
        protocol.interrupt(send, 5)
        send.assert_called_once()
        steering = json.loads(send.call_args.args[0])
        self.assertEqual(steering["type"], "session.instructions.append")
        self.assertIsNone(steering["delegation_id"])
        protocol.handle(send, {"type": "session.instructions.appended", "client_event_id": steering["event_id"]})
        protocol.audio(bytes(12800))
        protocol.audio(sound)
        owner.play.assert_called_once()
        protocol.handle(send, {"type": "session.input_transcript.delta",
                               "start_ms": 90, "end_ms": 125, "delta": "New question"})
        protocol.audio(sound)
        owner.play.assert_called_once()
        protocol.tick(protocol.last_output + 1)
        protocol.audio(sound)
        self.assertEqual(owner.play.call_count, 2)
        send.assert_called_once()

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
