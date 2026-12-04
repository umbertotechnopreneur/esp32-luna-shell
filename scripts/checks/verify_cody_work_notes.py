"""Offline checks of the local work-note service, real SQLite and mocked OpenAI transport."""

from __future__ import annotations

from contextlib import ExitStack
import base64
import io
import json
import os
from pathlib import Path
import sys
import sqlite3
import tempfile
import threading
import time
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch
import wave


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "cody-desktop/plugins/cody-codex-plugin/mcp"))
import ccp_runtime as runtime
import ccp_work_note_provider as provider
import ccp_work_notes as notes


DEVICE = "001122334455"
RECORDING = "01" * 16
PCM = b"\x01\x00" * 80
SPOKEN = "Consegna la bozza domani."
CORRECTION = "Consegna la bozza venerdi."


# transcript: Synthetic source to quote as supporting evidence in a single proposed action.
# Exceptions: None.
def make_draft(transcript):
    return {"title": "Bozza", "summary": transcript, "actions": [
        {"text": "Consegna la bozza", "owner": None, "due": None, "evidence": transcript}
    ]}


class WorkNoteLifecycle(unittest.TestCase):
    # No parameters: isolates opt-in, private storage and network for every scenario.
    # Raises OSError if a temporary private directory is unavailable.
    def setUp(self):
        self.stack = self.enterContext(ExitStack())
        self.storage = Path(self.stack.enter_context(tempfile.TemporaryDirectory()))
        self.stack.enter_context(patch.dict(os.environ, {"CODY_WORK_NOTES": "1"}, clear=True))
        self.stack.enter_context(patch.object(provider.http.client, "HTTPSConnection",
                                              side_effect=AssertionError("Network forbidden in offline checks")))
        self.transport = self.stack.enter_context(patch.object(provider, "request_json", side_effect=self.respond))
        self.fail_draft_once = False
        self.drafts = []
        self.note_id = DEVICE + "-" + RECORDING
        self.transcriptions = 0
        self.service = self.new_service()

    # No parameters: creates a broker owner over the existing private fixture storage.
    # Exceptions: None.
    def new_service(self):
        service = notes.WorkNotesService(self.storage)
        self.stack.callback(service.close)
        return service

    # path: Concrete endpoint selected by the production provider.
    # body: Real multipart audio request or JSON summary request.
    # content_type: Actual request content type.
    # Raises AssertionError for incorrect endpoint, source bytes, schema, or model ID.
    def respond(self, path, body, content_type):
        if path == "/v1/audio/transcriptions":
            self.transcriptions += 1
            self.assertIn(provider.TRANSCRIBE_MODEL.encode(), body)
            self.assertEqual(body.count(b'name="keywords[]"'), 2)
            for hint in (b"Cody", b"Codex"):
                self.assertIn(b'name="keywords[]"\r\n\r\n' + hint + b"\r\n", body)
            self.assertNotIn(b'name="language"', body)
            self.assertTrue(content_type.startswith("multipart/form-data; boundary="))
            start = body.index(b"RIFF")
            with wave.open(io.BytesIO(body[start:]), "rb") as audio:
                self.assertEqual((audio.getnchannels(), audio.getsampwidth(), audio.getframerate()), (1, 2, 16000))
                self.assertEqual(audio.readframes(audio.getnframes()), PCM)
            return {"text": SPOKEN}
        self.assertEqual(path, "/v1/responses")
        self.assertEqual(content_type, "application/json")
        request = json.loads(body)
        self.assertEqual(request["model"], provider.DRAFT_MODEL)
        self.assertFalse(request["store"])
        self.assertTrue(request["text"]["format"]["strict"])
        self.assertIn("title", request["text"]["format"]["schema"]["required"])
        transcript = request["input"]
        self.drafts.append(transcript)
        if self.fail_draft_once:
            self.fail_draft_once = False
            raise provider.ProviderError("Synthetic unconfirmed request")
        draft = make_draft(transcript)
        return {"status": "completed", "output": [{"type": "message", "content": [
            {"type": "output_text", "text": json.dumps(draft)}
        ]}]}

    # operation: MCP operation suffix.
    # arguments: Additional arguments for the chosen note.
    # Raises the real MCP tool's validation or storage errors.
    def tool(self, operation, **arguments):
        return self.service.run_tool("ccp_work_note_" + operation, {"note_id": self.note_id, **arguments})

    # status: Expected processing milestone.
    # blocked: Whether an uncertain request must be explicitly retried.
    # Raises AssertionError if the real worker misses a bounded local processing deadline.
    def wait_status(self, status, blocked=False):
        deadline = time.monotonic() + 8
        while time.monotonic() < deadline:
            current = self.tool("read")
            if current["status"] == status and bool(current["blocked"]) == blocked:
                return current
            time.sleep(0.02)
        self.fail(f"Work note failed to reach {status}, blocked={blocked}: {self.tool('read')}")

    # No parameters: test correction, confirmation, durable replay and erasure.
    # Raises AssertionError on incorrect identity, action evidence, ownership or recovery.
    def test_review_confirm_discard_and_device_replay(self):
        receipt = self.service.accept_pcm(DEVICE, RECORDING, PCM)
        self.assertEqual(receipt, self.service.accept_pcm(DEVICE, RECORDING, PCM))
        with self.assertRaisesRegex(ValueError, "conflicting audio"):
            self.service.accept_pcm(DEVICE, RECORDING, b"\x02\x00" * 80)
        self.service.start()
        review = self.wait_status("review")
        self.assertEqual(review["draft"], make_draft(SPOKEN))
        page = self.service.run_tool("ccp_work_note_list", {})
        self.assertEqual([(row["note_id"], row["title"]) for row in page["notes"]], [(self.note_id, "Bozza")])
        with self.assertRaisesRegex(ValueError, "quote the transcript"):
            self.tool("edit", revision=review["revision"], transcript=CORRECTION, draft=make_draft(SPOKEN))
        draft = make_draft(CORRECTION)
        draft["title"] = "Bozza corretta"
        edited = self.tool("edit", revision=review["revision"], transcript=CORRECTION, draft=draft)
        with self.assertRaisesRegex(ValueError, "current revision"):
            self.tool("confirm", revision=review["revision"])
        confirmed = self.tool("confirm", revision=edited["revision"])
        self.assertEqual(self.tool("confirm", revision=edited["revision"]), confirmed)
        self.assertFalse(self.tool("read")["recorded_audio"])
        with self.assertRaisesRegex(ValueError, "no longer available"):
            self.service.original_audio({"note_id": self.note_id})
        self.service.close()
        self.service = self.new_service()
        self.assertEqual(self.service.accept_pcm(DEVICE, RECORDING, PCM), confirmed)
        current = self.tool("read")
        self.assertEqual((current["original_transcript"], current["transcript"]), (SPOKEN, CORRECTION))
        self.assertEqual(current["draft"], draft)
        self.assertEqual((self.transcriptions, self.drafts), (1, [SPOKEN]))
        discarded = self.tool("discard", revision=confirmed["revision"])
        self.assertEqual(self.tool("discard", revision=confirmed["revision"]), discarded)
        current = self.tool("read")
        self.assertTrue(all(current[key] is None for key in ("draft", "original_transcript", "transcript", "title")))
        self.assertEqual(self.service.accept_pcm(DEVICE, RECORDING, PCM), discarded)
        self.assertEqual(self.service.run_tool("ccp_work_note_list", {})["notes"], [])

    # No parameters: exercise two worker lifetimes with a provider uncertainty between paid stages.
    # Raises AssertionError if restart loses source, replays an uncertain request, or retranscribes audio.
    def test_failed_draft_requires_manual_retry_across_restart(self):
        self.fail_draft_once = True
        self.service.accept_pcm(DEVICE, RECORDING, PCM)
        self.service.start()
        held = self.wait_status("transcribed", blocked=True)
        self.assertEqual(held["transcript"], SPOKEN)
        self.assertIsNone(held["draft"])
        self.service.close()
        self.service = self.new_service()
        self.service.start()
        self.assertEqual(self.tool("read")["revision"], held["revision"])
        self.tool("retry", revision=held["revision"])
        review = self.wait_status("review")
        self.assertEqual(review["draft"]["summary"], SPOKEN)
        self.assertEqual((self.transcriptions, self.drafts), (1, [SPOKEN, SPOKEN]))

    # No parameters: restart the broker while an owner's correction is durably queued.
    # Raises AssertionError if approval can race the old draft or if the corrected source is lost.
    def test_transcript_only_correction_regenerates_after_restart(self):
        self.service.accept_pcm(DEVICE, RECORDING, PCM)
        self.service.start()
        review = self.wait_status("review")
        self.service.close()
        corrected = self.tool("edit", revision=review["revision"], transcript=CORRECTION)
        self.assertEqual(corrected["status"], "transcribed")
        self.assertIsNone(self.tool("read")["draft"])
        with self.assertRaisesRegex(ValueError, "awaiting review"):
            self.tool("confirm", revision=corrected["revision"])
        self.service = self.new_service()
        self.service.start()
        reviewed = self.wait_status("review")
        self.assertEqual(reviewed["original_transcript"], SPOKEN)
        self.assertEqual(reviewed["draft"], make_draft(CORRECTION))
        self.assertEqual((self.transcriptions, self.drafts), (1, [SPOKEN, CORRECTION]))

    # No parameters: route a review and an edit through both ends of the authenticated MCP HTTP bridge.
    # Raises AssertionError if a valid large Unicode note is truncated or an unrelated request gains budget.
    def test_large_unicode_note_crosses_only_the_content_route(self):
        self.service.accept_pcm(DEVICE, RECORDING, PCM)
        self.service.start()
        review = self.wait_status("review")
        self.service.close()
        private_text = "\u754c" * 23000
        connection = Mock()
        responder = Mock()
        responder.audio.notes = self.service
        server = SimpleNamespace(secret="synthetic-private-control", service=SimpleNamespace(responder=responder),
                                 tool_lock=threading.Lock())

        # method: Actual HTTP method from the authenticated stdio client.
        # path: Route selected by the real client from the operation and MCP tool.
        # body: Serialized local request.
        # headers: Authorization and payload type provided by that client.
        # Raises AssertionError on an unexpected request path or oversized reply.
        def forward(method, path, body, headers):
            self.assertEqual(method, "POST")
            self.assertEqual(path, runtime.NOTE_CONTENT_ROUTE)
            handler = SimpleNamespace(path=path, server=server, rfile=io.BytesIO(body), wfile=io.BytesIO(),
                                      headers={**headers, "Content-Length": str(len(body))},
                                      send_response=Mock(), send_header=Mock(), end_headers=Mock())
            runtime.ControlHandler.do_POST(handler)
            reply = handler.wfile.getvalue()
            self.assertLessEqual(len(reply), runtime.MAX_NOTE_BYTES)
            connection.getresponse.return_value = SimpleNamespace(status=handler.send_response.call_args.args[0],
                                                                 read=io.BytesIO(reply).read)

        # name: Exact work-note content tool suffix.
        # arguments: Valid local work-note arguments.
        # Raises AssertionError if the broker reports a structured tool error.
        def call(name, arguments):
            envelope = {"jsonrpc": "2.0", "id": 7, "method": "tools/call",
                        "params": {"name": "ccp_work_note_" + name, "arguments": arguments}}
            result = runtime.exchange("mcp", envelope, server.secret)["result"]
            self.assertFalse(result["isError"])
            return result["structuredContent"]

        connection.request.side_effect = forward
        with patch.object(runtime.http.client, "HTTPConnection", return_value=connection):
            edited = call("edit", {"note_id": self.note_id, "revision": review["revision"], "transcript": private_text,
                                   "draft": {"title": "Unicode", "summary": "Saved", "actions": []}})
            self.assertEqual(edited["status"], "review")
            current = call("read", {"note_id": self.note_id})
            self.assertEqual(current["transcript"], private_text)
            self.assertEqual(current["original_transcript"], SPOKEN)
            self.assertGreater(len(private_text.encode("utf-8")), runtime.MAX_REQUEST_BYTES)
            with self.assertRaisesRegex(ValueError, "bounded control envelope"):
                runtime.exchange("health", {"fixture": private_text}, server.secret)
            with patch.object(notes.sqlite3, "connect", side_effect=sqlite3.OperationalError("database is locked")):
                payload = {"jsonrpc": "2.0", "id": 8, "method": "tools/call",
                           "params": {"name": "ccp_work_note_read", "arguments": {"note_id": self.note_id}}}
                failure = runtime.exchange("mcp", payload, server.secret)["result"]
                self.assertTrue(failure["isError"])
                self.assertIn("database is locked", failure["structuredContent"]["error"])

    # No parameters. The edited transcript, chosen actions and acceptance share one revision.
    def test_approve_edited_note_in_one_step(self):
        self.service.accept_pcm(DEVICE, RECORDING, PCM)
        self.service.start()
        review = self.wait_status("review")
        note_id = review["note_id"]
        arguments = {"note_id": note_id, "revision": review["revision"],
                     "transcript": "Revised transcript", "draft": {"title": "Revised", "summary": "Reviewed", "actions": []}}
        saved = self.service.run_tool("ccp_work_note_confirm", arguments)
        self.assertEqual(saved["revision"], review["revision"] + 1)
        self.assertEqual(saved["status"], "confirmed")
        self.assertEqual(self.service.run_tool("ccp_work_note_confirm", arguments), saved)
        different = {**arguments, "draft": {**arguments["draft"], "title": "Other editor"}}
        with self.assertRaisesRegex(ValueError, "already approved"):
            self.service.run_tool("ccp_work_note_confirm", different)
        with self.assertRaisesRegex(ValueError, "already approved"):
            self.tool("confirm", revision=review["revision"])
        result = self.service.run_tool("ccp_work_note_read", {"note_id": note_id})
        self.assertEqual(result["draft"]["title"], "Revised")
        self.assertEqual(result["transcript"], "Revised transcript")
        self.assertEqual(result["original_transcript"], review["transcript"])
        self.assertEqual(result["draft"]["actions"], [])
        self.assertEqual(self.transcriptions, 1)

    # No parameters. A deliberate regeneration queues even when the transcript is unchanged.
    # Raises AssertionError if it starts another transcription or retains the previous revision.
    def test_regenerate_unchanged_source(self):
        self.service.accept_pcm(DEVICE, RECORDING, PCM)
        self.service.start()
        review = self.wait_status("review")
        self.service.close()
        pending = self.tool("edit", revision=review["revision"], regenerate=True, transcript=SPOKEN)
        self.assertEqual(pending["revision"], review["revision"] + 1)
        self.assertEqual(pending["status"], "transcribed")
        self.service.start()
        second = self.wait_status("review")
        self.assertEqual(second["draft"], make_draft(SPOKEN))
        self.assertEqual((self.transcriptions, self.drafts), (1, [SPOKEN, SPOKEN]))

    # No parameters. The local route returns the exact captured audio until approval.
    # Raises AssertionError for audio leaks through an unrelated route or wrong credentials.
    def test_original_audio_local_route(self):
        full_clip = b"\x01\x00" * (16000 * 60)
        self.service.accept_pcm(DEVICE, RECORDING, full_clip)
        available = self.tool("read")
        self.assertTrue(available["recorded_audio"])
        self.assertNotIn("wav", available)
        server = SimpleNamespace(secret="synthetic-private-control", lease_lock=threading.Lock(),
                                 service=SimpleNamespace(responder=SimpleNamespace(
                                     audio=SimpleNamespace(notes=self.service), require_running=Mock())))
        connection = Mock()

        # method: Actual HTTP method created by the same-user control client.
        # path: Actual route chosen by the client.
        # body: Serialized control request without any private source material.
        # headers: Authorization and payload type from the client.
        # Raises AssertionError if audio escapes the dedicated route or normal response bound.
        def forward(method, path, body, headers):
            self.assertEqual(method, "POST")
            self.assertEqual(path, "/ccp/work-note-audio")
            handler = SimpleNamespace(path=path, server=server, rfile=io.BytesIO(body), wfile=io.BytesIO(),
                                      headers={**headers, "Content-Length": str(len(body))},
                                      send_response=Mock(), send_header=Mock(), end_headers=Mock())
            runtime.ControlHandler.do_POST(handler)
            connection.getresponse.return_value = SimpleNamespace(status=handler.send_response.call_args.args[0],
                                                                 read=io.BytesIO(handler.wfile.getvalue()).read)

        connection.request.side_effect = forward
        args = {"note_id": self.note_id}
        with patch.object(runtime.http.client, "HTTPConnection", return_value=connection):
            result = runtime.exchange("voice/notes/audio", args, server.secret)
            with wave.open(io.BytesIO(base64.b64decode(result["wav"])), "rb") as audio:
                self.assertEqual((audio.getframerate(), audio.getsampwidth(), audio.getnchannels()), (16000, 2, 1))
                self.assertEqual(audio.readframes(audio.getnframes()), full_clip)
            with self.assertRaises(RuntimeError):
                runtime.exchange("voice/notes/audio", args, "incorrect-secret")
            self.tool("discard", revision=available["revision"])
            with self.assertRaisesRegex(RuntimeError, "no longer available"):
                runtime.exchange("voice/notes/audio", args, server.secret)

    # No parameters: ensure disabled capture does not create storage or invoke the provider.
    # Raises AssertionError if the local opt-in boundary admits a note.
    def test_capture_requires_opt_in(self):
        with patch.dict(os.environ, {"CODY_WORK_NOTES": "0"}):
            with self.assertRaisesRegex(RuntimeError, "disabled"):
                self.service.accept_pcm(DEVICE, RECORDING, PCM)
            self.service.start()
            self.assertIsNone(self.service.worker)
            self.assertFalse(self.service.database.exists())
            self.transport.assert_not_called()


if __name__ == "__main__":
    unittest.main()
