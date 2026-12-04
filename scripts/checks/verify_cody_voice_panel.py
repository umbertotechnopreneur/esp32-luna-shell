"""Exercise Cody Voice with Tk and a synthetic local broker, without models or hardware."""

import base64
from pathlib import Path
import os
import sys
from tempfile import TemporaryDirectory
import time
import tkinter as tk
import threading
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "cody-desktop/plugins/cody-codex-plugin/mcp"))

import ccp_voice_panel as ui
import ccp_runtime as runtime
from ccp_voice_input import VoiceInputServer
from ccp_voice_settings import VoiceSettings


class PanelContract(unittest.TestCase):
    # No parameters. Uses the real widgets and records only synthetic broker requests.
    def test_review_and_toggle(self):
        window = tk.Tk()
        window.withdraw()
        window.attributes("-alpha", 0.0)
        client = Mock()
        setting = {"enabled": {"note": True, "ask": False, "live": False}, "audio_available": True,
                   "audio_error": None, "connected": 1, "paired": 1, "api_key_available": True,
                   "followed_chat": False, "chat_title": "", "context_available": False,
                   "active": [], "ask_error": None, "live_error": None}
        client.call.return_value = setting
        identity = "001122334455-" + "00" * 16
        action = {"text": "Check the mixer", "evidence": "Check the mixer", "owner": None, "due": None}
        note = {"note_id": identity, "title": "Mixer", "status": "review", "revision": 2, "created_at": 0,
                "transcript": "Check the mixer", "original_transcript": "Check the mixer", "processing": False,
                "draft": {"title": "Mixer", "summary": "Mixer task", "actions": [action]},
                "recorded_audio": True, "error": None}
        listing = {"notes": [note], "next_before": None, "worker_error": None}
        client.note.side_effect = lambda name, arguments: listing if name == "list" else note
        panel = ui.VoicePanel(window, client)
        try:
            self.drain(window, panel)
            self.assertTrue(panel.tree.exists(identity))
            self.assertEqual(panel.mode_labels["note"].get(), "Ready")
            panel.tree.selection_set(identity)
            self.drain(window, panel)
            self.assertEqual(panel.title.get(), "Mixer")
            window.geometry("770x560")
            window.deiconify()
            window.update()
            for button in (panel.approve, panel.discard, panel.regenerate, panel.retry, panel.listen, panel.older):
                self.assertEqual(button.winfo_height(), button.winfo_reqheight(), button["text"])
                self.assertLessEqual(button.winfo_rooty() + button.winfo_height(),
                                     window.winfo_rooty() + window.winfo_height(), button["text"])
                self.assertLessEqual(button.winfo_rootx() + button.winfo_width(),
                                     window.winfo_rootx() + window.winfo_width(), button["text"])
            # The authenticated broker returns fixture bytes, and a fake child proves Stop owns only this player.
            wav = b"Synthetic WAV data"
            released = threading.Event()
            player = Mock(returncode=0)
            player.terminate.side_effect = released.set
            player.communicate.side_effect = lambda audio: released.wait(3)
            client.call.side_effect = lambda operation, payload: (
                {"wav": base64.b64encode(wav).decode("ascii")} if operation == "voice/notes/audio" else setting)
            try:
                with patch.object(ui.subprocess, "Popen", return_value=player) as launch:
                    panel.listen.invoke()
                    self.drain(window, panel)
                    launch.assert_called_once()
                    client.call.assert_called_with("voice/notes/audio", {"note_id": identity})
                    self.assertEqual(panel.listen["text"], "Stop audio")
                    panel.listen.invoke()
                    player.terminate.assert_called_once()
                    deadline = time.monotonic() + 3
                    while panel.player is not None and time.monotonic() < deadline:
                        window.update()
                        time.sleep(0.005)
                    self.assertIsNone(panel.player)
                    player.communicate.assert_called_once_with(wav)
                    self.assertEqual(panel.listen["text"], "Play original")
            finally:
                released.set()
                client.call.side_effect = None
            panel.actions.selection_set(0)
            panel.action_selected()
            self.assertIn("Check the mixer", panel.evidence.get())
            panel.toggle_action()
            panel.title.set("Revised mixer note")
            with patch.object(ui.messagebox, "askyesno", return_value=False) as confirm:
                panel.regenerate.invoke()
            confirm.assert_called_once()
            self.assertEqual(panel.title.get(), "Revised mixer note")
            self.assertFalse(any(call.args[0] == "edit" for call in client.note.call_args_list))
            panel.approve.invoke()
            self.drain(window, panel)
            client.note.assert_any_call("confirm", {
                "note_id": identity, "revision": 2, "transcript": "Check the mixer",
                "draft": {"title": "Revised mixer note", "summary": "Mixer task", "actions": []}})
            client.call.return_value = {**setting, "enabled": {**setting["enabled"], "ask": True}}
            panel.switches["ask"].invoke()
            self.drain(window, panel)
            client.call.assert_called_with("voice/settings/set", {"mode": "ask", "enabled": True})
            self.assertEqual(panel.mode_labels["ask"].get(), "Start a chat in Codex")
            panel.render_settings({**setting, "enabled": {"note": True, "ask": True, "live": True},
                                   "active": [{"mode": "live", "input_ended": False, "reply_streaming": True}]})
            self.assertEqual(panel.mode_labels["live"].get(), "Listening · Streaming reply")
        finally:
            panel.playback_worker.shutdown(wait=True)
            panel.worker.shutdown(wait=True, cancel_futures=True)
            window.destroy()

    # window: Hidden Tk root with the real event loop.
    # panel: Active panel under test.
    # Raises AssertionError when the synthetic operation did not finish.
    def drain(self, window, panel):
        window.update()
        deadline = time.monotonic() + 3
        while panel.pending is not None and time.monotonic() < deadline:
            window.update()
            time.sleep(0.005)
        self.assertIsNone(panel.pending)

    # No parameters. The actual broker route persists a toggle and reports physical availability.
    def test_broker_wires_persisted_mode_to_audio(self):
        with TemporaryDirectory() as directory, patch("ccp_voice_input.runtime_directory", return_value=Path(directory)):
            server = Mock()
            server.lease_lock = threading.Lock()
            responder = server.service.responder
            audio = responder.audio = VoiceInputServer(responder)
            responder._activity.voice_destination.return_value = ""
            server.service.activity.voice_destination.return_value = ""
            server.service.state.public_status.return_value = [
                {"source": "SIMULATED", "retained_pairing": True, "connected": True, "pairing_pending": False,
                 "device_id": "001122334455"}]
            try:
                value = runtime.dispatch(server, "voice/settings/set", {"mode": "note", "enabled": True})
                self.assertTrue(value["enabled"]["note"])
                self.assertTrue(audio.notes.enabled())
                self.assertEqual(value["connected"], 0)
                self.assertEqual(value["paired"], 0)
                value = runtime.dispatch(server, "voice/settings/set", {"mode": "note", "enabled": False})
                self.assertFalse(audio.notes.enabled())
                self.assertFalse(value["enabled"]["note"])
            finally:
                audio.close()

    # No parameters. An explicit Off overrides the environment after restart and keeps sibling defaults.
    def test_preference_survives_new_broker(self):
        with TemporaryDirectory() as directory, patch.dict(os.environ, {"CODY_VOICE_ASK": "1", "CODY_VOICE_LIVE": "0"}):
            path = Path(directory)
            settings = VoiceSettings(path)
            self.assertTrue(settings.enabled("ask"))
            settings.set("ask", False)
            settings.set("live", True)
            revised = VoiceSettings(path)
            self.assertFalse(revised.enabled("ask"))
            self.assertTrue(revised.enabled("live"))
            with self.assertRaises(ValueError):
                revised.set("live", "no")
            self.assertTrue(revised.enabled("live"))


if __name__ == "__main__":
    unittest.main()
