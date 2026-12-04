"""Offline PC gateway and read-only Codex telemetry checks with synthetic audio and paired transport."""

from __future__ import annotations

from contextlib import ExitStack
import hashlib
import hmac
from pathlib import Path
import struct
import sys
import tempfile
import threading
import time
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

from cryptography.hazmat.primitives.ciphers.aead import AESGCM


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "cody-desktop/plugins/cody-codex-plugin/mcp"))
import ccp_voice_input as audio
import ccp_voice_playback as playback
from ccp_server import EventPeer


DEVICE = "001122334455"
PRESENCE = bytes(range(16, 32))
LINK_KEY = bytes(range(32))
CHAT = "test-gateway-chat"
DIGEST = hashlib.sha256(CHAT.encode()).digest()
PCM = b"\x01\x00" * 32


class VoiceGateway(unittest.TestCase):
    # No parameters: use an isolated local path, a fake socket and a synthetic paired peer.
    # Raises OSError if the test's temporary private directory is unavailable.
    def setUp(self):
        self.stack = ExitStack()
        self.addCleanup(self.stack.close)
        directory = Path(self.stack.enter_context(tempfile.TemporaryDirectory()))
        self.stack.enter_context(patch.object(audio, "runtime_directory", return_value=directory))
        self.session = bytes(range(16))
        self.source = ("192.0.2.1", 55000)
        peer = EventPeer(PRESENCE.hex(), LINK_KEY, (self.source[0], 42117), time.monotonic())
        self.activity = Mock()
        self.activity.voice_destination.return_value = CHAT
        responder = SimpleNamespace(_event_lock=threading.Lock(), _event_peers={DEVICE: peer}, _activity=self.activity)
        self.receiver = audio.VoiceInputServer(responder)
        self.receiver.cipher = AESGCM
        self.receiver.socket = Mock()
        self.receiver.queue_client = Mock()
        self.receiver.notes = Mock()
        self.receiver.notes.enabled.return_value = True
        self.receiver.settings.set("ask", True)
        self.receiver.settings.set("live", True)
        self.stack.enter_context(patch.object(audio.conversation, "readiness_error",
                                                side_effect=lambda mode, enabled: "" if enabled else mode + " disabled"))
        self.dialog = self.stack.enter_context(patch.object(audio.conversation, "VoiceConversation"))

    # No parameters: derive the synthetic capture key for the selected fixture session.
    # Exceptions: None.
    def key(self):
        label = b"cody-audio-v1|" + self.session.hex().encode() + b"|" + PRESENCE.hex().encode()
        return hmac.new(LINK_KEY, label, hashlib.sha256).digest()

    # sequence: Positive stream/control sequence, zero only for START.
    # flag: Public authenticated protocol kind.
    # payload: Synthetic cleartext to seal exactly as the device would.
    # Raises cryptography or receiver validation errors on invalid transport.
    def send(self, sequence, flag, payload=b""):
        header = audio.HEADER.pack(b"CYA1", bytes.fromhex(DEVICE), self.session, PRESENCE, sequence, flag, len(payload))
        domain = b"CTL1" if flag in (5, 6) else b"DAT1"
        sealed = AESGCM(self.key()).encrypt(domain + sequence.to_bytes(8, "big"), payload, header)
        self.receiver.accept(header + sealed, self.source)
        packet, endpoint = self.receiver.socket.sendto.call_args.args
        self.assertEqual(endpoint, self.source)
        return packet

    # No parameters: return the receiver's exact retained recording.
    # Raises KeyError if authenticated START did not install an owner.
    def recording(self):
        return self.receiver.records[(DEVICE, self.session)]

    # No parameters: complete local note reception when Codex has no selected chat or ready queue.
    # Raises AssertionError on incorrect delivery, duplicate admission, or attachment to a chat.
    def test_note_without_chat_or_codex_queue_is_delivered_once(self):
        self.activity.voice_destination.return_value = ""
        self.send(0, 1, b"N" + bytes(32))
        self.send(1, 2, PCM)
        self.send(1, 2, PCM)
        self.send(2, 3)
        self.send(2, 3)
        self.assertEqual(self.receiver.note_jobs.qsize(), 1)
        self.assertTrue(self.receiver.jobs.empty())
        self.receiver.notes.accept_pcm.return_value = {"note_id": DEVICE + "-" + self.session.hex(), "status": "queued"}
        self.receiver.stop.set()
        self.receiver.save_notes()
        self.receiver.notes.accept_pcm.assert_called_once_with(DEVICE, self.session.hex(), PCM)
        self.receiver.queue_client.submit.assert_not_called()
        self.assertEqual(self.recording().note_id, DEVICE + "-" + self.session.hex())
        self.assertTrue(self.recording().accepted)
        self.assertEqual(self.recording().status, 4)

    # No parameters: cancel an uncommitted note and verify that it leaves neither a chat nor a note.
    # Raises AssertionError if cancelled note audio is retained or delivered.
    def test_cancel_discards_note_before_delivery(self):
        self.send(0, 1, b"N" + bytes(32))
        self.send(1, 2, PCM)
        self.send(2, 4)
        self.send(2, 4)
        self.assertEqual(self.recording().status, 5)
        self.assertFalse(self.recording().pcm)
        self.assertTrue(self.receiver.jobs.empty())
        self.assertTrue(self.receiver.note_jobs.empty())
        self.receiver.notes.accept_pcm.assert_not_called()
        self.receiver.queue_client.submit.assert_not_called()


    # sequence: Stop-and-wait control identity.
    # flag: Pull or interrupt control command.
    # value: Device cursor or measured played frame count.
    # Raises AssertionError if the receiver fails to authenticate and echo this control.
    def control(self, sequence, flag, value):
        packet = self.send(sequence, flag, struct.pack("!I", value))
        header = packet[:audio.HEADER.size]
        magic, device, session, presence, counter, echoed, size = audio.HEADER.unpack(header)
        self.assertEqual((magic, device, session, presence, echoed),
                         (b"CYA2", bytes.fromhex(DEVICE), self.session, PRESENCE, flag))
        body = AESGCM(self.key()).decrypt(b"ACK1" + counter.to_bytes(8, "big"), packet[audio.HEADER.size:], header)
        self.assertEqual(len(body), size)
        identity, kind = struct.unpack_from("!IB", body)
        self.assertEqual(identity, sequence)
        return kind, body[5:]

    # No parameters: verify only the frozen source opens Ask and that its audio bypasses note/native queues.
    # Raises AssertionError when a stale destination admits audio, duplicate input reaches the provider, or cancellation leaks.
    def test_ask_chat_scope_and_cancel(self):
        for prefix in (b"Q", b"L"):
            with self.subTest(prefix=prefix):
                self.session = bytes([prefix[0]]) * 16
                self.send(0, 1, prefix + bytes(32))
                self.assertEqual(self.recording().status, audio.DESTINATION_REJECTED)
                self.send(1, 2, PCM)
                self.assertFalse(self.recording().pcm)
        self.dialog.assert_not_called()
        self.session = bytes(range(16))
        self.send(0, 1, b"Q" + DIGEST)
        self.assertEqual(self.recording().thread_id, CHAT)
        self.assertEqual(self.dialog.call_args.args[0], "ask")
        self.send(1, 2, PCM)
        self.send(1, 2, PCM)
        self.dialog.return_value.feed_pcm_16k.assert_called_once_with(PCM)
        self.activity.snapshot_bundle.return_value = (
            {"chat": "0" * 64}, {"chat": "0" * 64})
        self.assertFalse(self.dialog.call_args.args[1]("read_context")["available"])
        self.send(2, 4)
        self.send(2, 4)
        self.dialog.return_value.close.assert_called_once_with()
        self.assertEqual(self.recording().status, 5)
        self.assertEqual(self.control(1, 5, 0), (playback.FAILED, b""))
        self.assertTrue(self.receiver.jobs.empty())
        self.assertTrue(self.receiver.note_jobs.empty())
        self.receiver.notes.accept_pcm.assert_not_called()
        self.receiver.queue_client.submit.assert_not_called()

    # No parameters: verify PCM and terminal pulls remain replayable when a response is lost.
    # Raises AssertionError if a pull consumes two blocks or the receiver ends the wrong session.
    def test_ask_retransmitted_control_delivers_identical_audio(self):
        self.send(0, 1, b"Q" + DIGEST)
        self.send(1, 2, PCM)
        self.send(2, 3)
        self.send(2, 3)
        self.dialog.return_value.finish_input.assert_called_once_with()
        callbacks = self.dialog.call_args
        callbacks.args[2](PCM)
        callbacks.kwargs["on_done"]()
        first = self.control(1, 5, 0)
        first_wire = self.receiver.socket.sendto.call_args.args[0]
        self.assertEqual(first, (playback.PCM, PCM))
        self.assertEqual(self.control(1, 5, 0), first)
        self.assertNotEqual(first_wire, self.receiver.socket.sendto.call_args.args[0])
        self.assertEqual(self.control(2, 5, 1), (playback.EOF, b""))
        self.assertEqual(self.control(2, 5, 1), (playback.EOF, b""))
        self.dialog.return_value.close.assert_called_once_with()
        self.assertTrue(self.receiver.jobs.empty())
        self.receiver.queue_client.submit.assert_not_called()

    # No parameters: interleave real encrypted mic/pull/interrupt operations while capture remains open.
    # Raises AssertionError if half-duplex, duplicate interrupts or stale samples cross a live reply boundary.
    def test_live_pull_while_capturing_and_interrupt_once(self):
        self.send(0, 1, b"L" + DIGEST)
        self.send(1, 2, PCM)
        self.assertEqual(self.dialog.call_args.args[0], "live")
        self.assertEqual(self.control(1, 5, 0), (playback.PENDING, b""))
        callbacks = self.dialog.call_args
        callbacks.args[2](PCM)
        callbacks.kwargs["on_turn_done"]()
        self.assertEqual(self.control(2, 5, 0), (playback.PCM, PCM))
        self.assertEqual(self.control(3, 5, 1), (playback.SEGMENT_END, b""))
        self.send(2, 2, PCM)
        self.assertFalse(self.recording().finished)
        self.assertEqual(self.dialog.return_value.feed_pcm_16k.call_count, 2)
        callbacks.args[2](b"\x01\x00" * 500)
        self.assertTrue(self.recording().playback.blocks)
        self.assertTrue(self.recording().playback.tail)
        replies_before_interrupt = self.receiver.socket.sendto.call_count

        # played_ms: Acknowledged speaker time supplied to the conversation owner.
        # Raises AssertionError if an ACK precedes the conversation's synchronous playback reset.
        def observed_interrupt(played_ms):
            self.assertEqual(self.receiver.socket.sendto.call_count, replies_before_interrupt)
            callbacks.kwargs["clear_playback"]()
            self.assertTrue(self.recording().playback.reset_pending)
            self.assertFalse(self.recording().playback.blocks)
            self.assertEqual(self.recording().playback.tail, b"")
            self.assertEqual(played_ms, 100)

        self.dialog.return_value.interrupt.side_effect = observed_interrupt
        self.assertEqual(self.control(4, 6, 1600), (0, b""))
        self.assertEqual(self.control(4, 6, 1600), (0, b""))
        self.dialog.return_value.interrupt.assert_called_once_with(100)
        self.assertEqual(self.control(5, 5, 2), (playback.RESET, b""))
        self.assertEqual(self.control(6, 5, 2), (playback.PENDING, b""))
        self.send(3, 3)
        self.dialog.return_value.finish_input.assert_called_once_with()
        callbacks.kwargs["on_done"]()
        self.assertEqual(self.control(7, 5, 2), (playback.EOF, b""))
        self.dialog.return_value.close.assert_called_once_with()
        self.assertTrue(self.receiver.jobs.empty())
        self.assertTrue(self.receiver.note_jobs.empty())
        self.receiver.notes.accept_pcm.assert_not_called()
        self.receiver.queue_client.submit.assert_not_called()

    # No parameters: exercise persisted Off against both active and newly arriving audio sessions.
    # Raises AssertionError if new input or output PCM survives deactivation.
    def test_disabling_live_retires_capture_and_rejects_new_pcm(self):
        self.send(0, 1, b"L" + DIGEST)
        self.send(1, 2, PCM)
        instance = self.dialog.return_value
        instance.ready.is_set.return_value = False
        self.assertTrue(self.receiver.status()["recordings"][0]["connecting"])
        instance.ready.is_set.return_value = True
        self.assertFalse(self.receiver.status()["recordings"][0]["connecting"])
        self.dialog.call_args.args[2](b"\x03\x00" * 480)
        self.assertEqual(self.control(1, 5, 0), (playback.PCM, b"\x03\x00" * 480))
        self.receiver.set_voice_mode("live", False)
        self.assertFalse(self.receiver.settings.enabled("live"))
        self.assertIsNone(self.recording().conversation)
        instance.close.assert_called_once()
        self.send(2, 2, b"\x02\x00" * 32)
        instance.feed_pcm_16k.assert_called_once_with(PCM)
        # An outstanding pull may retransmit its original 30 ms block so Cody can
        # advance its stop-and-wait cursor. The next pull delivers terminal failure.
        self.assertEqual(self.control(1, 5, 0), (playback.PCM, b"\x03\x00" * 480))
        self.assertEqual(self.control(2, 5, 1), (playback.FAILED, b""))
        self.session = bytes(reversed(range(16)))
        self.send(0, 1, b"L" + DIGEST)
        self.assertEqual(self.recording().status, 5)
        self.dialog.assert_called_once()


class ReadOnlyVoiceTools(unittest.TestCase):
    # No parameters: create genuine-shaped activity and counter metadata for a single synthetic chat.
    # Exceptions: None.
    def setUp(self):
        self.activity = Mock()
        self.state = {"chat": DIGEST.hex(), "phase": "running", "description": b"Reading files".hex()}
        self.tech = {"chat": DIGEST.hex(), "activityage": "140", "usageage": "800", "compaction": "none",
                     "capacity": "100000", "used": "12500", "cumulative": "348500"}
        self.activity.snapshot_bundle.return_value = (self.state, self.tech)

    # No parameters: verify independent ages, window arithmetic and explicit unavailable states.
    # Raises AssertionError when telemetry is stale, cumulative, compacting, missing, or taken from another chat.
    def test_fresh_window_and_chat_scope(self):
        context = playback.read_voice_tool(self.activity, CHAT, "read_context")
        self.assertEqual((context["age_ms"], context["last_call"], context["free_at_last_call"],
                          context["percent_free_at_last_call"]), (800, 12500, 87500, 87.5))
        activity = playback.read_voice_tool(self.activity, CHAT, "read_activity")
        self.assertEqual((activity["phase"], activity["description"], activity["age_ms"]), ("running", "Reading files", 140))
        for change in ({"usageage": "-"}, {"usageage": "120000"}, {"compaction": "active"},
                       {"used": "-"}, {"capacity": "-"}, {"used": "100001"}, {"chat": "0" * 64}):
            with self.subTest(change=change), patch.dict(self.tech, change):
                self.assertFalse(playback.read_voice_tool(self.activity, CHAT, "read_context")["available"])
        with patch.dict(self.state, {"chat": "f" * 64}):
            self.assertFalse(playback.read_voice_tool(self.activity, CHAT, "read_activity")["available"])
        self.assertFalse(playback.read_voice_tool(self.activity, "other-chat", "read_context")["available"])
        with patch.dict(self.tech, {"activityage": "120000"}):
            self.assertFalse(playback.read_voice_tool(self.activity, CHAT, "read_activity")["available"])
            self.assertTrue(playback.read_voice_tool(self.activity, CHAT, "read_context")["available"])
        with self.assertRaises(ValueError):
            playback.read_voice_tool(self.activity, CHAT, "write_to_chat")


if __name__ == "__main__":
    unittest.main()
