"""Offline checks for authenticated conversation audio and the existing Codex WAV route."""

from __future__ import annotations

import hashlib
import hmac
from pathlib import Path
import struct
import sys
import threading
import time
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

from cryptography.hazmat.primitives.ciphers.aead import AESGCM


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "cody-device/simulator/windows"))
from cody_external_peer import external_peer_root
sys.path.insert(0, str(external_peer_root() / "mcp"))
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
    # No parameters: use a fake socket and a synthetic paired peer.
    # Exceptions: None.
    def setUp(self):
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
        readiness = patch.object(audio.conversation, "readiness_error", return_value="")
        dialog = patch.object(audio.conversation, "VoiceConversation")
        self.readiness = readiness.start()
        self.dialog = dialog.start()
        self.addCleanup(readiness.stop)
        self.addCleanup(dialog.stop)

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

    # No parameters: verify generic speech does not require or inspect a selected Codex chat.
    # Raises AssertionError if old scoped START, an unknown mode, or replayed PCM reaches the model.
    def test_ask_without_a_codex_chat_and_cancel(self):
        for payload in (b"Q" + DIGEST, b"L" + DIGEST, b"X" + bytes(32)):
            with self.subTest(payload=payload):
                self.session = bytes([payload[0]]) * 16
                self.send(0, 1, payload)
                self.assertEqual(self.recording().status, audio.DESTINATION_REJECTED)
                self.send(1, 2, PCM)
                self.assertFalse(self.recording().pcm)
        self.dialog.assert_not_called()
        self.session = bytes(range(16))
        self.send(0, 1, b"Q" + bytes(32))
        self.assertEqual(self.recording().thread_id, "")
        self.assertEqual(self.dialog.call_args.args[0], "ask")
        self.activity.voice_destination.assert_not_called()
        self.send(1, 2, PCM)
        self.send(1, 2, PCM)
        self.dialog.return_value.feed_pcm_16k.assert_called_once_with(PCM)
        self.send(2, 4)
        self.send(2, 4)
        self.dialog.return_value.close.assert_called_once_with()
        self.assertEqual(self.recording().status, 5)
        self.assertEqual(self.control(1, 5, 0), (playback.FAILED, b""))
        self.assertTrue(self.receiver.jobs.empty())
        self.receiver.queue_client.submit.assert_not_called()

    # No parameters: exercise both arrival orders for CANCEL before START acknowledgement.
    # Raises AssertionError if cancellation opens a worker or a delayed packet reopens it.
    def test_cancel_with_start_unacknowledged(self):
        start = b"L" + bytes(31) + b"\x01"
        for start_arrived in (False, True):
            with self.subTest(start_arrived=start_arrived):
                self.session = bytes((start_arrived,)) * 16
                self.dialog.reset_mock()
                expected_workers = int(start_arrived)
                if start_arrived:
                    self.send(0, 1, start)  # Drop the acknowledgement at the device.
                for _ in range(2):  # Drop the first CANCEL acknowledgement too.
                    packet = self.send(1, 4)
                    header = packet[:audio.HEADER.size]
                    counter = audio.HEADER.unpack(header)[4]
                    ack = AESGCM(self.key()).decrypt(b"ACK1" + counter.to_bytes(8, "big"),
                                                     packet[audio.HEADER.size:], header)
                    self.assertEqual(struct.unpack("!IB", ack), (1, 5))
                self.send(0, 1, start)  # An in-flight retry can arrive after cancellation.
                self.assertEqual(self.dialog.call_count, expected_workers)
                self.assertEqual(self.dialog.return_value.close.call_count, expected_workers)
                self.assertTrue(self.recording().finished)
                self.assertEqual(self.recording().status, 5)
                self.assertEqual(self.recording().expected, 2)
                self.assertIsNone(self.recording().conversation)

    # No parameters: require the same authenticated discovery for CANCEL as for START.
    # Raises AssertionError if an unknown later sequence or unconfirmed discovery retained an identity.
    def test_early_cancel_requires_fresh_discovery_and_first_sequence(self):
        with self.assertRaisesRegex(ValueError, "authenticated START"):
            self.send(2, 4)
        peer = self.receiver.responder._event_peers[DEVICE]
        self.receiver.responder._event_peers[DEVICE] = EventPeer("f" * 32, peer.key, peer.source, time.monotonic())
        with self.assertRaisesRegex(ValueError, "fresh authenticated discovery"):
            self.send(1, 4)
        self.assertFalse(self.receiver.records)
        self.dialog.assert_not_called()

    # No parameters: verify the legacy queue still uses the current exact chat digest.
    # Raises AssertionError if a dictation is admitted as a generic model conversation.
    def test_dictation_retains_the_selected_codex_chat(self):
        self.receiver.ready_thread = CHAT
        self.receiver.ready_at = time.monotonic()
        self.send(0, 1, DIGEST)
        self.assertEqual(self.recording().thread_id, CHAT)
        self.assertEqual(self.recording().purpose, "dictation")
        self.send(1, 2, PCM)
        self.send(2, 3)
        self.assertIs(self.receiver.jobs.get_nowait(), self.recording())
        self.dialog.assert_not_called()

    # No parameters: verify PCM and terminal pulls remain replayable when a response is lost.
    # Raises AssertionError if a pull consumes two blocks or the receiver ends the wrong session.
    def test_ask_retransmitted_control_delivers_identical_audio(self):
        self.send(0, 1, b"Q" + bytes(32))
        self.send(1, 2, PCM)
        self.send(2, 3)
        self.send(2, 3)
        self.dialog.return_value.finish_input.assert_called_once_with()
        callbacks = self.dialog.call_args
        callbacks.args[1](PCM)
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
        self.send(0, 1, b"L" + bytes(32))
        self.send(1, 2, PCM)
        self.assertEqual(self.dialog.call_args.args[0], "live")
        self.assertEqual(self.control(1, 5, 0), (playback.PENDING, b""))
        callbacks = self.dialog.call_args
        callbacks.args[1](PCM)
        callbacks.kwargs["on_turn_done"]()
        self.assertEqual(self.control(2, 5, 0), (playback.PCM, PCM))
        self.assertEqual(self.control(3, 5, 1), (playback.SEGMENT_END, b""))
        self.send(2, 2, PCM)
        self.assertFalse(self.recording().finished)
        self.assertEqual(self.dialog.return_value.feed_pcm_16k.call_count, 2)
        callbacks.args[1](b"\x01\x00" * 500)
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
        self.receiver.queue_client.submit.assert_not_called()

    # sequence: Authenticated control identity used with the negotiated window.
    # flag: Pull or interrupt request.
    # value: Expected playback cursor or microphone sample cutoff.
    # Raises AssertionError for a changed endpoint, nonce, request identity or window shape.
    def batch(self, sequence, flag, value):
        start = self.receiver.socket.sendto.call_count
        self.send(sequence, flag, struct.pack("!I", value))
        blocks, counters = [], []
        emitted = self.receiver.socket.sendto.call_args_list[start:]
        for ordinal, call in enumerate(emitted):
            packet, endpoint = call.args
            header = packet[:audio.HEADER.size]
            magic, device, session, presence, counter, echoed, size = audio.HEADER.unpack(header)
            self.assertEqual((magic, device, session, presence, echoed, endpoint),
                             (b"CYA2", bytes.fromhex(DEVICE), self.session, PRESENCE, flag, self.source))
            body = AESGCM(self.key()).decrypt(b"ACK1" + counter.to_bytes(8, "big"), packet[audio.HEADER.size:], header)
            identity, kind, position, count = struct.unpack_from("!IBBB", body)
            self.assertEqual((identity, position, count, len(body)), (sequence, ordinal, len(emitted), size))
            blocks.append((kind, body[7:]))
            counters.append(counter)
        self.assertTrue(1 <= len(blocks) <= audio.WINDOW)
        return blocks, counters

    # No parameters. Measure a pull against four 30 ms blocks with a lost middle packet.
    # Raises AssertionError if a retry advances the cursor or reuses an encryption nonce.
    def test_window_retransmission_and_terminal(self):
        self.send(0, 1, b"Q" + bytes(31) + b"\x01")
        self.send(1, 2, PCM)
        self.send(2, 3)
        chunks = [bytes((marker, 0)) * 480 for marker in range(6)]
        self.dialog.call_args.args[1](b"".join(chunks))
        self.dialog.call_args.kwargs["on_done"]()
        first, counters = self.batch(1, 5, 0)
        self.assertEqual(first, [(playback.PCM, part) for part in chunks[:4]])
        # A receiver missing ordinal 1 requests the exact same window after its retransmit timer.
        retry, fresh = self.batch(1, 5, 0)
        self.assertEqual(retry, first)
        self.assertGreater(min(fresh), max(counters))
        last, _ = self.batch(2, 5, 4)
        self.assertEqual(last, [(playback.PCM, part) for part in chunks[4:]] + [(playback.EOF, b"")])
        self.assertEqual(self.batch(2, 5, 4)[0], last)
        self.dialog.return_value.close.assert_called_once_with()
        self.assertEqual(self.batch(3, 6, 0)[0], [(playback.PENDING, struct.pack("!I", 6))])
        self.assertEqual(self.batch(4, 5, 6)[0], [(playback.EOF, b"")])
        self.dialog.return_value.interrupt.assert_not_called()

    # No parameters. A high-priority interruption can overtake a lost or already processed pull.
    # Raises AssertionError if the host replays interrupted PCM or cannot resume at its acknowledged cursor.
    def test_interrupt_supersedes_pending_window(self):
        for processed in (False, True):
            with self.subTest(processed=processed):
                self.session = bytes((0xB0 + processed,)) * 16
                self.send(0, 1, b"L" + bytes(31) + b"\x01")
                callbacks = self.dialog.call_args
                callbacks.args[1](bytes((1, 0)) * (4 * 480))
                self.dialog.return_value.interrupt_live.side_effect = lambda sample: callbacks.kwargs["clear_playback"]()
                if processed:
                    self.assertEqual(len(self.batch(1, 5, 0)[0]), 4)
                cursor = 4 if processed else 0
                ack = [(playback.PENDING, struct.pack("!I", cursor))]
                # The control overtakes PCM the gateway has not received. Keep sample precision.
                cutoff = 1387
                with self.assertRaisesRegex(ValueError, "capture limit"):
                    self.batch(2, 6, audio.MAX_PCM * 5 // 2 + 1)
                self.assertEqual(self.batch(2, 6, cutoff)[0], ack)
                self.assertEqual(self.batch(2, 6, cutoff)[0], ack)
                with self.assertRaises(ValueError):
                    self.batch(1, 5, 0)
                self.assertEqual(self.batch(3, 5, cursor)[0], [(playback.RESET, b"")])
                self.assertEqual(self.batch(4, 5, cursor)[0], [(playback.PENDING, b"")])
                self.dialog.return_value.interrupt_live.assert_called_once_with(cutoff)
                self.dialog.return_value.interrupt.assert_not_called()
                self.dialog.return_value.interrupt_live.reset_mock()

    # No parameters: provider configuration is checked before admitting microphone PCM.
    # Raises AssertionError if a missing key starts a provider or accepts a later chunk.
    def test_live_missing_key_rejects_the_capture(self):
        self.readiness.return_value = "OPENAI_API_KEY is unavailable"
        self.send(0, 1, b"L" + bytes(32))
        self.assertEqual(self.recording().status, 5)
        self.assertEqual(self.recording().error, "OPENAI_API_KEY is unavailable")
        self.send(1, 2, PCM)
        self.assertEqual(self.recording().received_bytes, 0)
        self.dialog.assert_not_called()


if __name__ == "__main__":
    unittest.main()
