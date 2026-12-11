"""Local-only tests of Studio's selected-thread metadata reader."""
from contextlib import closing
from datetime import datetime, timedelta, timezone
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import sys
import tempfile
import time
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "cody-device/simulator/windows"))
from cody_external_peer import external_peer_root
sys.path.insert(0, str(external_peer_root() / "mcp"))
from ccp_studio_session import SessionTelemetry

THREAD = "00000000-0000-4000-8000-000000000001"
OTHER = "00000000-0000-4000-8000-000000000002"


class StudioSessionTests(unittest.TestCase):
    # Creates an isolated native-shaped session index and an explicitly selected journal.
    def setUp(self):
        output = ROOT / "artifacts/checks/cody-studio-plugin"
        output.mkdir(parents=True, exist_ok=True)
        temp = tempfile.TemporaryDirectory(dir=output)
        self.addCleanup(temp.cleanup)
        home = Path(temp.name)
        env = patch.dict(os.environ, {"CODEX_HOME": str(home)})
        env.start()
        self.addCleanup(env.stop)
        (home / "sessions").mkdir()
        self.path = home / "sessions/selected.jsonl"
        self.index = home / "state_5.sqlite"
        with closing(sqlite3.connect(self.index)) as db:
            db.execute("CREATE TABLE threads(id TEXT PRIMARY KEY,rollout_path TEXT,cwd TEXT,history_mode TEXT,name TEXT,title TEXT)")
            db.execute("INSERT INTO threads VALUES (?,?,?,'paginated','Studio test',NULL)",
                       (THREAD, str(self.path), str(ROOT)))
            db.commit()
        self.stamp = datetime.now(timezone.utc) - timedelta(seconds=3)
        self.append("session_meta", {"id": THREAD, "cwd": str(ROOT)})
        self.append("event_msg", {"type": "task_started", "turn_id": "turn-a"})

    # kind: Native envelope type.
    # payload: Synthetic fields for the record under examination.
    def append(self, kind, payload):
        record = {"timestamp": self.stamp.isoformat(), "type": kind, "payload": payload}
        with self.path.open("a", encoding="utf-8") as stream:
            stream.write(json.dumps(record) + "\n")

    # turn: Turn to which the usage record explicitly belongs.
    def usage_record(self, turn):
        deadline = int(self.stamp.timestamp()) + 86400
        self.append("event_msg", {
            "type": "token_count", "turn_id": turn,
            "info": {"last_token_usage": {"total_tokens": 60, "input_tokens": 50, "output_tokens": 10},
                     "total_token_usage": {"total_tokens": 160}, "model_context_window": 512},
            "rate_limits": {"limit_id": "codex",
                            "primary": {"window_minutes": 300, "used_percent": 25.5, "resets_at": deadline},
                            "secondary": {"window_minutes": 10080, "used_percent": 40, "resets_at": deadline}},
        })

    # Confirms chat, usage age and account windows without any app-presence or daily-token claim.
    def test_usage_and_quotas_remain_bound_to_the_selected_source(self):
        self.usage_record("turn-a")
        reader = SessionTelemetry(THREAD)
        result = reader.read()
        self.assertTrue(result["available"], result.get("reason"))
        self.assertEqual((result["source"], result["connected"]), ("session", False))
        self.assertEqual(result["chat_id"], hashlib.sha256(THREAD.encode()).hexdigest())
        self.assertEqual((result["context_used"], result["context_capacity"], result["cumulative_tokens"]),
                         (60, 512, 160))
        self.assertEqual((result["short_remaining_bps"], result["weekly_remaining_bps"], result["short_minutes"]),
                         (7450, 6000, 300))
        self.assertIsNone(result["today_tokens"])
        self.assertGreaterEqual(result["usage_age_ms"], 2500)
        with patch("time.monotonic", return_value=time.monotonic() + 300):
            aged = reader.read()
        for field in ("context_used", "context_capacity", "weekly_remaining_bps", "short_remaining_bps"):
            self.assertIsNone(aged[field], field)
        self.assertGreater(aged["usage_age_ms"], result["usage_age_ms"])

    # Foreground calls survive a repeated turn-context record and leave the display on completion.
    def test_active_call_and_completion(self):
        self.append("response_item", {"type": "function_call", "name": "functions.exec_command",
                                      "arguments": json.dumps({"cmd": "git status --private-path"}),
                                      "call_id": "call-1"})
        self.append("turn_context", {"turn_id": "turn-a", "cwd": str(ROOT), "model": "test-model"})
        reader = SessionTelemetry(THREAD)
        result = reader.read()
        self.assertEqual((result["phase"], result["action"], result["active_tools"]),
                         ("running", "git status", ["git status"]))
        self.assertNotIn("private-path", json.dumps(result))
        self.append("response_item", {"type": "function_call_output", "call_id": "call-1",
                                      "output": "never displayed"})
        self.append("event_msg", {"type": "task_complete", "turn_id": "turn-a"})
        result = reader.read()
        self.assertEqual((result["phase"], result["action"], result["active_tools"]), ("ready", "", []))
        self.assertNotIn("never displayed", json.dumps(result))

    # Desktop tool metadata may follow long data fields; only correlated metadata reaches Cody.
    def test_desktop_namespaces_and_late_call_identity(self):
        self.append("response_item", {
            "type": "function_call", "encrypted_content": "cipher" * 300, "status": "in_progress",
            "id": "item-1", "name": "exec_command", "namespace": "functions",
            "arguments": json.dumps({"cmd": "git diff --private"}), "call_id": "real-start",
        })
        reader = SessionTelemetry(THREAD)
        self.assertEqual(reader.read()["active_tools"], ["git diff"])
        self.append("response_item", {
            "type": "function_call_output", "output": {"call_id": "unrelated", "body": "hidden" * 300},
            "call_id": "real-start",
        })
        self.assertEqual(reader.read()["active_tools"], [])
        self.append("response_item", {
            "type": "custom_tool_call", "status": "in_progress", "id": "item-2", "name": "exec",
            "input": "// git status\nvoid 0", "call_id": "real-script",
        })
        result = reader.read()
        self.assertEqual((result["action"], result["active_tools"]),
                         ("Tool: Run tool script", ["Tool: Run tool script"]))
        self.assertNotIn("git status", json.dumps(result))
        self.assertNotIn("hidden", json.dumps(result))

    # Reports an explicitly awaited Desktop shell command until its own result arrives.
    def test_desktop_literal_shell_command_and_correlated_completion(self):
        script = (
            '// @exec: {"yield_time_ms": 1000}\n'
            'const result = await tools.exec_command({"cmd":"git status -- PRIVATE-OPERAND",'
            'workdir:"E:/PRIVATE-FOLDER",login:false});\n'
            'text(result.output);'
        )
        self.append("response_item", {
            "type": "custom_tool_call", "status": "in_progress", "name": "exec",
            "input": script, "call_id": "desktop-shell",
        })
        reader = SessionTelemetry(THREAD)
        result = reader.read()
        self.assertEqual((result["phase"], result["action"], result["active_tools"]),
                         ("running", "git status", ["git status"]))
        self.assertNotIn("PRIVATE-", json.dumps(result))
        self.append("response_item", {
            "type": "custom_tool_call_output", "call_id": "different-call",
            "output": {"call_id": "desktop-shell", "body": "PRIVATE-OUTPUT"},
        })
        still_running = reader.read()
        self.assertEqual((still_running["action"], still_running["active_tools"]),
                         ("git status", ["git status"]))
        self.append("response_item", {
            "type": "custom_tool_call_output", "call_id": "desktop-shell", "output": "PRIVATE-OUTPUT",
        })
        result = reader.read()
        self.assertEqual((result["phase"], result["action"], result["active_tools"]), ("working", "", []))
        self.assertNotIn("PRIVATE-", json.dumps(result))

    # A plain awaited call with an explicit functions namespace has the same activity contract.
    def test_namespaced_desktop_literal_shell_command(self):
        self.append("response_item", {
            "type": "custom_tool_call", "name": "exec", "namespace": "functions", "call_id": "namespaced-shell",
            "input": 'await tools.exec_command({cmd:".\\\\scripts\\\\device.ps1 check -Check private"});',
        })
        result = SessionTelemetry(THREAD).read()
        self.assertEqual((result["phase"], result["action"], result["active_tools"]),
                         ("running", "device.ps1 check", ["device.ps1 check"]))
        self.assertNotIn("private", json.dumps(result))

    # self: Local journal that includes an active shell call with a private solution path.
    # Raises AssertionError if the public flags disappear or a private operand reaches either label.
    def test_public_shell_switches_match_the_active_journal_call(self):
        script = "text(await tools.exec_command(" + json.dumps({
            "cmd": 'dotnet test "E:/PRIVATE-PROJECT/test.sln" --no-restore', "workdir": "E:/PRIVATE-FOLDER"
        }) + "));"
        self.append("response_item", {"type": "custom_tool_call", "name": "exec", "input": script, "call_id": "test"})
        result = SessionTelemetry(THREAD).read()
        self.assertEqual((result["action"], result["active_tools"]),
                         ("dotnet test --no-restore", ["dotnet test --no-restore"]))
        self.assertNotIn("PRIVATE", json.dumps(result))

    # The current-action view preserves the exact public Cody build invocation and owns its lifetime.
    def test_cody_build_action_preserves_public_arguments(self):
        command = (r".\Scripts\device.ps1  build -Board waveshare-esp32s3-touch-amoled-1.75c"
                   " -Profile cody-companion -Feature wake-word -AudioAudition -BuildMode Debug -Jobs 4")
        script = ('const result = await tools.exec_command({cmd:' + json.dumps(command) +
                  ',workdir:"E:/PRIVATE-FOLDER",login:false}); text(result.output);')
        self.append("response_item", {"type": "custom_tool_call", "name": "exec", "input": script,
                                      "call_id": "cody-build"})
        reader = SessionTelemetry(THREAD)
        result = reader.read()
        self.assertEqual((result["phase"], result["action"], result["active_tools"]),
                         ("running", command, ["device.ps1 build"]))
        self.assertNotIn("PRIVATE-", json.dumps(result))
        self.append("response_item", {"type": "custom_tool_call_output", "call_id": "cody-build",
                                      "output": "PRIVATE-COMPILER-OUTPUT"})
        result = reader.read()
        self.assertEqual((result["phase"], result["action"], result["active_tools"]), ("working", "", []))
        self.assertNotIn("PRIVATE-", json.dumps(result))

    # Unbounded values, other paths, unknown switches and ambiguous arguments keep only the short label.
    def test_cody_build_action_rejects_nonpublic_arguments(self):
        build = r".\scripts\device.ps1 build"
        commands = (
            (f"{build} -BuildDir PRIVATE-PATH", "device.ps1 build"),
            (f"{build} -Feature PRIVATE-VALUE", "device.ps1 build"),
            (f"{build} -Jobs 9", "device.ps1 build"),
            (f"{build} -Profile", "device.ps1 build"),
            (f"{build} -Feature wake-word -feature none", "device.ps1 build"),
            (f"{build} -AudioAudition PRIVATE-OPERAND", "device.ps1 build"),
            (r"E:\PRIVATE-PATH\scripts\device.ps1 build", "device.ps1 build"),
            (build + " " * 193, "device.ps1 build"),
            (f"{build}; git status", "Tool: Run tool script"),
            (f"{build} -BuildMode $PRIVATE-VALUE", "Tool: Run tool script"),
        )
        reader = SessionTelemetry(THREAD)
        for number, (command, short_label) in enumerate(commands):
            with self.subTest(case=number):
                identity = f"blocked-build-{number}"
                script = 'await tools.exec_command({cmd:' + json.dumps(command) + '});'
                self.append("response_item", {"type": "custom_tool_call", "name": "exec", "input": script,
                                              "call_id": identity})
                result = reader.read()
                self.assertEqual((result["action"], result["active_tools"]), (short_label, [short_label]))
                self.assertNotIn("PRIVATE-", json.dumps(result))
                self.append("response_item", {"type": "custom_tool_call_output", "call_id": identity,
                                              "output": "PRIVATE-RESULT"})

    # Source resembling a shell call must not supply fabricated commands or expose private operands.
    def test_desktop_shell_wrapper_falls_back_on_ambiguous_source(self):
        call = 'await tools.exec_command({cmd:"git status -- PRIVATE-OPERAND"})'
        cases = {
            "line comment": f"// {call}\nvoid 0",
            "block comment": f"/* {call} */",
            "quoted code": f"text({json.dumps(call)})",
            "template code": f"text(`{call}`)",
            "computed command": 'await tools.exec_command({cmd:`git status -- ${target}`})',
            "conditional call": f"if (ready) {{ {call}; }}",
            "two shell calls": f"{call}; {call};",
            "compound shell command": 'await tools.exec_command({cmd:"git status; git diff"})',
            "duplicate command field": 'await tools.exec_command({cmd:"git status","cmd":"git diff"})',
            "unlisted executable": 'await tools.exec_command({cmd:"PRIVATE-EXECUTABLE"})',
        }
        reader = SessionTelemetry(THREAD)
        for number, (case, script) in enumerate(cases.items()):
            with self.subTest(case=case):
                identity = f"ambiguous-{number}"
                self.append("response_item", {
                    "type": "custom_tool_call", "name": "exec", "input": script, "call_id": identity,
                })
                result = reader.read()
                self.assertEqual((result["phase"], result["action"], result["active_tools"]),
                                 ("working", "Tool: Run tool script", ["Tool: Run tool script"]))
                self.assertNotIn("PRIVATE-", json.dumps(result))
                self.append("response_item", {
                    "type": "custom_tool_call_output", "call_id": identity, "output": "PRIVATE-RESULT",
                })

    # A delayed observation cannot replace the selected turn or its activity and quota data.
    def test_different_turn_cannot_substitute_telemetry(self):
        self.usage_record("other-turn")
        result = SessionTelemetry(THREAD).read()
        self.assertEqual(result["turn_id"], hashlib.sha256(b"turn-a").hexdigest())
        self.assertIsNone(result["context_used"])
        self.assertIsNone(result["weekly_remaining_bps"])

    # A valid index entry cannot grant a different thread's journal the selected identity.
    def test_wrong_journal_header_and_missing_thread_are_unavailable(self):
        self.path.write_bytes(b"")
        self.append("session_meta", {"id": OTHER, "cwd": str(ROOT)})
        for identity in (THREAD, OTHER):
            with self.subTest(identity=identity):
                result = SessionTelemetry(identity).read()
                self.assertFalse(result["available"])
                self.assertFalse(result["connected"])
                self.assertEqual(result["chat_id"], "")
