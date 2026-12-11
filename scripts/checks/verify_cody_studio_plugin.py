"""Exercise Studio's authenticated telemetry control client on an ephemeral local port."""

from pathlib import Path
import secrets
import sys
import threading
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "cody-device/simulator/windows"))
from cody_external_peer import external_peer_root
sys.path.insert(0, str(external_peer_root() / "mcp"))
sys.path.insert(0, str(ROOT / "cody-device/simulator/windows"))

import ccp_runtime
from ccp_account_limits import AccountDetails, AccountObservation, AllowanceWindow, FRESH_SECONDS
from ccp_presence import AppPresence
from ccp_studio_telemetry import empty_observation, project_account
from cody_studio_plugin_live import CombinedTelemetry, PluginTelemetry, age_live_observation, page_available
from cody_studio_account_source import current_group


class StudioBrokerTests(unittest.TestCase):
    # self: Distinct chat identities and matched compaction evidence from a synthetic broker.
    # Raises if Combined borrows lifecycle data from a different active turn.
    def test_combined_requires_exact_turn_to_show_plugin_compaction(self):
        plugin = Mock()
        session = Mock()
        fallback = Mock()
        fallback.read.return_value = empty_observation("codex-account")
        plugin.read.return_value = dict(empty_observation("plugin"), available=True, connected=True,
                                        chat_id="a" * 64, turn_id="b" * 64, compaction="active",
                                        compaction_sequence=1, compaction_age_ms=120)
        session.read.return_value = dict(empty_observation("session"), available=True, chat_id="a" * 64,
                                         turn_id="b" * 64, phase="working", activity_age_ms=0)
        source = CombinedTelemetry(plugin, session, fallback)
        sample, _ = source.observe()
        self.assertEqual((sample["compaction"], sample["compaction_sequence"]), ("active", 1))
        self.assertTrue(page_available("C08", sample))
        self.assertEqual(age_live_observation(sample, 120000, sample["utc_epoch"])["compaction"], "stale")
        session.read.return_value["turn_id"] = "c" * 64
        sample, _ = source.observe()
        self.assertIsNone(sample["compaction"])

    # self: A journal snapshot can lag behind an independently observed PostCompact.
    # Raises if old counters survive for a matched turn or another turn suppresses them.
    def test_combined_waits_for_a_post_compaction_context_measurement(self):
        plugin = Mock()
        session = Mock()
        fallback = Mock()
        fallback.read.return_value = None
        plugin.read.return_value = dict(empty_observation("plugin"), available=True, connected=True,
                                        chat_id="a" * 64, turn_id="b" * 64, compaction="refreshed",
                                        compaction_sequence=1, compaction_age_ms=10000)
        journal = dict(empty_observation("session"), available=True, chat_id="a" * 64, turn_id="b" * 64,
                       context_used=82000, context_capacity=200000, cumulative_tokens=420000, usage_age_ms=20000)
        session.read.return_value = journal
        source = CombinedTelemetry(plugin, session, fallback)

        sample, _ = source.observe()
        self.assertEqual(sample["compaction"], "refreshed")
        self.assertIsNone(sample["context_used"])
        self.assertIsNone(sample["cumulative_tokens"])
        self.assertFalse(page_available("W03", sample))

        journal.update(context_used=41000, usage_age_ms=1000)
        sample, _ = source.observe()
        self.assertTrue(page_available("W03", sample))
        self.assertEqual(sample["context_used"], 41000)

        journal.update(turn_id="c" * 64, usage_age_ms=20000)
        sample, _ = source.observe()
        self.assertIsNone(sample["compaction"])
        self.assertEqual(sample["context_used"], 41000)

    # self: Two independent readers deliberately report contradictory identities and metrics.
    # Exercises simultaneous observations and the loss of either source without exposing another chat.
    def test_combined_page_groups_keep_separate_sources(self):
        account = empty_observation("plugin")
        account.update(available=True, connected=True, today_tokens=81, today_utc_day=account["utc_epoch"] // 86400,
                       account_age_ms=0, weekly_remaining_bps=0, weekly_age_ms=0,
                       weekly_reset_epoch=account["utc_epoch"] + 7200,
                       chat_id="1" * 64, context_used=1000, action="Other chat")
        chat = empty_observation("session")
        chat.update(available=True, today_tokens=7, weekly_remaining_bps=9000, chat_id="2" * 64,
                    context_used=12, context_capacity=42, usage_age_ms=0,
                    phase="running", activity_age_ms=0, action="git status")
        plugin = Mock()
        session = Mock()
        fallback = Mock()
        fallback.read.return_value = empty_observation("codex-account")
        source = CombinedTelemetry(plugin, session, fallback)
        for plugin_open, chat_readable in ((True, True), (False, True), (True, False), (False, False)):
            with self.subTest(plugin_open=plugin_open, chat_readable=chat_readable):
                plugin.read.side_effect = None if plugin_open else OSError("Disconnected")
                plugin.read.return_value = account
                session.read.return_value = chat if chat_readable else empty_observation("session")
                sample, _ = source.observe()
                self.assertEqual(sample["connected"], plugin_open)
                self.assertEqual(sample["available"], plugin_open or chat_readable)
                self.assertEqual(sample["sources"]["account"]["available"], plugin_open)
                self.assertEqual(sample["sources"]["chat"]["available"], chat_readable)
                self.assertEqual(sample["today_tokens"], 81 if plugin_open else None)
                self.assertEqual(sample["weekly_remaining_bps"], 0 if plugin_open else None)
                self.assertEqual(sample["chat_id"], "2" * 64 if chat_readable else "")
                self.assertEqual(sample["action"], "git status" if chat_readable else "")
                self.assertEqual(sample["context_used"], 12 if chat_readable else None)

    # self: Separate account ownership, missing groups and explicit expiry across the read boundary.
    def test_combined_fallback_does_not_create_plugin_presence(self):
        direct = empty_observation("codex-account")
        direct.update(weekly_remaining_bps=4321, weekly_reset_epoch=direct["utc_epoch"] + 1200,
                      weekly_age_ms=3575, today_tokens=0, today_utc_day=direct["utc_epoch"] // 86400,
                      account_age_ms=500)
        plugin = Mock()
        plugin.read.return_value = empty_observation("plugin")
        session = Mock()
        session.read.return_value = empty_observation("session")
        fallback = Mock()
        fallback.read.return_value = direct
        source = CombinedTelemetry(plugin, session, fallback)
        sample, status = source.observe()
        self.assertTrue(sample["available"])
        self.assertFalse(sample["connected"])
        self.assertEqual(sample["weekly_remaining_bps"], 4321)
        self.assertEqual(sample["today_tokens"], 0)
        self.assertEqual(sample["sources"]["account"]["groups"]["weekly"]["age_ms"], 3575)
        self.assertIn("Disconnected", status)
        self.assertIn("Codex account", status)
        proven = plugin.read.return_value
        proven.update(connected=True, available=True, weekly_remaining_bps=0,
                      weekly_reset_epoch=direct["weekly_reset_epoch"] + 60, weekly_age_ms=10)
        sample, _ = source.observe()
        self.assertTrue(sample["connected"])
        self.assertEqual(sample["weekly_remaining_bps"], 0)
        groups = sample["sources"]["account"]["groups"]
        self.assertEqual((groups["weekly"]["source"], groups["today"]["source"]), ("plugin", "codex-account"))
        self.assertIsNone(current_group(direct, "weekly", direct["weekly_reset_epoch"]))
        self.assertIsNone(current_group(direct, "today", (direct["today_utc_day"] + 1) * 86400))
        self.assertIsNone(current_group(direct, "weekly", direct["utc_epoch"], 90000))
        direct.update(weekly_age_ms=90000, account_age_ms=90000)
        plugin.read.return_value = empty_observation("plugin")
        sample, _ = source.observe()
        self.assertFalse(sample["sources"]["account"]["available"])
        self.assertIsNone(sample["weekly_remaining_bps"])
        self.assertIsNone(sample["today_tokens"])

    # self: Source fixtures use explicit UTC-day and monotonic boundaries, without accessing an account.
    def test_utc_daily_buckets_and_source_age(self):
        for day, count, age, expected in ((25, 0, 0, 0), (25, 83, 1, 83), (24, 83, 1, None),
                                          (25, None, 1, None), (25, 83, FRESH_SECONDS, None),
                                          (25, 83, -1, None)):
            with self.subTest(day=day, count=count, age=age):
                result = empty_observation("plugin")
                result["utc_epoch"] = 25 * 86400
                account = AccountObservation(AllowanceWindow(26 * 86400, 0, 200 - age),
                                             AccountDetails(200 - age, usage_anchor=day, daily_tokens=(count,)))
                project_account(result, account, 200)
                self.assertEqual(result["today_tokens"], expected)
                self.assertEqual(result["today_utc_day"], 25 if expected is not None else None)
                self.assertEqual(result["weekly_remaining_bps"], 0 if 0 <= age < FRESH_SECONDS else None)

    def test_retained_frame_expires_while_waiting_for_a_refresh(self):
        midnight = 26 * 86400
        sample = empty_observation("combined")
        sample.update(available=True, chat_id="2" * 64, phase="running", action="git status", active_tools=[],
                      activity_age_ms=119000, context_used=12, context_capacity=42, usage_age_ms=0,
                      weekly_remaining_bps=5000, weekly_age_ms=0, weekly_reset_epoch=midnight,
                      short_remaining_bps=0, short_age_ms=88500, short_minutes=300,
                      short_reset_epoch=midnight + 300, today_tokens=0, today_utc_day=25, account_age_ms=0)
        sample["sources"] = {"chat": {"available": True}, "account": {"available": True, "groups": {
            name: {"source": "plugin", "read_at_epoch": midnight - 1} for name in ("weekly", "short", "today")}}}

        fresh = age_live_observation(sample, 999, midnight - 1)
        self.assertTrue(all(page_available(page, fresh) for page in ("W02", "W03", "W05", "C05", "C07")))
        self.assertEqual(fresh["active_tools"], [])
        self.assertEqual(fresh["today_tokens"], 0)
        no_activity_age = age_live_observation(dict(sample, activity_age_ms=None), 0, midnight - 1)
        self.assertFalse(page_available("C05", no_activity_age))
        self.assertFalse(page_available("C07", no_activity_age))

        reset = age_live_observation(sample, 1000, midnight)
        self.assertFalse(any(page_available(page, reset) for page in ("W02", "W05", "C05", "C07")))
        self.assertEqual(reset["action"], "")
        self.assertEqual(reset["short_remaining_bps"], 0)
        self.assertEqual(reset["sources"]["account"]["groups"]["short"]["age_ms"], 89500)

        expired = age_live_observation(sample, 1500, midnight)
        self.assertFalse(page_available("W04", expired))
        self.assertFalse(expired["sources"]["account"]["available"])
        self.assertTrue(page_available("W03", expired))
        for used, capacity, cumulative, expected in ((None, None, 80, False), (12, None, None, False),
                                                      (12, 0, None, False), (0, 42, None, True),
                                                      (None, 42, None, True)):
            with self.subTest(used=used, capacity=capacity, cumulative=cumulative):
                partial = dict(expired, context_used=used, context_capacity=capacity, cumulative_tokens=cumulative)
                self.assertEqual(page_available("W03", partial), expected)
        self.assertEqual(sample["action"], "git status")
        self.assertEqual(len(sample["sources"]["account"]["groups"]), 3)

    # self: Ephemeral HTTP fixture. Only the responder's existing listen state and key store are substituted.
    # Shutdown, join and socket closure run on every assertion or transport failure.
    def test_authenticated_read_without_an_mcp_lease(self):
        presence = AppPresence()
        running = Mock()
        responder = SimpleNamespace(app_presence=presence, require_running=running)
        initial = presence.snapshot()
        with ccp_runtime.ControlServer(("127.0.0.1", 0), ccp_runtime.ControlHandler) as server:
            server.secret = secrets.token_hex(32)
            server.service = SimpleNamespace(responder=responder, activity=None)
            thread = threading.Thread(target=server.serve_forever, args=(0.05,), daemon=True)
            thread.start()
            try:
                with patch.object(ccp_runtime, "CONTROL_PORT", server.server_port):
                    with self.assertRaisesRegex(RuntimeError, "authentication failed"):
                        ccp_runtime.exchange("studio/telemetry", {}, "wrong-test-secret")
                    running.assert_not_called()
                    with self.assertRaisesRegex(RuntimeError, "empty object"):
                        ccp_runtime.exchange("studio/telemetry", {"unexpected": True}, server.secret)
                    with patch.object(ccp_runtime, "control_secret", return_value=server.secret):
                        observation = PluginTelemetry().read()
            finally:
                server.shutdown()
                thread.join()
        self.assertEqual(observation.keys(), empty_observation("plugin").keys())
        self.assertEqual((observation["source"], observation["available"], observation["connected"]),
                         ("plugin", False, False))
        for field in ("weekly_remaining_bps", "short_remaining_bps", "today_tokens", "context_used",
                      "context_capacity", "active_tools"):
            self.assertIsNone(observation[field], field)
        self.assertEqual(presence.snapshot(), initial)


if __name__ == "__main__":
    loader = unittest.defaultTestLoader
    suite = loader.loadTestsFromTestCase(StudioBrokerTests)
    suite.addTests(loader.discover(str(Path(__file__).parent), pattern="cody_studio_session_checks.py"))
    raise SystemExit(0 if unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful() else 1)
