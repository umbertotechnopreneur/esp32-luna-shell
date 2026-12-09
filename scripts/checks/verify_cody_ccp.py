# VBWR B
#
# Project: ESP32 Luna Shell
# Repository: https://github.com/umbertotechnopreneur/esp32-luna-shell
# Creator: Umberto Giacobbi | https://umbertogiacobbi.biz
#
# VibeWare: Human intent, AI execution, and plenty of tokens
# Manifesto: https://umbertogiacobbi.biz/vibeware/manifesto
#
# Modified with AI: OpenAI Codex; added VibeWare branding on 2026-10-10.
# Human guidance: Umberto Giacobbi; requested VibeWare branding.
#
# Copyright (c) 2026 Umberto Giacobbi
#
# VBWR E

"""Host CCP regression checks; synthetic clocks/keys, no LAN, Codex or device execution."""

from __future__ import annotations

import contextlib
from dataclasses import replace
import errno
import hashlib
import io
import json
import os
from pathlib import Path
import sqlite3
import sys
import tempfile
import threading
import time
import unittest
from unittest.mock import Mock, patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "cody-desktop/plugins/cody-codex-plugin/mcp"))
from scripts.common.cody_native_checks import compile_command, run_stage
from scripts.common.cody_host_compiler import prepare_host_compiler
from scripts.checks.verify_power_policy import function_text
import ccp_server as ccp
import ccp_activity as activity
import ccp_account_limits as account_limits
import ccp_runtime as runtime
import ccp_windows as windows
import ccp_interactions as interactions
import ccp_technical as technical_metadata
import ccp_security as security
import ccp_pricing as pricing
import ccp_usage as native_usage
import ccp_chat_title as native_title
import ccp_presence as app_presence
import ccp_tool_labels as tool_labels
from cody_ccp_event_vectors import event_vectors


# No parameters: isolate every existing host fixture from the installed native state index.
# Raises OSError when the artifact-owned temporary test home cannot be prepared.
def setUpModule():
    output = ROOT / "artifacts/checks/cody-ccp"
    output.mkdir(parents=True, exist_ok=True)
    temporary = tempfile.TemporaryDirectory(dir=output)
    unittest.addModuleCleanup(temporary.cleanup)
    environment = patch.dict(os.environ, {"CODEX_HOME": temporary.name})
    environment.start()
    unittest.addModuleCleanup(environment.stop)


# link_key: Synthetic retained key belonging to the READY target.
# ready: Exact broker challenge packet produced by the real responder.
# Raises ValueError for a malformed READY envelope.
def committed_for_ready(link_key, ready):
    kind, fields = ccp.parse_datagram(ready)
    names = ("device", "pc", "nonce", "challenge", "address", "port")
    if kind != "READY" or set(fields) != {*names, "proof"}:
        raise ValueError("Fixture requires the exact fresh READY challenge")
    values = [fields[name] for name in names]
    return ccp.encode_datagram("COMMITTED", list(zip(names, values))
        + [("proof", ccp.make_proof(link_key, "committed-v2", *values))])


# responder: Real broker responder whose UDP socket is a Mock.
# link_key: Synthetic retained device key.
# source: Device endpoint that requested the latest READY.
# Raises ValueError or the original responder failure if challenge admission fails.
def acknowledge_ready(responder, link_key, source):
    ready = responder._socket.sendto.call_args.args[0]
    committed = committed_for_ready(link_key, ready)
    responder._handle_datagram(committed, source)
    return committed


class CcpContractTests(unittest.TestCase):
    # self: Host fixture whose filesystem writes are confined to artifacts/.
    # Raises OSError if the bounded temporary fixture cannot be created.
    def setUp(self) -> None:
        output = ROOT / "artifacts/checks/cody-ccp"
        output.mkdir(parents=True, exist_ok=True)
        temporary = tempfile.TemporaryDirectory(dir=output)
        self.addCleanup(temporary.cleanup)
        environment = patch.dict(ccp.os.environ, {"LOCALAPPDATA": temporary.name})
        environment.start()
        self.addCleanup(environment.stop)
        self.state_path = Path(temporary.name) / "CodyCodexPlugin/state.json"
        # Fixture diagnostics are captured; MCP stdout must stay protocol-only.
        diagnostics = contextlib.redirect_stderr(io.StringIO())
        diagnostics.__enter__()
        self.addCleanup(diagnostics.__exit__, None, None, None)

    # self: Fresh synthetic pairing fixture with mocked DPAPI protection.
    # Raises AssertionError if persisted commissioning is reported as liveness.
    def test_pairing_requires_authenticated_presence(self) -> None:
        state = ccp.StateStore()
        with patch.object(ccp, "protect_secret", return_value="synthetic-protected-key"):
            state.remember_pairing("abcdef012345", bytes(32), "192.0.2.10")
        self.assertFalse(state.public_status()[0]["connected"])
        self.assertEqual(state.public_status()[0]["last_seen_at"], 0.0)
        with patch.object(ccp.time, "monotonic", return_value=100.0):
            state.mark_seen("abcdef012345", "192.0.2.20")
            self.assertTrue(state.public_status()[0]["connected"])
        with patch.object(ccp.time, "monotonic", return_value=110.01):
            self.assertFalse(state.public_status()[0]["connected"])

    # self: Synthetic clock correction fixture.
    # Raises AssertionError if a wall-clock correction changes the liveness lease.
    def test_liveness_ignores_wall_clock_changes(self) -> None:
        state = ccp.StateStore()
        state.records["abcdef012345"] = ccp.PairingRecord("abcdef012345", "synthetic", 1.0)
        with patch.object(ccp.time, "monotonic", return_value=10.0):
            state.mark_seen("abcdef012345", "192.0.2.10")
        with patch.object(ccp.time, "time", return_value=-10000.0):
            with patch.object(ccp.time, "monotonic", return_value=19.0):
                self.assertTrue(state.public_status()[0]["connected"])
            with patch.object(ccp.time, "monotonic", return_value=21.0):
                self.assertFalse(state.public_status()[0]["connected"])

    # self: Existing persisted PC identity fixture.
    # Raises AssertionError if failed reads create or overwrite a PC identity.
    def test_read_failure_preserves_identity(self) -> None:
        ccp.StateStore()
        previous = self.state_path.read_bytes()
        with patch.object(ccp.Path, "read_text", side_effect=PermissionError("synthetic denied")):
            with self.assertRaisesRegex(RuntimeError, "state read failed"):
                ccp.StateStore()
        self.assertEqual(self.state_path.read_bytes(), previous)

    # self: Malformed persisted JSON fixture.
    # Raises AssertionError if duplicate fields are accepted or repaired.
    def test_duplicate_persisted_identity_is_rejected(self) -> None:
        ccp.StateStore()
        first_identity = "a" * 32
        second_identity = "b" * 32
        malformed = (
            '{"version":1,"pc_id":"' + first_identity
            + '","pc_id":"' + second_identity + '","records":[]}'
        )
        self.state_path.write_text(malformed, encoding="utf-8")
        with self.assertRaisesRegex(RuntimeError, "duplicate field"):
            ccp.StateStore()
        self.assertEqual(self.state_path.read_text(encoding="utf-8"), malformed)

    # self: Mocked occupied listener fixture; no socket is created.
    # Raises AssertionError if a rejected second instance touches persistent state.
    def test_listener_ownership_precedes_state_access(self) -> None:
        failure = OSError("synthetic occupied port")
        with patch.object(ccp.os, "name", "nt"):
            with patch.object(ccp, "open_companion_listener", side_effect=failure):
                with patch.object(ccp, "StateStore") as state_constructor:
                    with self.assertRaises(OSError) as raised:
                        ccp.CcpService()
                    self.assertIs(raised.exception, failure)
                    state_constructor.assert_not_called()

    # self: Mocked listener and failed identity load fixture.
    # Raises AssertionError if startup leaks ownership or hides the original error.
    def test_state_failure_releases_listener(self) -> None:
        listener = Mock()
        failure = RuntimeError("synthetic corrupt state")
        with patch.object(ccp.os, "name", "nt"):
            with patch.object(ccp, "open_companion_listener", return_value=listener):
                with patch.object(ccp, "StateStore", side_effect=failure):
                    with self.assertRaises(RuntimeError) as raised:
                        ccp.CcpService()
        self.assertIs(raised.exception, failure)
        listener.close.assert_called_once_with()

    # self: Mocked failed responder fixture; no thread or network runs.
    # Raises AssertionError if a dead listener can still produce a successful status result.
    def test_listener_failure_is_a_structured_tool_error(self) -> None:
        service = Mock()
        service.responder.require_running.side_effect = OSError("synthetic receive failed")
        result = ccp.handle_request(
            {
                "id": 7,
                "method": "tools/call",
                "params": {"name": "ccp_connection_status", "arguments": {}},
            },
            service,
        )
        self.assertTrue(result["result"]["isError"])
        self.assertIn("synthetic receive failed", result["result"]["structuredContent"]["error"])
        service.state.public_status.assert_not_called()

    # self: Real status tool with one canonical owner boundary and two retained device records.
    # Raises AssertionError if status resamples, changes identity/age or omits technical metadata.
    def test_connection_status_returns_one_atomic_activity_technical_bundle(self):
        service = Mock()
        service.state.pc_id = "a" * 32
        service.state.public_status.return_value = [{"device_id": "device-a"}, {"device_id": "device-b"}]
        service.notifications_error = None
        service.responder.clock.setup_status.return_value = {}
        activity_fields = {"chat": "b" * 64, "revision": "0000000000000007", "phase": "working"}
        technical_fields = {"chat": activity_fields["chat"], "revision": activity_fields["revision"],
                            "used": "1234", "capacity": "475000", "cumulative": "678901",
                            "input": "1200", "output": "34", "usageage": "9876"}
        service.activity.snapshot_bundle.return_value = (activity_fields, technical_fields)
        result = ccp.call_tool(service, "ccp_connection_status", {})["structuredContent"]
        service.activity.snapshot_bundle.assert_called_once_with()
        service.activity.snapshot.assert_not_called()
        self.assertEqual(result["count"], 2)
        for device in ("device-a", "device-b"):
            self.assertEqual(result["activity"][device], activity_fields)
            self.assertEqual(result["technical"][device], technical_fields)
            self.assertEqual(result["technical"][device]["chat"], result["activity"][device]["chat"])
            self.assertEqual(result["technical"][device]["revision"], result["activity"][device]["revision"])

    # self: Synthetic authenticated rediscovery fixture; the UDP socket is a mock.
    # Raises AssertionError if FIND alone marks presence or READY loses endpoint binding.
    def test_presence_requires_verified_find_and_fresh_committed(self) -> None:
        state = Mock()
        state.pc_id = "a" * 32
        link_key = bytes(range(32))
        state.retained_keys.return_value = ccp.RetainedKeys(link_key, None)
        responder = ccp.CompanionResponder(state, Mock(), ccp.ActivityStore())
        device_id = "abcdef012345"
        nonce = "b" * 32
        fields = [("device", device_id), ("pc", state.pc_id), ("nonce", nonce)]
        invalid = ccp.encode_datagram("FIND", fields + [("proof", "0" * 64)])
        with self.assertRaisesRegex(ValueError, "proof does not match"):
            responder._handle_datagram(invalid, ("192.0.2.10", ccp.DEVICE_PORT))
        state.mark_seen.assert_not_called()
        responder._socket.sendto.assert_not_called()

        proof = ccp.make_proof(link_key, "find", device_id, state.pc_id, nonce)
        valid = ccp.encode_datagram("FIND", fields + [("proof", proof)])
        responder._handle_datagram(valid, ("192.0.2.10", ccp.DEVICE_PORT))
        payload, destination = responder._socket.sendto.call_args.args
        kind, response = ccp.parse_datagram(payload)
        self.assertEqual(kind, "READY")
        self.assertEqual(response["nonce"], nonce)
        names = ("device", "pc", "nonce", "challenge", "address", "port")
        self.assertEqual(set(response), {*names, "proof"})
        self.assertRegex(response["challenge"], r"^[0-9a-f]{32}$")
        self.assertEqual((response["address"], response["port"]), ("192.0.2.10", str(ccp.DEVICE_PORT)))
        expected_proof = ccp.make_proof(link_key, "ready-v2", *(response[name] for name in names))
        self.assertEqual(response["proof"], expected_proof)
        self.assertEqual(destination, ("192.0.2.10", ccp.DEVICE_PORT))
        state.mark_seen.assert_not_called()
        state.confirm_device_choice.assert_not_called()
        acknowledge_ready(responder, link_key, destination)
        state.mark_seen.assert_called_once_with(device_id, "192.0.2.10")

    # self: Synthetic pairing fixture with mocked exchanges and persistence.
    # Raises AssertionError if one-sided persistence becomes a successful pairing result.
    def test_active_confirmation_is_required_for_pairing_success(self) -> None:
        service = ccp.CcpService.__new__(ccp.CcpService)
        service.state = Mock(pc_id="a" * 32)
        offer = ccp.Offer(
            address="192.0.2.10",
            request_id="a" * 16,
            device_id="abcdef012345",
            session_id="a" * 8,
            salt="a" * 32,
            tag="a" * 64,
            received_at=1.0,
        )
        service._offers = {(offer.device_id, offer.session_id): offer}
        service._offers_lock = threading.Lock()
        service._pairing_lock = threading.Lock()
        service._matching_offers = Mock(return_value=[(offer, bytes(32))])
        operations = Mock()
        service._exchange_pairing_request = operations.device_saved
        service.state.stage_pairing = operations.pc_candidate
        service.state.confirm_device_choice = operations.pc_committed
        service._exchange_confirmation = operations.active
        operations.active.side_effect = TimeoutError("synthetic missing ACTIVE")
        with self.assertRaisesRegex(TimeoutError, "missing ACTIVE"):
            service.pair("ABCDEF")
        completed_steps = [call[0] for call in operations.mock_calls]
        self.assertEqual(completed_steps, ["pc_candidate", "device_saved", "active"])

    # self: Isolated transaction fixture; DPAPI alone is replaced by a reversible synthetic encoding.
    # Returns a real StateStore with an existing active association and two distinct fixture keys.
    def transaction_fixture(self):
        for replacement in (patch.object(ccp, "protect_secret", side_effect=lambda value, description: value.hex()),
                            patch.object(ccp, "unprotect_secret", side_effect=bytes.fromhex)):
            replacement.start()
            self.addCleanup(replacement.stop)
        state = ccp.StateStore()
        old_key, new_key = bytes(range(32)), bytes(reversed(range(32)))
        state.remember_pairing("abcdef012345", old_key, "127.0.0.1")
        return state, old_key, new_key

    # self: Durable old/new associations across a process restart.
    # Raises AssertionError if staging overwrites the active file or silently admits a second candidate.
    def test_pending_pairing_preserves_old_record_and_requires_explicit_replacement(self):
        state, old_key, new_key = self.transaction_fixture()
        active_bytes = self.state_path.read_bytes()
        state.stage_pairing("abcdef012345", new_key, "127.0.0.1")
        self.assertEqual(self.state_path.read_bytes(), active_bytes)
        restarted = ccp.StateStore()
        self.assertEqual(restarted.retained_keys("abcdef012345"), ccp.RetainedKeys(old_key, new_key))
        status = restarted.public_status()[0]
        self.assertTrue(status["pairing_pending"])
        self.assertTrue(status["retained_pairing"])
        with self.assertRaisesRegex(ValueError, "unresolved pairing candidate"):
            restarted.admit_pairing("abcdef012345", False)
        restarted.stage_pairing("abcdef012345", bytes(32), "127.0.0.1", True)
        self.assertEqual(restarted.retained_keys("abcdef012345").active, old_key)

    # self: Failure after active persistence but before candidate-file cleanup.
    # Raises AssertionError if partial failure reports success or prevents idempotent restart recovery.
    def test_pending_cleanup_failure_is_explicit_and_recoverable(self):
        state, _, new_key = self.transaction_fixture()
        state.stage_pairing("abcdef012345", new_key, "127.0.0.1")
        with patch.object(state, "_save_pending_locked", side_effect=RuntimeError("synthetic cleanup denied")):
            with self.assertRaisesRegex(RuntimeError, "cleanup denied"):
                state.confirm_device_choice("abcdef012345", new_key, new_key)
        restarted = ccp.StateStore()
        self.assertEqual(restarted.retained_keys("abcdef012345"), ccp.RetainedKeys(new_key, new_key))
        restarted.confirm_device_choice("abcdef012345", new_key, new_key)
        self.assertEqual(restarted.retained_keys("abcdef012345"), ccp.RetainedKeys(new_key, None))

    # self: Old-key messages from a retained association, including authenticated recorded replays.
    # Raises AssertionError if a previous key authorizes deleting a newer unresolved candidate.
    def test_old_key_commit_keeps_pending_candidate_and_previous_link(self):
        state, old_key, new_key = self.transaction_fixture()
        state.stage_pairing("abcdef012345", new_key, "127.0.0.1")
        state.confirm_device_choice("abcdef012345", old_key, new_key)
        self.assertEqual(state.retained_keys("abcdef012345"), ccp.RetainedKeys(old_key, new_key))
        with self.assertRaisesRegex(ValueError, "unresolved pairing candidate"):
            state.admit_pairing("abcdef012345", False)

    # self: Real HMAC responder with a private, isolated state owner.
    # Raises AssertionError if FIND promotes a candidate, or forged/stale COMMITTED is accepted.
    def test_committed_requires_nonce_source_proof_and_current_candidate(self):
        state, old_key, new_key = self.transaction_fixture()
        state.stage_pairing("abcdef012345", new_key, "127.0.0.1")
        responder = ccp.CompanionResponder(state, Mock(), ccp.ActivityStore())
        source = ("127.0.0.1", ccp.DEVICE_PORT)
        values = ["abcdef012345", state.pc_id, "b" * 32]
        fields = list(zip(("device", "pc", "nonce"), values))
        find = ccp.encode_datagram("FIND", fields + [("proof", ccp.make_proof(new_key, "find", *values))])
        responder._handle_datagram(find, source)
        committed = committed_for_ready(new_key, responder._socket.sendto.call_args.args[0])
        self.assertEqual(state.retained_keys(values[0]), ccp.RetainedKeys(old_key, new_key))
        with self.assertRaisesRegex(ValueError, "fresh endpoint challenge"):
            responder._handle_datagram(committed, (source[0], source[1] + 1))
        _, committed_fields = ccp.parse_datagram(committed)
        forged = ccp.encode_datagram("COMMITTED", [(name, "0" * 64 if name == "proof" else value)
            for name, value in committed_fields.items()])
        with self.assertRaisesRegex(ValueError, "proof is invalid"):
            responder._handle_datagram(forged, source)
        state.stage_pairing(values[0], bytes(32), "127.0.0.1", True)
        with self.assertRaisesRegex(ValueError, "superseded candidate"):
            responder._handle_datagram(committed, source)
        self.assertEqual(state.retained_keys(values[0]).active, old_key)

    # self: A durable PC candidate receiving separate fresh challenge acknowledgements.
    # Raises AssertionError if recovery requires a fresh display code or later presence changes the key.
    def test_fresh_committed_retry_preserves_the_promoted_identity(self):
        state, _, new_key = self.transaction_fixture()
        state.stage_pairing("abcdef012345", new_key, "127.0.0.1")
        responder = ccp.CompanionResponder(state, Mock(), ccp.ActivityStore())
        source = ("127.0.0.1", ccp.DEVICE_PORT)
        for nonce in ("a" * 32, "b" * 32):
            values = ["abcdef012345", state.pc_id, nonce]
            fields = list(zip(("device", "pc", "nonce"), values))
            responder._handle_datagram(ccp.encode_datagram("FIND", fields +
                [("proof", ccp.make_proof(new_key, "find", *values))]), source)
            acknowledge_ready(responder, new_key, source)
            self.assertEqual(state.retained_keys(values[0]), ccp.RetainedKeys(new_key, None))

    # self: Isolated real responder using synthetic retained credentials and a mocked socket.
    # Returns its state owner, responder, key, source endpoint and authenticated capability FIND.
    def challenge_fixture(self):
        state = Mock(pc_id="a" * 32)
        key = bytes(range(32))
        state.retained_keys.return_value = ccp.RetainedKeys(key, None)
        responder = ccp.CompanionResponder(state, Mock(), ccp.ActivityStore())
        source = ("192.0.2.10", ccp.DEVICE_PORT)
        values = ["abcdef012345", state.pc_id, "b" * 32]
        find = ccp.encode_datagram("FIND", list(zip(("device", "pc", "nonce"), values))
            + [("activity", "5"), ("events", "3"), ("current", "0" * 32), ("state", "none"), ("event_select", "0" * 32),
               ("proof", ccp.make_proof(key, "find-events-activity-v6", *values, "0" * 32, "none", "0" * 32))])
        return state, responder, key, source, find

    # self: Replayed broadcast FIND arriving from a different untrusted endpoint.
    # Raises AssertionError if replay exposes current projections, renews presence or steals the event route.
    def test_replayed_find_cannot_replace_the_authenticated_peer(self):
        state, responder, key, source, find = self.challenge_fixture()
        responder._handle_datagram(find, source)
        original_commit = acknowledge_ready(responder, key, source)
        original_peer = responder._event_peers["abcdef012345"]
        responder._socket.reset_mock()
        attacker = ("192.0.2.99", ccp.DEVICE_PORT)
        responder._handle_datagram(find, attacker)
        packets = [ccp.parse_datagram(call.args[0])[0] for call in responder._socket.sendto.call_args_list]
        self.assertEqual(packets, ["READY"])
        self.assertEqual(responder._event_peers["abcdef012345"], original_peer)
        state.mark_seen.assert_called_once_with("abcdef012345", source[0])
        with self.assertRaisesRegex(ValueError, "fresh endpoint challenge"):
            responder._handle_datagram(original_commit, attacker)
        self.assertEqual(len(responder._socket.sendto.call_args_list), 1)

    # self: A consumed genuine COMMITTED envelope and a retained authenticated association.
    # Raises AssertionError if replay repeats persistence, liveness or current projections.
    def test_committed_challenge_is_single_use(self):
        state, responder, key, source, find = self.challenge_fixture()
        responder._handle_datagram(find, source)
        committed = acknowledge_ready(responder, key, source)
        responder._socket.reset_mock()
        with self.assertRaisesRegex(ValueError, "fresh endpoint challenge"):
            responder._handle_datagram(committed, source)
        state.confirm_device_choice.assert_called_once()
        state.mark_seen.assert_called_once()
        responder._socket.sendto.assert_not_called()

    # self: A fresh broker challenge followed by delayed device proof of possession.
    # Raises AssertionError if an expired challenge creates presence or exposes current projections.
    def test_committed_challenge_expires_without_presence(self):
        state, responder, key, source, find = self.challenge_fixture()
        with patch.object(ccp.time, "monotonic", return_value=100.0):
            responder._handle_datagram(find, source)
            committed = committed_for_ready(key, responder._socket.sendto.call_args.args[0])
        with patch.object(ccp.time, "monotonic", return_value=100.0 + ccp.CHALLENGE_TIMEOUT_SECONDS + .001):
            with self.assertRaisesRegex(ValueError, "fresh endpoint challenge"):
                responder._handle_datagram(committed, source)
        state.mark_seen.assert_not_called()
        state.confirm_device_choice.assert_not_called()
        self.assertEqual(responder._event_peers, {})

    # self: Persistence failure after an otherwise valid fresh challenge acknowledgement.
    # Raises AssertionError if a failed commit publishes data or its consumed envelope can be retried.
    def test_failed_committed_persistence_consumes_the_challenge(self):
        state, responder, key, source, find = self.challenge_fixture()
        responder._handle_datagram(find, source)
        committed = committed_for_ready(key, responder._socket.sendto.call_args.args[0])
        state.confirm_device_choice.side_effect = RuntimeError("synthetic persistence denied")
        responder._socket.reset_mock()
        with self.assertRaisesRegex(RuntimeError, "persistence denied"):
            responder._handle_datagram(committed, source)
        with self.assertRaisesRegex(ValueError, "fresh endpoint challenge"):
            responder._handle_datagram(committed, source)
        state.mark_seen.assert_not_called()
        responder._socket.sendto.assert_not_called()

    # self: Partial local storage where the candidate file survived but its PC identity did not.
    # Raises AssertionError if startup creates an unrelated PC identity over ambiguous state.
    def test_orphan_candidate_store_does_not_create_a_new_identity(self):
        ccp.StateStore()
        self.state_path.unlink()
        with self.assertRaisesRegex(RuntimeError, "active identity is missing"):
            ccp.StateStore()
        self.assertFalse(self.state_path.exists())

    # self: Source-only plugin catalog fixture.
    # Raises AssertionError if packaging versions, local paths or MCP entrypoints diverge.
    def test_local_plugin_entrypoints_agree(self) -> None:
        plugin_root = ROOT / "cody-desktop/plugins/cody-codex-plugin"
        marketplace = json.loads((ROOT / ".agents/plugins/marketplace.json").read_text(encoding="utf-8"))
        entry = marketplace["plugins"][0]
        self.assertEqual((ROOT / entry["source"]["path"]).resolve(), plugin_root.resolve())
        manifest_path = plugin_root / ".codex-plugin/plugin.json"
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
        self.assertEqual(manifest["version"], ccp.SERVER_VERSION)
        for wiring_path in ("mcp.json", ".mcp.json"):
            wiring = json.loads((plugin_root / wiring_path).read_text(encoding="utf-8"))["mcpServers"]["ccp"]
            self.assertEqual(wiring["cwd"], ".")
            self.assertEqual(wiring["args"], ["-B", "./mcp/ccp_server.py", "--stdio"])
            # Native Codex resolves cwd relative to the installed plugin, but passes
            # arguments literally. Shell-style placeholders are not valid paths.
            launch_cwd = (plugin_root / wiring["cwd"]).resolve()
            self.assertTrue(launch_cwd.is_dir())
            entrypoint = (launch_cwd / wiring["args"][1]).resolve()
            self.assertEqual(entrypoint, (plugin_root / "mcp/ccp_server.py").resolve())
            self.assertTrue(entrypoint.is_file())


class ProjectionDeliveryTests(unittest.TestCase):
    # self: Real responder with independent packet capture, active association and virtual clock.
    def setUp(self):
        self.device = "abcdef012345"
        self.pc = "a" * 32
        self.key = bytes(range(32))
        self.source = ("192.0.2.30", ccp.DEVICE_PORT)
        self.state = Mock(pc_id=self.pc)
        self.state.retained_keys.return_value = ccp.RetainedKeys(self.key, None)
        self.state.state_active_key.return_value = (self.key, "test-stamp")
        self.listener = Mock()
        self.state.send_bound_state.side_effect = lambda device, stamp, sock, payload, endpoint: sock.sendto(payload, endpoint)
        self.responder = ccp.CompanionResponder(self.state, self.listener, activity.ActivityStore())
        self.now = 100.0
        timer = patch.object(ccp.time, "monotonic", side_effect=lambda: self.now)
        timer.start()
        self.addCleanup(timer.stop)

    # nonce: Fresh physical poll challenge.
    # early_cap: Deliver the capability before COMMITTED to exercise UDP reordering.
    # Returns exact captured packet fields for this handshake.
    def begin(self, nonce, early_cap=False):
        self.nonce = nonce
        values = [self.device, self.pc, nonce]
        packet = ccp.encode_datagram("FIND", list(zip(("device", "pc", "nonce"), values))
            + [("activity", "5"), ("proof", ccp.make_proof(self.key, "find-activity-v5", *values))])
        self.responder._handle_datagram(packet, self.source)
        ready = self.listener.sendto.call_args.args[0]
        if early_cap:
            self.receipt("ready", "-")
        self.responder._handle_datagram(committed_for_ready(self.key, ready), self.source)
        return {kind.lower(): fields for kind, fields in (
            ccp.parse_datagram(call.args[0]) for call in self.listener.sendto.call_args_list[-2:])}

    # part: Ready capability or the specific applied snapshot.
    # tag: Original signed packet proof, absent for the capability.
    # source: Optional wrong endpoint.
    # nonce: Optional stale heartbeat identity.
    # Raises ValueError on genuine responder rejection.
    def receipt(self, part, tag, source=None, nonce=None):
        values = [self.device, self.pc, nonce or self.nonce, part]
        ack = ccp.encode_datagram("PROJACK", list(zip(("device", "pc", "nonce", "part"), values))
            + [("proof", ccp.make_proof(self.key, "projection-ack-v1", *values, tag))])
        self.responder._handle_datagram(ack, source or self.source)

    # self: Advance the worker clock beyond one retry deadline.
    # Returns only newly transmitted ACTIVITY or TECH bytes, in publication order.
    def tick(self):
        self.listener.reset_mock()
        self.now += ccp.PROJECTION_RETRY_SECONDS + 0.01
        self.responder._retry_projections(self.now)
        return [call.args[0] for call in self.listener.sendto.call_args_list]

    # nonce: New authenticated device poll.
    # ready: Signed capability sent before COMMITTED or omitted to model an older device.
    # Raises original protocol errors if handshake, source, or proofs are invalid.
    # before_commit: Optional injection of reordered capability datagrams or a first-send failure.
    # missing: Packets the peer failed to receive and therefore cannot acknowledge.
    def begin_counter_poll(self, nonce, ready="ready2", before_commit=None, missing=()):
        self.nonce = nonce
        empty_id = "0" * 32
        identity = [self.device, self.pc, nonce]
        fields = list(zip(("device", "pc", "nonce"), identity))
        fields += [("activity", "5"), ("events", "3"), ("current", empty_id),
                   ("state", "none"), ("event_select", empty_id)]
        tag = ccp.make_proof(self.key, "find-events-activity-v6", *identity, empty_id, "none", empty_id)
        self.responder._handle_datagram(ccp.encode_datagram("FIND", fields + [("proof", tag)]), self.source)
        committed = committed_for_ready(self.key, self.listener.sendto.call_args.args[0])
        if ready:
            self.receipt(ready, "-")
        if before_commit is not None:
            before_commit()
        self.responder._handle_datagram(committed, self.source)
        for call in self.listener.sendto.call_args_list:
            kind, data = ccp.parse_datagram(call.args[0])
            if kind in {"TECH", "ACTIVITY"} and data["nonce"] == nonce and kind not in missing:
                self.receipt(kind.lower(), data["proof"])
        self.listener.reset_mock()

    # version: Authenticated allowance or voucher request for the current poll.
    # Returns only datagrams sent in direct response to this request.
    def request_counters(self, version):
        self.listener.reset_mock()
        identity = [self.device, self.pc, self.nonce, version]
        kind = {"1": "ALLOWANCECAP", "3": "ALLOWANCECAP3", "4": "VOUCHERCAP"}[version]
        packet = ccp.encode_datagram(kind, list(zip(("device", "pc", "nonce", "allowance"), identity))
                                     + [("proof", ccp.make_proof(self.key, "allowance-cap-v1", *identity))])
        self.responder._handle_datagram(packet, self.source)
        return [call.args[0] for call in self.listener.sendto.call_args_list]

    # nonce: Correlation ID to sign with the complete LAN profile FIND contract.
    # source: Optional alternate socket endpoint for a profile request.
    # Returns the unmodified READY challenge from the real responder.
    def profile_ready(self, nonce, source=None, version="1", speech="0"):
        self.nonce = nonce
        empty = "0" * 32
        identity = [self.device, self.pc, nonce]
        fields = list(zip(("device", "pc", "nonce"), identity))
        fields += [("activity", "5"), ("events", "3"), ("current", empty), ("state", "none"),
                   ("event_select", empty), ("speech", speech), ("speech_ack", "-"), ("profile", version)]
        proof = ccp.make_proof(self.key, "find-profile-v" + version, *identity, empty, "none", empty, speech, "-", version)
        self.responder._handle_datagram(ccp.encode_datagram("FIND", fields + [("proof", proof)]), source or self.source)
        ready = self.listener.sendto.call_args.args[0]
        kind, fields = ccp.parse_datagram(ready)
        self.assertEqual(kind, "READY")
        self.assertEqual(set(fields), {"device", "pc", "nonce", "challenge", "address", "port", "proof"})
        return ready

    # ready: Unchanged canonical challenge captured from the broker's socket.
    # settings: Optional profile fields to sign, overriding the physical defaults used by this fixture.
    # Returns the COMMITTED packet signed in the distinct compact profile domain.
    def profile_commit(self, ready, **settings):
        fields = ccp.parse_datagram(ready)[1]
        names = ("device", "pc", "nonce", "challenge", "address", "port")
        envelope = [(name, fields[name]) for name in names]
        profile = {"profile": "1", "companion": "1", "clock": "2", "name": "1", "offset": "0", "dismiss": "0" * 32}
        profile.update(settings)
        envelope.extend(profile.items())
        proof = ccp.make_proof(self.key, "committed-profile-v" + profile["profile"], *(value for _, value in envelope))
        return ccp.encode_datagram("COMMITTED", envelope + [("proof", proof)])

    # self: Two negotiated receiver versions, including a real authenticated preview with audio off.
    # Raises AssertionError for a privacy, provenance, fallback or AEAD interoperability regression.
    def test_only_profile_two_receives_a_ticket_bound_encrypted_preview(self):
        try:
            from cryptography.hazmat.primitives.ciphers.aead import AESGCM
            from cryptography.exceptions import InvalidTag
        except ImportError:
            self.skipTest("AES-GCM provider is unavailable in this interpreter")
        preview = interactions.ReplyPreview("Which counter?", "Weekly credits.", False, True)
        message = interactions.EventPayload(interactions.EventKind.REPLY_READY, "Cody", "Chat waiting",
                                            "Device review", origin_title="Device review")
        association = hashlib.sha256(self.key).hexdigest()
        ticket = self.responder._requests.enqueue(self.device, message, "LAN", association_id=association,
                                                  native_session="source-chat", reply_preview=preview)
        base = bytes.fromhex(interactions.encode_payload(message))
        for version, nonce in (("1", "8" * 32), ("2", "9" * 32)):
            ready = self.profile_ready(nonce, version=version)
            self.listener.reset_mock()
            if version == "2":
                with self.assertRaises(ValueError):
                    self.responder._handle_datagram(self.profile_commit(ready, profile="1"), self.source)
            self.responder._handle_datagram(self.profile_commit(ready, profile=version), self.source)
            event, = [ccp.parse_datagram(call.args[0])[1] for call in self.listener.sendto.call_args_list
                      if call.args[0].startswith(b"CCP1|EVENT|")]
            self.assertEqual(event["id"], ticket["request_id"])
            binary = bytes.fromhex(event["data"])
            if version == "1":
                self.assertEqual(binary, base)
                continue
            self.assertEqual(binary[:len(base)], b"\x07" + base[1:])
            length = int.from_bytes(binary[len(base):len(base) + 2], "big")
            iv = binary[len(base) + 2:len(base) + 14]
            sealed = binary[len(base) + 14:]
            self.assertEqual(len(sealed), length + 16)
            self.assertNotIn(preview.prompt.encode(), binary)
            self.assertNotIn(preview.answer.encode(), binary)
            domain = b"cody-reply-preview-v1|" + self.device.encode()
            cipher = AESGCM(ccp.hmac.digest(self.key, domain, "sha256"))
            aad = domain + b"|" + ticket["request_id"].encode()
            self.assertEqual(cipher.decrypt(iv, sealed, aad),
                             bytes((2, 14, 15)) + b"Which counter?Weekly credits.")
            with self.assertRaises(InvalidTag):
                cipher.decrypt(iv, sealed, aad + b"x")
            with self.assertRaises(InvalidTag):
                cipher.decrypt(iv, sealed[:-1] + bytes((sealed[-1] ^ 1,)), aad)
            # Sound can append its own encrypted segment without replacing the screen preview.
            voiced = bytes.fromhex(ccp.seal_reply_event(event["data"], "Spoken", self.key,
                                                         self.device, ticket["request_id"], 0, 1))
            self.assertEqual(voiced[:len(binary)], binary)
            self.assertEqual(voiced[len(binary):len(binary) + 6], bytes((0, 0, 0, 1, 0, 6)))

    # self: The physical profile is negotiated solely by FIND, READY and COMMITTED.
    # Raises AssertionError if counters, settings, applied receipts or an individual retry require separate CAP packets.
    def test_profile_delivers_and_retries_unacknowledged_counters(self):
        self.responder.app_presence.lease("profile-test", self.now)
        reader = self.responder._account_usage = Mock()
        reader.request.return_value = account_limits.AccountObservation(
            details=account_limits.AccountDetails(self.now - 5, credits=8_293_000))
        reader.voucher_details.return_value = None
        ready = self.profile_ready("a" * 32)
        self.assertEqual(self.listener.sendto.call_count, 1)
        self.state.mark_seen.assert_not_called()
        reader.request.assert_not_called()
        self.listener.reset_mock()
        self.responder._handle_datagram(self.profile_commit(ready, offset="1"), self.source)
        self.state.mark_seen.assert_called_once_with(self.device, self.source[0])
        self.assertEqual(self.responder._event_peers[self.device].source, self.source)
        self.assertEqual(self.responder._app_peers[self.device].nonce, self.nonce)
        self.assertEqual(self.responder.clock._peers[self.device].nonce, self.nonce)
        self.assertEqual(self.responder.names._peers[self.device].nonce, self.nonce)
        self.assertEqual(self.responder.pc_alert_capability(self.device), "confirmed")
        self.assertEqual(self.responder._debug_peers[self.device].nonce, self.nonce)
        self.assertEqual(self.responder.animations._peers[self.device].nonce, self.nonce)
        outgoing = {}
        for call in self.listener.sendto.call_args_list:
            packet, endpoint = call.args
            self.assertEqual(endpoint, self.source)
            kind, fields = ccp.parse_datagram(packet)
            outgoing[kind] = (packet, fields)
        self.assertEqual(outgoing["INBOX"][1]["requested"], "1")
        amounts = outgoing["ACCOUNT2"][1]
        self.assertEqual((amounts["credits"], amounts["age"]), ("8293000", "5000"))
        self.assertEqual(set(self.responder.projection_delivery(self.device)["parts"]),
                         {"activity", "tech", "allowance", "account2", "vouchers"})
        for part in ("activity", "tech", "allowance", "vouchers"):
            self.receipt(part, outgoing[part.upper()][1]["proof"])
        self.assertEqual(self.tick(), [outgoing["ACCOUNT2"][0]])
        self.receipt("account2", amounts["proof"])
        self.assertEqual(self.tick(), [])
        statuses = self.responder.projection_delivery(self.device)["parts"]
        self.assertTrue(all(part["applied"] for part in statuses.values()))
        self.assertEqual(statuses["account2"]["attempts"], 2)
        reader.request.assert_called_once()
        reader.voucher_details.assert_called_once()

    # self: Independent socket failures for the optional publications preceding the counter snapshots.
    # Raises AssertionError if an optional send failure aborts the confirmed heartbeat or its remaining publications.
    def test_profile_send_errors_preserve_confirmation_and_counters(self):
        self.assertTrue(self.responder._admission.admit(self.source[0]))
        ready = self.profile_ready("9" * 32)
        seen = []

        def send(packet, endpoint):
            kind, _ = ccp.parse_datagram(packet)
            seen.append(kind)
            if kind in {"EVENT", "APPSTATE", "INBOX"}:
                raise OSError("synthetic optional publication failure")
            return len(packet)

        self.listener.sendto.side_effect = send
        self.responder._report_rejection = Mock()
        self.responder._handle_datagram(self.profile_commit(ready), self.source)
        self.state.mark_seen.assert_called_once_with(self.device, self.source[0])
        self.assertEqual(self.responder._admission._sources[self.source[0]].confirmed_port, self.source[1])
        self.assertEqual([kind for kind in seen if kind not in {"ACTIVITY", "TECH"}],
                         ["EVENT", "APPSTATE", "INBOX", "ALLOWANCE", "ACCOUNT2", "VOUCHERS"])
        operations = [call.args[0] for call in self.responder._report_rejection.call_args_list]
        self.assertEqual(operations, ["profile event", "profile app", "profile inbox"])
        self.assertEqual(set(self.responder.projection_delivery(self.device)["parts"]),
                         {"activity", "tech", "allowance", "account2", "vouchers"})

    # self: Endpoint, signed profile options, domain selection and one-use challenge are independently checked.
    # Raises AssertionError if an unconfirmed or replayed profile publishes any fresh data.
    def test_profile_binds_settings_endpoint_domain_and_challenge(self):
        ready = self.profile_ready("b" * 32)
        self.listener.reset_mock()
        committed = self.profile_commit(ready, companion="0", clock="0", name="0")
        altered = committed.replace(b"|offset=0|", b"|offset=1|")
        self.assertNotEqual(altered, committed)
        wrong_port = (self.source[0], self.source[1] + 1)
        for message, source in ((altered, self.source), (committed, wrong_port),
                                (committed_for_ready(self.key, ready), self.source)):
            with self.subTest(message=message.split(b"|")[1], source=source), self.assertRaises(ValueError):
                self.responder._handle_datagram(message, source)
            self.listener.sendto.assert_not_called()
            self.state.mark_seen.assert_not_called()
        self.responder._handle_datagram(committed, self.source)
        self.state.mark_seen.assert_called_once()
        self.assertNotIn(self.device, self.responder.clock._peers)
        self.assertNotIn(self.device, self.responder.names._peers)
        self.assertNotIn(self.device, self.responder.animations._peers)
        self.assertNotIn(self.device, self.responder._debug_peers)
        self.assertEqual(self.responder.pc_alert_capability(self.device), "unknown")
        self.listener.reset_mock()
        with self.assertRaises(ValueError):
            self.responder._handle_datagram(committed, self.source)
        self.listener.sendto.assert_not_called()
        self.state.mark_seen.assert_called_once()

    # self: The old presence wire contract and compact LAN negotiation have distinct proof domains.
    # Raises AssertionError if a legacy challenge is upgraded or a compact profile is negotiated on loopback.
    def test_legacy_find_excludes_profile_upgrade_and_loopback(self):
        with self.assertRaises(ValueError):
            self.profile_ready("c" * 32, ("127.0.0.1", self.source[1]))
        self.listener.sendto.assert_not_called()
        self.nonce = "d" * 32
        values = [self.device, self.pc, self.nonce]
        fields = list(zip(("device", "pc", "nonce"), values))
        find = ccp.encode_datagram("FIND", fields + [("proof", ccp.make_proof(self.key, "find", *values))])
        self.responder._handle_datagram(find, self.source)
        ready = self.listener.sendto.call_args.args[0]
        self.listener.reset_mock()
        with self.assertRaises(ValueError):
            self.responder._handle_datagram(self.profile_commit(ready), self.source)
        self.state.mark_seen.assert_not_called()
        self.responder._handle_datagram(committed_for_ready(self.key, ready), self.source)
        self.state.mark_seen.assert_called_once()

    # self: The serialized receive loop gets two authenticated presence polls around a burst of ordinary packets.
    # Raises AssertionError if normal traffic spends control tokens or a successfully committed endpoint is forgotten.
    def test_ingress_preserves_authenticated_heartbeat_after_ordinary_traffic(self):
        def incoming():
            for cycle, nonce in enumerate(("e" * 32, "f" * 32)):
                if cycle:
                    for _ in range(int(security.SOURCE_PACKET_BURST) + 4):
                        yield b"CCP1|NOOP", self.source
                values = [self.device, self.pc, nonce]
                fields = list(zip(("device", "pc", "nonce"), values))
                yield ccp.encode_datagram("FIND", fields + [("proof", ccp.make_proof(self.key, "find", *values))]), self.source
                ready = self.listener.sendto.call_args.args[0]
                yield committed_for_ready(self.key, ready), self.source
            self.responder._stop.set()
            raise ccp.socket.timeout()

        self.listener.recvfrom.side_effect = incoming()
        self.responder._report_rejection = Mock()
        self.responder._run()
        self.assertEqual(self.state.mark_seen.call_count, 2)
        self.assertEqual(self.responder._admission.liveness_reserved, 2)
        self.assertEqual(self.responder._admission.liveness_drops, 0)
        self.assertGreater(self.responder._admission.other_drops, 0)

    # self: Loss of data and of one ACK are independent of newer source observations.
    # Raises AssertionError if mutation, duplicate capabilities, or stale receipts change a delivery.
    def test_counter_loss_independent_receipts_and_supersession(self):
        self.responder.app_presence.snapshot = Mock(return_value=Mock(state=ccp.AppState.OPEN))
        details = account_limits.AccountDetails(self.now - 5, credits=8_293_000)
        reader = Mock()
        reader.request.return_value = account_limits.AccountObservation(details=details)
        reader.voucher_details.return_value = None
        self.responder._account_usage = reader
        self.begin_counter_poll("d" * 32)
        allowance, account = self.request_counters("3")
        voucher, = self.request_counters("4")
        old = ccp.parse_datagram(account)[1]
        self.assertEqual((old["credits"], old["age"]), ("8293000", "5000"))
        self.receipt("allowance", ccp.parse_datagram(allowance)[1]["proof"])
        reader.request.return_value = account_limits.AccountObservation(details=replace(details, credits=7000))
        self.assertEqual(self.request_counters("3"), [])
        with self.assertRaises(ValueError):
            self.receipt("account2", ccp.parse_datagram(voucher)[1]["proof"])
        self.assertEqual(self.tick(), [account, voucher])
        self.receipt("vouchers", ccp.parse_datagram(voucher)[1]["proof"])
        self.assertEqual(self.tick(), [account])
        self.assertEqual(self.tick(), [])
        self.begin_counter_poll("e" * 32)
        _, newer = self.request_counters("3")
        self.assertEqual(ccp.parse_datagram(newer)[1]["credits"], "7000")
        with self.assertRaises(ValueError):
            self.receipt("account2", old["proof"], nonce="d" * 32)
        self.receipt("account2", ccp.parse_datagram(newer)[1]["proof"])
        self.assertTrue(self.responder.projection_delivery(self.device)["parts"]["account2"]["applied"])

    # self: The peer sends a valid capability twice before COMMITTED and neither arrives afterwards.
    # Raises AssertionError on pre-confirmation disclosure, duplicate upstream reads, or lost capability.
    def test_counter_capabilities_reordered_before_committed(self):
        self.responder.app_presence.snapshot = Mock(return_value=Mock(state=ccp.AppState.OPEN))
        reader = self.responder._account_usage = Mock()
        reader.request.return_value = account_limits.AccountObservation()
        reader.voucher_details.return_value = None

        def reorder():
            for version in ("4", "3", "4", "3"):
                self.assertEqual(self.request_counters(version), [])
            reader.request.assert_not_called()
            reader.voucher_details.assert_not_called()

        self.begin_counter_poll("c" * 32, before_commit=reorder)
        self.assertEqual(set(self.responder.projection_delivery(self.device)["parts"]),
                         {"activity", "tech", "allowance", "account2", "vouchers"})
        self.assertEqual(self.request_counters("3") + self.request_counters("4"), [])
        reader.request.assert_called_once()
        reader.voucher_details.assert_called_once()

    # self: Independent initial sends for ACTIVITY and ALLOWANCE fail at the local socket.
    # Raises AssertionError if another part or the event peer cannot be published after a failed send.
    def test_initial_projection_send_errors_keep_peers_and_other_parts(self):
        self.responder._report_rejection = Mock()
        failed = set()

        def send(packet, endpoint):
            kind, _ = ccp.parse_datagram(packet)
            if kind in {"ACTIVITY", "ALLOWANCE"} and kind not in failed:
                failed.add(kind)
                raise OSError("synthetic initial send failure")
            return len(packet)

        def lose_first_sends():
            self.listener.sendto.side_effect = send

        self.begin_counter_poll("e" * 32, before_commit=lose_first_sends, missing=("ACTIVITY",))
        self.request_counters("3")
        self.assertEqual(failed, {"ACTIVITY", "ALLOWANCE"})
        self.assertEqual(self.responder._report_rejection.call_count, 2)
        statuses = self.responder.projection_delivery(self.device)["parts"]
        self.assertEqual(statuses["account2"], {"applied": False, "attempts": 1})
        self.assertEqual({ccp.parse_datagram(packet)[0] for packet in self.tick()}, {"ACTIVITY", "ALLOWANCE", "ACCOUNT2"})

    # self: An older peer can read its original summary without negotiating counter retries.
    # Raises AssertionError if activity-only receipts opt into counter retries or close a legacy account.
    def test_counter_capability_and_old_summary(self):
        self.begin_counter_poll("f" * 32, ready="ready")
        first = self.request_counters("1")
        self.assertEqual([ccp.parse_datagram(packet)[0] for packet in first], ["ALLOWANCE", "ACCOUNT"])
        self.assertEqual(self.tick(), [])
        self.receipt("ready2", "-")
        self.assertEqual(self.tick(), first)
        self.receipt("account", ccp.parse_datagram(first[1])[1]["proof"])
        self.assertEqual(self.tick(), [first[0]])

    # self: TECH delivered before ACTIVITY cannot be applied; then the ACTIVITY receipt is lost.
    # Raises AssertionError if retries mutate the original payload or exceed three attempts.
    def test_loss_reordering_and_lost_receipt(self):
        parts = self.begin("b" * 32, early_cap=True)
        initial = [call.args[0] for call in self.listener.sendto.call_args_list[-2:]]
        self.assertEqual(self.tick(), initial)
        self.receipt("tech", parts["tech"]["proof"])
        self.assertEqual(self.tick(), [initial[0]])
        self.assertEqual(self.tick(), [])
        self.receipt("activity", parts["activity"]["proof"])
        self.receipt("activity", parts["activity"]["proof"])
        status = self.responder.projection_delivery(self.device)
        self.assertEqual(status["parts"], {"activity": {"applied": True, "attempts": 3},
                                           "tech": {"applied": True, "attempts": 2}})
        self.assertEqual(set(status), {"status", "chat", "revision", "parts"})

    # self: Legacy peer, opted-in peer exhausting its budget, then a later authenticated poll.
    # Raises AssertionError if exhausted or acknowledged packets replay, or old receipts cross polls.
    def test_budget_opt_in_and_supersession(self):
        old_nonce = "b" * 32
        parts = self.begin(old_nonce)
        self.assertEqual(self.tick(), [])
        self.receipt("ready", "-")
        self.assertEqual(len(self.tick()), 2)
        self.assertEqual(len(self.tick()), 2)
        self.assertEqual(self.tick(), [])
        self.assertFalse(self.responder.projection_delivery(self.device)["parts"]["tech"]["applied"])
        new_parts = self.begin("c" * 32)
        with self.assertRaises(ValueError):
            self.receipt("tech", parts["tech"]["proof"], nonce=old_nonce)
        with self.assertRaises(ValueError):
            self.receipt("activity", parts["activity"]["proof"])
        with self.assertRaises(ValueError):
            self.receipt("tech", new_parts["tech"]["proof"], source=(self.source[0], self.source[1] + 1))
        for part, fields in new_parts.items():
            self.receipt(part, fields["proof"])
        self.assertEqual(self.tick(), [])
        self.assertEqual(self.responder.projection_delivery(self.device)["parts"]["tech"]["attempts"], 1)

    # self: Real C++ receivers against broker-generated packets and known-answer HMAC vectors.
    # Raises original compiler or contract failures for duplicate publication, altered timestamp or wrong receipt.
    def test_firmware_duplicate_after_lost_receipt(self):
        observations = self.responder._activity.snapshot_bundle()
        chat = "f" * 64
        observations[0].update(chat=chat, phase="running", project=b"Cody".hex(), description=b"git status".hex())
        observations[1].update(chat=chat, turn="3" * 64, used="12000", capacity="258400", usageage="17")
        with patch.object(self.responder._activity, "snapshot_bundle", return_value=observations):
            parts = self.begin("b" * 32)
        self.responder.app_presence.snapshot = Mock(return_value=Mock(state=ccp.AppState.OPEN))
        observed = self.now - 5
        details = account_limits.AccountDetails(observed, credits=8293000, vouchers=2,
            voucher_expiries=(0, 1800000000), voucher_observed_at=observed, voucher_series="0000000000000001")
        self.responder._account_usage = Mock()
        self.responder._account_usage.request.return_value = account_limits.AccountObservation(
            account_limits.AllowanceWindow(1800000000, 7200, observed), details)
        self.responder._account_usage.voucher_details.return_value = details
        self.begin_counter_poll("c" * 32)
        counter_packets = self.request_counters("3") + self.request_counters("4")
        self.begin_counter_poll("d" * 32)
        counter_packets.append(self.request_counters("1")[1])
        for packet in counter_packets:
            kind, fields = ccp.parse_datagram(packet)
            parts[kind.lower()] = fields
        output = ROOT / "artifacts/checks/cody-ccp-projection"
        output.mkdir(parents=True, exist_ok=True)
        declarations = []
        vectors = []
        for part, fields in parts.items():
            packet = ccp.encode_datagram(part.upper(), list(fields.items())).decode("ascii")
            domain = {"activity": "activity-v3", "tech": "technical-v2", "allowance": "allowance-v1",
                      "account": "account-v1", "account2": "account-v2", "vouchers": "vouchers-v1"}[part]
            canonical = ccp.canonical_text(domain, *(v for k, v in fields.items() if k != "proof")).decode("ascii")
            vectors.append((canonical, fields["proof"]))
            values = [self.device, self.pc, fields["nonce"], part]
            ack_input = ccp.canonical_text("projection-ack-v1", *values, fields["proof"]).decode("ascii")
            tag = ccp.make_proof(self.key, "projection-ack-v1", *values, fields["proof"])
            receipt = ccp.encode_datagram("PROJACK", list(zip(("device", "pc", "nonce", "part"), values))
                                          + [("proof", tag)]).decode("ascii")
            declarations.extend((f"constexpr char {part}_packet[] = {json.dumps(packet)};",
                                 f"constexpr char {part}_receipt[] = {json.dumps(receipt)};"))
            if part in {"account", "account2"}:
                declarations.append(f"constexpr char {part}_nonce[] = {json.dumps(fields['nonce'])};")
            vectors.append((ack_input, tag))
        for domain, fields in (("projection-ack-v1", ["ready2", "-"]), ("allowance-cap-v1", ["3"]),
                               ("allowance-cap-v1", ["4"])):
            values = [self.device, self.pc, "c" * 32, *fields]
            vectors.append((ccp.canonical_text(domain, *values).decode("ascii"), ccp.make_proof(self.key, domain, *values)))
        base = [self.device, self.pc, "b" * 32, "e" * 32, "192.0.2.10", "42117"]
        base_names = ["device", "pc", "nonce", "challenge", "address", "port"]
        for label, domain, profile in (("legacy", "committed-v2", []),
                                       ("profile2", "committed-profile-v2", ["2", "1", "1", "1", "2", "1" * 32])):
            values = base + profile
            names = base_names + (["profile", "companion", "clock", "name", "offset", "dismiss"] if profile else [])
            tag = ccp.make_proof(self.key, domain, *values)
            vectors.append((ccp.canonical_text(domain, *values).decode("ascii"), tag))
            packet = ccp.encode_datagram("COMMITTED", list(zip(names, values)) + [("proof", tag)]).decode("ascii")
            declarations.append(f"constexpr char {label}_commit[] = {json.dumps(packet)};")
        declarations.append("constexpr struct { const char *input; const char *tag; } authentic_vectors[] = {")
        declarations.extend(f"    {{{json.dumps(canonical)}, {json.dumps(tag)}}}," for canonical, tag in vectors)
        declarations.append("};")
        (output / "projection_vectors.inc").write_text("\n".join(declarations), encoding="ascii")
        path = ROOT / "cody-device/components/LUNASHELL_platform/src/network/LUNASHELL_codex_link.cpp"
        source = path.read_text(encoding="utf-8")
        signatures = ("in_addr findDestinationLocked()", "void wipe(", "bool wifiOnline(", "void retireFind()", "void retryFind(",
                      "bool allZero(", "bool constantTimeEqual(", "esp_err_t decodeHex(const char *value",
                      "esp_err_t encodeHex(", "bool parseActivity(", "esp_err_t decodeActivityState(",
                      "esp_err_t decodeActivityTitle(", "bool parseEventFields(", "esp_err_t verifyEventProofLocked(",
                      "bool parseTechnicalSequence(", "bool parseTechnicalDuration(", "bool parseTechnicalCount(",
                      "esp_err_t decodeTechnicalText(", "esp_err_t sendProjectionReceiptLocked(",
                      "esp_err_t acceptActivity(", "esp_err_t acceptTechnical(",
                      "esp_err_t admitAccountPacketLocked(", "uint32_t accountSourceAgeMs(", "void traceCounterReceipt(",
                      "bool parseAccountShortWindow(", "bool parseAccountDaily(", "bool parseAccountCount(",
                      "bool parseVoucherExpiries(", "bool parseAccountCredits(", "bool parseAccountPlan(",
                      "bool parsePlanCaption(", "bool parseAccountSubscription(", "bool parseAccountTokenInterval(",
                      "esp_err_t acceptWeeklyLimit(", "esp_err_t acceptAccount(", "esp_err_t acceptVouchers(",
                      "esp_err_t sendObservationCapabilityLocked(", "void maintainCounterCapabilities(",
                      "esp_err_t sendCommittedLocked(")
        extracted = [function_text(source, name, str(path)) + ";"
                     for name in ("struct ReadyResponse", "struct ActivityResponse", "struct CounterTrace", "struct FindRetryPacket")]
        extracted.append("FindRetryPacket s_find_retry{};")
        extracted.extend(function_text(source, signature, str(path)) for signature in signatures)
        aging_path = ROOT / "cody-device/components/LUNASHELL_platform/src/snapshot/LUNASHELL_snapshot_aging.cpp"
        aging = function_text(aging_path.read_text(encoding="utf-8"), "void age_codex_account_sample(", str(aging_path))
        extracted.append("} // namespace\nnamespace LUNASHELL {\n" + aging + "\n}\nnamespace {")
        (output / "projection_receivers.inc").write_text("\n\n".join(extracted), encoding="utf-8")
        executable = output / "projection-receiver.exe"
        includes = (str(output), "scripts/tests/cody_native", "cody-device/components/LUNASHELL_platform/include")
        command = compile_command(prepare_host_compiler(), includes,
            ["scripts/tests/cody_native/projection_receipt_contract.cpp"], executable, cxx_standard=20)
        run_stage(command, output, "compile")
        run_stage([str(executable)], output, "receive")

    # self: A lost association is retired before another payload can leave the socket.
    # Raises AssertionError if a replacement key or expired heartbeat can receive current snapshots.
    def test_key_retirement_and_expiry(self):
        self.begin("b" * 32)
        self.receipt("ready", "-")
        self.state.state_active_key.return_value = (b"X" * 32, "rotated")
        self.assertEqual(self.tick(), [])
        self.assertEqual(self.responder.projection_delivery(self.device), {"status": "unavailable"})
        self.begin("c" * 32)
        self.now += ccp.LIVENESS_TIMEOUT_SECONDS
        self.assertEqual(self.tick(), [])
        self.assertEqual(self.responder.projection_delivery(self.device), {"status": "unavailable"})


class CcpAdmissionTests(unittest.TestCase):
    # self: Pure memory fixture with no socket, protected state or actual clock dependency.
    # Raises AssertionError if one source's burst consumes another source's independent allowance.
    def test_source_burst_is_bounded_and_other_sources_still_admit(self):
        with patch.object(security.time, "monotonic", return_value=100.0):
            budget = security.DatagramAdmission()
            ordinary_burst = int(security.SOURCE_PACKET_BURST - security.SOURCE_LIVENESS_RESERVE)
            self.assertTrue(all(budget.admit("192.0.2.10") for _ in range(ordinary_burst)))
            self.assertFalse(budget.admit("192.0.2.10"))
            self.assertTrue(budget.admit("192.0.2.20"))

    # self: More distinct untrusted sources than the fixed admission table can retain.
    # Raises AssertionError if source churn grows memory or bypasses the aggregate burst.
    def test_global_packet_budget_and_source_table_stay_bounded(self):
        with patch.object(security.time, "monotonic", return_value=100.0):
            budget = security.DatagramAdmission()
            ordinary_burst = int(security.GLOBAL_PACKET_BURST - security.GLOBAL_LIVENESS_RESERVE)
            for index in range(ordinary_burst):
                self.assertTrue(budget.admit(f"192.0.2.{index}"))
            self.assertEqual(len(budget._sources), security.MAX_SOURCE_BUCKETS)
            self.assertFalse(budget.admit("198.51.100.1"))
            self.assertEqual(len(budget._sources), security.MAX_SOURCE_BUCKETS)

    # self: Exhausted source receiving only its configured monotonic replenishment.
    # Raises AssertionError if refill grants an unbounded fresh burst.
    def test_source_refill_matches_its_sustained_rate(self):
        with patch.object(security.time, "monotonic", return_value=100.0):
            budget = security.DatagramAdmission()
            for _ in range(int(security.SOURCE_PACKET_BURST - security.SOURCE_LIVENESS_RESERVE)):
                self.assertTrue(budget.admit("192.0.2.10"))
        with patch.object(security.time, "monotonic", return_value=101.0):
            self.assertTrue(all(budget.admit("192.0.2.10") for _ in range(int(security.SOURCE_PACKET_RATE))))
            self.assertFalse(budget.admit("192.0.2.10"))

    # self: A confirmed endpoint shares a source budget with ordinary state packets and other ports.
    # Raises AssertionError if normal traffic exhausts the handshake reserve or a wrong port can spend it.
    def test_confirmed_handshake_survives_repeated_source_pressure(self):
        address, port = "192.0.2.10", 4210
        with patch.object(security.time, "monotonic") as clock:
            clock.return_value = 100.0
            budget = security.DatagramAdmission()
            self.assertTrue(budget.admit(address, liveness_port=port))
            for _ in range(int(security.SOURCE_PACKET_BURST - security.SOURCE_LIVENESS_RESERVE) - 1):
                self.assertTrue(budget.admit(address))
            self.assertFalse(budget.admit(address, liveness_port=port))
            budget.confirm_endpoint((address, port))
            for step in range(3):
                clock.return_value = 100.0 + step * 2.0
                if step:
                    ordinary_burst = int(security.SOURCE_PACKET_BURST - security.SOURCE_LIVENESS_RESERVE)
                    self.assertTrue(all(budget.admit(address) for _ in range(ordinary_burst)))
                self.assertFalse(budget.admit(address))
                self.assertFalse(budget.admit(address, liveness_port=port + 1))
                self.assertTrue(budget.admit(address, liveness_port=port))  # FIND
                self.assertTrue(budget.admit(address, liveness_port=port))  # COMMITTED
                self.assertFalse(budget.admit(address, liveness_port=port))
            self.assertEqual(budget.liveness_reserved, 6)
            self.assertEqual(budget.liveness_drops, 7)
            self.assertEqual(budget.other_drops, 3)

    # self: Several confirmed peers and one unconfirmed peer on a shared aggregate budget.
    # Raises AssertionError if ordinary traffic can take the reserve or confirmed traffic exceeds the hard cap.
    def test_confirmed_endpoints_share_the_original_global_cap(self):
        with patch.object(security.time, "monotonic", return_value=100.0):
            budget = security.DatagramAdmission()
            peers = [(f"192.0.2.{index}", 4210) for index in range(4)]
            for address, port in peers:
                self.assertTrue(budget.admit(address))
                budget.confirm_endpoint((address, port))
            ordinary_burst = int(security.GLOBAL_PACKET_BURST - security.GLOBAL_LIVENESS_RESERVE)
            for index in range(ordinary_burst - len(peers)):
                self.assertTrue(budget.admit(f"198.51.100.{index % 8}"))
            self.assertFalse(budget.admit("203.0.113.9", liveness_port=4210))
            self.assertFalse(budget.admit(peers[0][0]))
            for address, port in peers:
                self.assertTrue(budget.admit(address, liveness_port=port))
                self.assertTrue(budget.admit(address, liveness_port=port))
            self.assertFalse(budget.admit(peers[0][0], liveness_port=4210))
            self.assertEqual(budget.liveness_reserved, security.GLOBAL_LIVENESS_RESERVE)
            self.assertEqual(budget._global.tokens, 0.0)

    # self: Repeated diagnostic rejection reasons confined to an in-memory stream.
    # Raises AssertionError if repeated rejections create per-packet output or lose the suppressed count.
    def test_rejection_reporter_aggregates_a_burst(self):
        output = io.StringIO()
        reporter = security.RejectionReporter()
        with contextlib.redirect_stderr(output), patch.object(security.time, "monotonic", return_value=100.0):
            for _ in range(4):
                reporter.reject("fixture packet", "synthetic malformed input")
        self.assertEqual(len(output.getvalue().splitlines()), 1)
        with contextlib.redirect_stderr(output), patch.object(security.time, "monotonic", return_value=105.0):
            reporter.reject("fixture packet", "synthetic malformed input")
        self.assertEqual(len(output.getvalue().splitlines()), 2)
        self.assertIn("additional_rejections=3", output.getvalue())

    # self: Oversized cached offers that must be rejected before any expensive verifier derivation.
    # Raises AssertionError if a rejected pairing still starts PBKDF2 work.
    def test_matching_offer_cap_precedes_key_derivation(self):
        service = ccp.CcpService.__new__(ccp.CcpService)
        with patch.object(ccp, "derive_verifier") as derive:
            with self.assertRaisesRegex(ValueError, "offer budget"):
                service._matching_offers("ABCDEF", [Mock()] * (ccp.MAX_DISCOVERY_OFFERS + 1))
        derive.assert_not_called()

    # self: Synthetic verifier work exceeding the complete pairing-verification deadline.
    # Raises AssertionError if deadline exhaustion returns a partial match or continues work.
    def test_matching_deadline_discards_partial_matches(self):
        service = ccp.CcpService.__new__(ccp.CcpService)
        values = ("a" * 16, "abcdef012345", "a" * 8, "a" * 32)
        offer = Mock(request_id=values[0], device_id=values[1], session_id=values[2], salt=values[3],
                     tag=ccp.make_proof(bytes(32), "offer", *values))
        times = [100.0, 100.0, 100.0, 100.0 + ccp.PAIRING_VERIFICATION_SECONDS]
        with patch.object(ccp.time, "monotonic", side_effect=times):
            with patch.object(ccp, "derive_verifier", return_value=bytes(32)) as derive:
                with self.assertRaisesRegex(ValueError, "verification budget"):
                    service._matching_offers("ABCDEF", [offer, offer])
        derive.assert_called_once_with("ABCDEF", offer.salt)


class ToolLabelTests(unittest.TestCase):
    # self: Exact currently exposed native tool identities, without tool arguments or private source text.
    # Raises AssertionError if a supported GitHub/native action retains its machine spelling or wrong provider.
    def test_known_native_and_github_tools_have_authored_display_labels(self) -> None:
        cases = {
            "mcp__codex_apps__github_get_pr_info": "Tool: GitHub: read pull request",
            "mcp__codex_apps__github_fetch_pr": "Tool: GitHub: read pull request",
            "mcp__codex_apps__github_get_pr_diff": "Tool: GitHub: read pull request changes",
            "mcp__codex_apps__github_fetch_file": "Tool: GitHub: read file",
            "mcp__codex_apps__github_create_pull_request": "Tool: GitHub: create pull request",
            "mcp__codex_apps__github_list_pr_changed_filenames": "Tool: GitHub: list changed files",
            "functions.exec_command": "Tool: Run command",
            "functions.apply_patch": "Tool: Edit files",
            "functions.exec": "Tool: Run tool script",
        }
        for identity, expected in cases.items():
            with self.subTest(identity=identity):
                self.assertEqual(tool_labels.tool_display_label(identity), expected)
                self.assertTrue(all(32 <= ord(character) <= 126 for character in expected))

    # self: Unknown complete identities and deliberate suffix collisions across unrelated providers.
    # Raises AssertionError if fallback loses words, invents a known action or attributes another provider's tool to GitHub.
    def test_unknown_names_preserve_the_complete_readable_identity_and_provider(self) -> None:
        cases = {
            "unknown__tool_name_with_all_parts": "Tool: unknown tool name with all parts",
            "mcp__custom_server__read_widget_details": "Tool: custom server: read widget details",
            "mcp__custom_server__github_fetch_pr": "Tool: custom server: github fetch pr",
            "mcp__github__fetch_pr": "Tool: github: fetch pr",
            "mcp__codex_apps__other_provider_fetch_pr": "Tool: codex apps: other provider fetch pr",
            "mcp__codex_apps__github_fetch_future_widget": "Tool: GitHub: fetch future widget",
            "vendor.apply_patch": "Tool: vendor.apply patch",
            "functions.mcp__codex_apps__github_fetch_pr": "Tool: functions.mcp codex apps github fetch pr",
        }
        for identity, expected in cases.items():
            with self.subTest(identity=identity):
                self.assertEqual(tool_labels.tool_display_label(identity), expected)
        self.assertNotEqual(tool_labels.tool_display_label("mcp__codex_apps__github_fetch_pr"),
                            tool_labels.tool_display_label("mcp__custom_server__github_fetch_pr"))

    # self: Exact wire boundary and unrepresentable complete names; no shortened identity may look complete.
    # Raises AssertionError for truncation, a changed 192-byte limit or an unlabeled empty projection.
    def test_display_boundary_preserves_full_text_or_reports_unavailability(self) -> None:
        self.assertEqual(tool_labels.MAX_TOOL_LABEL_LENGTH, 192)
        exact = "X" * 186
        self.assertEqual(tool_labels.tool_display_label(exact), "Tool: " + exact)
        diagnostics = io.StringIO()
        with contextlib.redirect_stderr(diagnostics):
            self.assertEqual(tool_labels.tool_display_label("X" * 187), "Tool: name exceeds display limit")
            self.assertEqual(tool_labels.tool_display_label("X" * 256), "Tool: name exceeds display limit")
            self.assertEqual(tool_labels.tool_display_label("___"), "Tool: name unavailable")
        self.assertIn("exceeds 192", diagnostics.getvalue())
        self.assertNotIn("X" * 187, diagnostics.getvalue())

    # self: Invalid source values are rejected before they can become numeric, localized or truncated UI labels.
    # Raises AssertionError if the source ASCII/type/length contract is weakened or private input is echoed.
    def test_invalid_tool_sources_are_rejected_without_echoing_their_contents(self) -> None:
        values = (None, True, 12, [], "", "X" * 257, "private\nname", "private\x00name", "private\u00e9name")
        for value in values:
            with self.subTest(kind=type(value).__name__), self.assertRaises(ValueError) as rejected:
                tool_labels.tool_display_label(value)
            self.assertNotIn("private", str(rejected.exception))


class ChatActivityTests(unittest.TestCase):
    # self: Pure host fixture with no Codex, sockets, protected state or physical device.
    def setUp(self) -> None:
        self.store = activity.ActivityStore()
        self.event_time = 0
        self.event_base_ns = None

    # self: In-memory activity fixture.
    # name: Genuine-hook schema event represented synthetically for this host test.
    # session: Opaque chat identity.
    # turn: Opaque turn identity.
    # fields: Additional allowlisted tool, model or compaction metadata.
    # Returns the canonical activity observation, including historical-only events.
    # Raises ValueError when the tested owner rejects the event.
    def observe(self, name, session="chat-a", turn="turn-a", **fields):
        self.event_time += 1
        if self.event_base_ns is None:
            self.event_base_ns = int(activity.time.monotonic() * 1_000_000_000)
        emitted_ns = self.event_base_ns + self.event_time
        with patch.object(activity.time, "monotonic_ns", return_value=emitted_ns + 1):
            return self.store.observe({"hook_event_name": name, "session_id": session,
                                       "cwd": fields.pop("cwd", "E:/synthetic-project"), "turn_id": turn,
                                       "emitted_ns": emitted_ns, **fields})

    # self: Two synthetic chats with independently observed compaction lifecycle events.
    # Raises AssertionError if a background compaction changes the followed chat or its projection.
    def test_background_compaction_cannot_take_over_followed_chat(self) -> None:
        self.observe("UserPromptSubmit", session="chat-background", model="synthetic-model-b")
        self.observe("UserPromptSubmit", model="synthetic-model-a")
        followed = self.store.snapshot_bundle()[1]
        self.observe("PreCompact", session="chat-background", trigger="auto", model="synthetic-model-b")
        result = self.store.snapshot_bundle()[1]
        self.assertEqual(result["chat"], followed["chat"])
        self.assertEqual(result["model"], followed["model"])
        self.assertEqual(result["compaction"], "none")

    # self: Genuine-schema synthetic compaction surrounding an unrelated local command.
    # Raises AssertionError if ordinary tool activity replaces compaction or its source timestamp.
    def test_tool_activity_does_not_erase_active_compaction(self) -> None:
        self.observe("UserPromptSubmit")
        self.observe("PreCompact", trigger="auto")
        started = self.store._sessions["chat-a"].compact_observed_at
        self.observe("PreToolUse", tool_use_id="tool-a", tool_name="Bash")
        self.observe("PostToolUse", tool_use_id="tool-a")
        self.assertEqual(self.store.snapshot_bundle()[1]["compaction"], "active")
        self.assertEqual(self.store._sessions["chat-a"].compact_observed_at, started)

    # self: Duplicate, stale-turn and missing-start lifecycle boundaries.
    # Raises AssertionError if any unsupported boundary invents a successful context refresh.
    def test_compaction_duplicates_tardy_events_and_orphaned_completion(self) -> None:
        self.observe("UserPromptSubmit")
        self.observe("PreCompact", trigger="auto")
        with self.assertRaisesRegex(ValueError, "Duplicate compaction start"):
            self.observe("PreCompact", trigger="auto")
        self.observe("PostCompact", trigger="auto")
        self.assertEqual(self.store.snapshot_bundle()[1]["compaction"], "refreshed")
        with self.assertRaisesRegex(ValueError, "Duplicate compaction completion"):
            self.observe("PostCompact", trigger="auto")
        self.observe("UserPromptSubmit", turn="turn-new")
        with self.assertRaisesRegex(ValueError, "turn does not match"):
            self.observe("PostCompact", trigger="auto")
        self.observe("PostCompact", turn="turn-new", trigger="manual")
        self.assertEqual(self.store.snapshot_bundle()[1]["compaction"], "orphaned")
        sequence = self.store.snapshot_bundle()[1]["compactseq"]
        with self.assertRaisesRegex(ValueError, "Duplicate compaction completion"):
            self.observe("PostCompact", turn="turn-new", trigger="manual")
        self.assertEqual(self.store.snapshot_bundle()[1]["compactseq"], sequence)

    # self: Compaction without a final signal, followed by an explicit interruption.
    # Raises AssertionError if elapsed observation loss becomes completion or fresh counts.
    def test_compaction_expiry_and_interrupt_never_claim_refresh(self) -> None:
        self.observe("UserPromptSubmit")
        self.observe("PreCompact", trigger="auto")
        with patch.object(activity.time, "monotonic", return_value=self.event_base_ns / 1_000_000_000 + 121):
            expired = self.store.snapshot_bundle()[1]
        self.assertEqual(expired["compaction"], "stale")
        self.assertEqual(expired["used"], "-")
        self.observe("Interrupt")
        self.assertEqual(self.store.snapshot_bundle()[1]["compaction"], "interrupted")

    # self: A genuine-schema synthetic start followed only by fresh broker snapshot replies.
    # Raises AssertionError if transport replies reset elapsed or renew an unconfirmed source lease.
    def test_compaction_heartbeat_does_not_renew_source_observation(self) -> None:
        self.observe("UserPromptSubmit")
        self.observe("PreCompact", trigger="auto")
        session = self.store._sessions["chat-a"]
        started_at = session.compact_observed_at
        sequence = session.compact_sequence
        for seconds, expected in ((30, "active"), (119, "active"), (121, "stale"), (180, "stale")):
            with self.subTest(seconds=seconds), patch.object(activity.time, "monotonic", return_value=started_at + seconds):
                activity_projection, technical = self.store.snapshot_bundle()
                self.assertEqual(technical["compaction"], expected)
                self.assertEqual(int(technical["compactage"]), seconds * 1000)
                self.assertEqual(technical["revision"], activity_projection["revision"])
                self.assertEqual(session.compact_observed_at, started_at)
                self.assertEqual(session.compact_sequence, sequence)
                self.assertEqual(technical["used"], "-")

    # self: A synthetic observed start whose turn stops without its matching PostCompact hook.
    # Raises AssertionError if Stop invents a refresh or new context counts from a missing boundary.
    def test_turn_stop_with_missing_compaction_end_is_not_refreshed(self) -> None:
        self.observe("UserPromptSubmit")
        self.observe("PreCompact", trigger="auto")
        started_sequence = self.store._sessions["chat-a"].compact_sequence
        self.observe("Stop")
        activity_projection, technical = self.store.snapshot_bundle()
        self.assertEqual(activity_projection["phase"], "ready")
        self.assertEqual(technical["compaction"], "orphaned")
        self.assertEqual(int(technical["compactseq"], 16), started_sequence)
        self.assertTrue(all(technical[field] == "-" for field in technical_metadata.UNAVAILABLE_FIELDS))

    # self: Model-changing turns and same-turn user steering without a token source.
    # Raises AssertionError if a model change borrows an old numerator or steering restarts the turn clock.
    def test_model_and_turn_projection_preserve_unavailable_metrics(self) -> None:
        self.observe("UserPromptSubmit", model="synthetic-model-a")
        started = self.store._sessions["chat-a"].turn_started_at
        self.observe("PreToolUse", tool_use_id="tool-a", tool_name="Bash")
        self.observe("UserPromptSubmit", model="synthetic-model-b")
        self.assertEqual(self.store._sessions["chat-a"].turn_started_at, started)
        self.observe("PostToolUse", tool_use_id="tool-a", model="synthetic-model-b")
        activity_projection, technical = self.store.snapshot_bundle()
        self.assertEqual(activity_projection["revision"], technical["revision"])
        self.assertEqual(bytes.fromhex(technical["model"]), b"synthetic-model-b")
        self.assertTrue(all(technical[key] == "-" for key in technical_metadata.UNAVAILABLE_FIELDS))
        self.observe("UserPromptSubmit", turn="turn-new")
        self.assertEqual(self.store.snapshot_bundle()[1]["model"], "-")

    # self: A delayed previous-turn hook with private identities intentionally excluded from diagnostics.
    # Raises AssertionError if rejection weakens admission or loses its actionable hashed classification.
    def test_turn_rejection_logs_event_and_hashes_without_raw_identities(self) -> None:
        self.observe("UserPromptSubmit", turn="private-current-turn")
        diagnostics = io.StringIO()
        with contextlib.redirect_stderr(diagnostics), self.assertRaisesRegex(ValueError, "turn does not match"):
            self.observe("PreCompact", turn="private-old-turn", trigger="auto")
        message = diagnostics.getvalue()
        self.assertIn("rejected PreCompact", message)
        self.assertIn("expected_turn=", message)
        self.assertIn("observed_turn=", message)
        self.assertNotIn("private-current-turn", message)
        self.assertNotIn("private-old-turn", message)
        self.assertEqual(self.store.snapshot_bundle()[1]["compaction"], "none")

    # self: Concurrent chats whose genuine prompt events establish user intent.
    # Raises AssertionError if startup selects a chat or background events steal it.
    def test_latest_prompt_follows_automatically_without_background_switches(self) -> None:
        self.observe("SessionStart")
        self.observe("SessionStart", session="chat-b")
        self.assertEqual(self.store.snapshot()["phase"], "none")
        self.observe("UserPromptSubmit")
        first_chat = self.store.snapshot()["chat"]
        self.observe("UserPromptSubmit", session="chat-b", cwd="E:/project-b")
        second_chat = self.store.snapshot()["chat"]
        self.assertNotEqual(first_chat, second_chat)
        self.assertEqual(bytes.fromhex(self.store.snapshot()["project"]), b"project-b")
        self.observe("Stop", session="chat-a")
        self.observe("SessionStart", session="chat-a")
        self.assertEqual(self.store.snapshot()["chat"], second_chat)
        self.assertEqual(self.store.snapshot()["phase"], "working")
        self.assertEqual([item["session_id"] for item in self.store.list_sessions()
                          if item["followed"]], ["chat-b"])

    # self: Isolated real hook projector and tracked chat.
    # Raises AssertionError if raw arguments cross the hook boundary or a completed command stays visible.
    def test_current_shell_description_uses_only_an_observed_command_name(self):
        self.observe("UserPromptSubmit")
        fields = runtime.hook_metadata({"hook_event_name": "PreToolUse", "tool_name": "functions.exec_command",
                                        "tool_use_id": "shell-id", "tool_input": {"cmd": "git status -- private.txt"}})
        self.assertEqual(fields.pop("hook_event_name"), "PreToolUse")
        self.assertEqual(fields, {"tool_name": "functions.exec_command", "tool_use_id": "shell-id",
                                  "command_label": "git status"})
        self.observe("PreToolUse", **fields)
        self.assertEqual(bytes.fromhex(self.store.snapshot()["description"]), b"git status")
        self.observe("PostToolUse", tool_use_id="shell-id")
        self.assertEqual(bytes.fromhex(self.store.snapshot()["description"]), b"")
        for tool, label in [("functions.exec_command", "git status -- private.txt"), ("functions.apply_patch", "git status")]:
            with self.subTest(tool=tool), self.assertRaisesRegex(ValueError, "Command label"):
                self.observe("PreToolUse", tool_use_id="invalid", tool_name=tool, command_label=label)

    # self: Two isolated chat sessions with independent native tool IDs.
    # Raises AssertionError if a background command, a private argument or a wrapper displaces a real public command.
    def test_followed_chat_projects_actual_native_shell_command(self):
        self.observe("UserPromptSubmit", session="background")
        self.observe("UserPromptSubmit")
        cases = (
            ("Start-Sleep -Seconds 15", "Start-Sleep -Seconds 15"),
            (r"""& 'C:\\Program Files\\PowerShell\\7\\pwsh.exe' -NoProfile -Command 'git status --short --branch'""",
             "git status --short --branch"),
            ("/bin/bash -lc 'git diff --cached --stat'", "git diff --cached --stat"),
            (r'git -C "E:/private checkout" status --short', "git status --short"),
            ("$private = Get-Content -LiteralPath secret", "get-content"),
            ('dotnet test "E:/private checkout/Hidden.csproj" --no-restore', "dotnet test --no-restore"),
            ("rg --files", "rg --files"),
            ("git rev-parse --short HEAD", "git rev-parse --short HEAD"),
            ("git diff --private-flag --stat", "git diff"),
            ("rg -e PRIVATE -- hidden.txt", "rg"),
            ("pwsh -Command 'unknown PRIVATE'", "pwsh"),
        )
        for index, (command, expected) in enumerate(cases):
            with self.subTest(index=index):
                fields = runtime.hook_metadata({"hook_event_name": "PreToolUse", "tool_name": "Bash",
                                                "tool_input": {"command": command}})
                self.assertEqual(fields, {"hook_event_name": "PreToolUse", "tool_name": "Bash", "command_label": expected})
                self.observe("PreToolUse", tool_use_id=f"native-{index}", tool_name="Bash", command_label=expected)
                self.observe("PreToolUse", session="background", tool_use_id=f"other-{index}",
                             tool_name="Bash", command_label="git log")
                self.assertEqual(bytes.fromhex(self.store.snapshot()["description"]).decode("ascii"), expected)
                self.observe("PostToolUse", tool_use_id=f"native-{index}")
                self.observe("PostToolUse", session="background", tool_use_id=f"other-{index}")
                self.assertEqual(self.store.snapshot()["description"], "")
        command = 'dotnet test "E:/private checkout/Hidden.csproj" --no-restore'
        script = "text(await tools.exec_command(" + json.dumps({"cmd": command, "workdir": "E:/private"}) + "));"
        event = runtime.hook_metadata({"hook_event_name": "PreToolUse", "tool_name": "functions.exec",
                                       "tool_input": {"code": script}})
        self.assertEqual(event["command_label"], "dotnet test --no-restore")
        self.assertNotIn("private", json.dumps(event))
        self.observe("PreToolUse", tool_use_id="older", tool_name="Bash", command_label="git log")
        self.observe("PreToolUse", tool_use_id="nested", tool_name="functions.exec", command_label=event["command_label"])
        self.assertEqual(bytes.fromhex(self.store.snapshot()["description"]), b"dotnet test --no-restore")
        self.observe("PostToolUse", tool_use_id="nested")
        self.assertEqual(bytes.fromhex(self.store.snapshot()["description"]), b"git log")
        self.observe("PostToolUse", tool_use_id="older")
        for private in ("Start-Sleep -Seconds secret", "git status --short PRIVATE", "rg --files; echo PRIVATE"):
            with self.subTest(private=private), self.assertRaisesRegex(ValueError, "Command label"):
                self.observe("PreToolUse", tool_use_id="forged", tool_name="Bash", command_label=private)

    # self: Synthetic direct-shell and tool script observations in one genuine hook turn.
    # Raises if arguments escape the build allowlist or an unreturned call outlives Stop.
    def test_public_build_line_survives_hook_projection_until_stop(self):
        self.observe("UserPromptSubmit")
        build = r".\scripts\device.ps1 build -Profile cody-companion -BuildMode Debug -Jobs 4"
        script = "const result = await tools.exec_command(" + json.dumps({"cmd": build}) + "); text(result.output)"
        forward_slash_build = build.replace("\\", "/")
        inline_options = json.dumps({"cmd": forward_slash_build, "sandbox_permissions": "require_escalated",
                                     "justification": "Example private approval text", "workdir": "E:/private",
                                     "prefix_rule": ["./scripts/device.ps1", "build"]})
        inline_script = "text(await tools.exec_command(" + inline_options[:-1] + ",\n}));"
        observations = (
            ("functions.exec_command", {"cmd": build}, "build-a", build),
            ("functions.exec", {"code": script}, "build-b", build),
            ("functions.exec", {"code": inline_script}, "build-c", forward_slash_build),
        )
        for tool, argument, tool_id, expected in observations:
            fields = runtime.hook_metadata({"hook_event_name": "PreToolUse", "tool_name": tool,
                                            "tool_use_id": tool_id, "tool_input": argument})
            self.assertEqual(fields.pop("hook_event_name"), "PreToolUse")
            self.assertEqual(fields, {"tool_name": tool, "tool_use_id": tool_id, "command_label": expected})
            self.observe("PreToolUse", **fields)
            current = self.store.snapshot()
            self.assertEqual(current["phase"], "running")
            self.assertEqual(bytes.fromhex(current["description"]).decode("ascii"), expected)
        for wrapped in (inline_script + "text(other);",
                        inline_script.replace('"prefix_rule": [', '"prefix_rule": [null, '),
                        inline_script.replace(" -Jobs 4", " -Jobs 4; echo secret"),
                        "text(await tools.exec_command({cmd: executeDynamically()}))"):
            with self.subTest(wrapped=wrapped):
                self.assertNotIn("command_label", runtime.hook_metadata({
                    "hook_event_name": "PreToolUse", "tool_name": "functions.exec", "tool_input": {"code": wrapped}}))
        unapproved = runtime.hook_metadata({"hook_event_name": "PreToolUse", "tool_name": "functions.exec_command",
                                             "tool_input": {"cmd": build + " -BuildDir private"}})
        self.assertEqual(unapproved["command_label"], "device.ps1 build")
        self.observe("Stop")
        stopped = self.store.snapshot()
        self.assertEqual((stopped["phase"], stopped["description"]), ("ready", ""))
        self.assertEqual(self.store.studio_active_tools(stopped["revision"]), [])
        self.observe("PostToolUse", tool_use_id="build-a")
        self.assertEqual(self.store.snapshot()["phase"], "ready")

    # self: Two prompt hooks whose process delivery order differs from emission order.
    # Raises AssertionError if a delayed older prompt reverses the followed chat.
    def test_delayed_prompt_cannot_reverse_newer_chat(self) -> None:
        self.event_time = 9
        self.observe("UserPromptSubmit", session="chat-b")
        followed_chat = self.store.snapshot()["chat"]
        self.event_time = 4
        self.observe("UserPromptSubmit", session="chat-a")
        self.assertEqual(self.store.snapshot()["chat"], followed_chat)
        self.event_time = 9
        with self.assertRaisesRegex(ValueError, "ambiguous prompt timestamp"):
            self.observe("UserPromptSubmit", session="chat-c")
        self.assertEqual(len(self.store.list_sessions()), 2)

    # self: Two consecutive turns in the same selected chat.
    # Raises AssertionError if a historical Stop completes the current turn or publishes a notice.
    def test_old_turn_completion_cannot_finish_current_turn(self) -> None:
        self.observe("UserPromptSubmit")
        self.observe("UserPromptSubmit", turn="turn-b")
        observation = self.observe("Stop")
        self.assertTrue(observation.state_only)
        self.assertFalse(observation.reply_ready)
        self.assertEqual(self.store.snapshot()["phase"], "working")

    # self: Selected active turn with a synthetic monotonic lease.
    # Raises AssertionError if a PC heartbeat or wall time keeps activity current.
    def test_active_observation_expires_without_inventing_success(self) -> None:
        with patch.object(activity.time, "monotonic", return_value=100.0):
            self.observe("UserPromptSubmit")
        with patch.object(activity.time, "monotonic", return_value=221.0):
            self.assertEqual(self.store.snapshot()["phase"], "unavailable")
        self.observe("Stop")
        self.assertEqual(self.store.snapshot()["phase"], "ready")

    # self: Concurrent command/edit operations on one turn.
    # Raises AssertionError if finishing one operation erases another live operation.
    def test_concurrent_tools_retain_identity(self) -> None:
        self.observe("UserPromptSubmit")
        self.observe("PreToolUse", tool_use_id="tool-command", tool_name="Bash")
        self.observe("PreToolUse", tool_use_id="tool-edit", tool_name="apply_patch")
        self.observe("PostToolUse", tool_use_id="tool-edit")
        self.assertEqual(self.store.snapshot()["phase"], "running")
        self.observe("Interrupt")
        self.observe("PostToolUse", tool_use_id="tool-command")
        self.assertEqual(self.store.snapshot()["phase"], "interrupted")
        with self.assertRaisesRegex(ValueError, "Interrupted turn"):
            self.observe("Stop")

    # self: Nested and concurrently active native tools, including two distinct IDs with the same friendly label.
    # Raises AssertionError if display aliases change phase, merge identities or fail to restore the remaining tool.
    def test_friendly_tool_descriptions_follow_nested_and_concurrent_original_ids(self) -> None:
        self.observe("UserPromptSubmit")
        first_activity, first_technical = self.store.snapshot_bundle()
        steps = (
            ("PreToolUse", "shell-id", "functions.exec_command", "running", "Tool: Run command", {"shell-id"}),
            ("PreToolUse", "pr-id-a", "mcp__codex_apps__github_fetch_pr", "working", "Tool: GitHub: read pull request",
             {"shell-id", "pr-id-a"}),
            ("PreToolUse", "pr-id-b", "mcp__codex_apps__github_get_pr_info", "working", "Tool: GitHub: read pull request",
             {"shell-id", "pr-id-a", "pr-id-b"}),
            ("PostToolUse", "pr-id-a", None, "working", "Tool: GitHub: read pull request", {"shell-id", "pr-id-b"}),
            ("PreToolUse", "edit-id", "functions.apply_patch", "editing", "Tool: Edit files",
             {"shell-id", "pr-id-b", "edit-id"}),
            ("PostToolUse", "edit-id", None, "working", "Tool: GitHub: read pull request", {"shell-id", "pr-id-b"}),
            ("PostToolUse", "pr-id-b", None, "running", "Tool: Run command", {"shell-id"}),
            ("PostToolUse", "shell-id", None, "working", "", set()),
        )
        for event, identity, name, phase, description, active_ids in steps:
            with self.subTest(event=event, identity=identity):
                fields = {"tool_use_id": identity}
                if name is not None:
                    fields["tool_name"] = name
                self.observe(event, **fields)
                current, technical = self.store.snapshot_bundle()
                self.assertEqual(current["phase"], phase)
                self.assertEqual(bytes.fromhex(current["description"]).decode("ascii"), description)
                self.assertEqual(current["chat"], first_activity["chat"])
                self.assertEqual(technical["turn"], first_technical["turn"])
                session = self.store._sessions["chat-a"]
                self.assertEqual(set(session.tools), active_ids)
                self.assertEqual(set(session.tool_labels), active_ids)
                self.assertNotIn("mcp__", description)
                self.assertNotIn("functions.", description)

    # self: Two real-schema synthetic chat lifecycles with independently mapped tool descriptions.
    # Raises AssertionError if a background tool changes the followed chat or current friendly label.
    def test_background_tool_label_cannot_replace_the_followed_chat_activity(self) -> None:
        self.observe("UserPromptSubmit", session="chat-background")
        self.observe("UserPromptSubmit")
        self.observe("PreToolUse", tool_use_id="visible-id", tool_name="mcp__codex_apps__github_get_pr_diff")
        current = self.store.snapshot()
        self.observe("PreToolUse", session="chat-background", tool_use_id="background-id",
                     tool_name="mcp__custom_server__github_fetch_pr")
        background = self.store._sessions["chat-background"]
        self.assertEqual(background.tool_labels["background-id"], "Tool: custom server: github fetch pr")
        observed = self.store.snapshot()
        self.assertEqual((observed["chat"], observed["phase"], observed["description"]),
                         (current["chat"], current["phase"], current["description"]))
        self.assertEqual(bytes.fromhex(observed["description"]), b"Tool: GitHub: read pull request changes")

    # self: Invalid native source data while one genuine tool remains active.
    # Raises AssertionError if rejected labels create a tool entry, consume its identity or mutate the existing activity.
    def test_invalid_tool_label_source_preserves_current_owner_state(self) -> None:
        self.observe("UserPromptSubmit")
        self.observe("PreToolUse", tool_use_id="current-id", tool_name="functions.exec_command")
        session = self.store._sessions["chat-a"]
        before = (dict(session.tools), dict(session.tool_labels), session.phase, session.last_event_ns)
        for name in (None, "", "X" * 257, "private\nname", "private\u00e9name"):
            with self.subTest(kind=type(name).__name__), self.assertRaises(ValueError):
                self.observe("PreToolUse", tool_use_id="rejected-id", tool_name=name)
            self.assertEqual((session.tools, session.tool_labels, session.phase, session.last_event_ns), before)
        self.observe("PreToolUse", tool_use_id="rejected-id", tool_name="mcp__custom_server__read_widget")
        self.assertEqual(session.tool_labels["rejected-id"], "Tool: custom server: read widget")

    # self: Followed chat with a rejected new prompt from a different chat.
    # Raises AssertionError if rejected metadata changes the followed context.
    def test_invalid_prompt_preserves_previous_context(self) -> None:
        self.observe("UserPromptSubmit")
        previous = self.store.snapshot()
        with self.assertRaises(ValueError):
            self.observe("UserPromptSubmit", session="chat-b", turn="")
        self.assertEqual(self.store.snapshot(), previous)

    # self: Unicode and long workspace names that are labels, never chat identities.
    # Raises AssertionError if display projection loses identity or violates the wire bound.
    def test_automatic_project_label_is_bounded_ascii(self) -> None:
        self.observe("UserPromptSubmit", cwd="E:/a-very-long-workspace-name-\u00e9")
        first = self.store.snapshot()
        label = bytes.fromhex(first["project"]).decode("ascii")
        self.assertEqual(label, "UNAVAILABLE")
        self.observe("UserPromptSubmit", session="chat-b", cwd="E:/a-very-long-workspace-name-\u00e9")
        self.assertEqual(self.store.snapshot()["project"], first["project"])
        self.assertNotEqual(self.store.snapshot()["chat"], first["chat"])
        self.observe("UserPromptSubmit", cwd="E:/" + "P" * 64)
        self.assertEqual(bytes.fromhex(self.store.snapshot()["project"]), b"P" * 64)

    # self: Synthetic authenticated current peer with the full reported model identity.
    # Raises AssertionError if technical metadata loses activity correlation or admits invented token counts.
    def test_technical_reply_matches_activity_and_rejects_unobserved_metrics(self) -> None:
        self.observe("UserPromptSubmit", model="M" * 128)
        self.observe("PreCompact", trigger="auto")
        state = Mock(pc_id="a" * 32)
        link_key = bytes(range(32))
        state.retained_keys.return_value = ccp.RetainedKeys(link_key, None)
        listener = Mock()
        responder = ccp.CompanionResponder(state, listener, self.store)
        values = ["abcdef012345", state.pc_id, "b" * 32]
        proof = ccp.make_proof(link_key, "find-activity-v5", *values)
        find = ccp.encode_datagram("FIND", list(zip(("device", "pc", "nonce"), values)) +
                                   [("activity", "5"), ("proof", proof)])
        responder._handle_datagram(find, ("192.0.2.10", ccp.DEVICE_PORT))
        self.assertEqual([ccp.parse_datagram(call.args[0])[0] for call in listener.sendto.call_args_list], ["READY"])
        acknowledge_ready(responder, link_key, ("192.0.2.10", ccp.DEVICE_PORT))
        packets = [ccp.parse_datagram(call.args[0]) for call in listener.sendto.call_args_list]
        self.assertEqual([kind for kind, _ in packets], ["READY", "ACTIVITY", "TECH"])
        activity_fields, technical_fields = packets[1][1], packets[2][1]
        self.assertEqual(technical_fields["chat"], activity_fields["chat"])
        self.assertEqual(technical_fields["revision"], activity_fields["revision"])
        self.assertEqual(technical_fields["nonce"], values[2])
        authenticated = [technical_fields[name] for name in technical_metadata.FIELDS]
        self.assertEqual(technical_fields["proof"], ccp.make_proof(link_key, "technical-v2", *authenticated))
        self.assertLessEqual(len(listener.sendto.call_args_list[2].args[0]), 1024)
        projected = technical_metadata.decode_projection(technical_fields)
        self.assertEqual(projected.model, "M" * 128)
        self.assertEqual(projected.compaction, technical_metadata.CompactionState.ACTIVE)
        self.assertIsNone(projected.context_used)
        self.assertIsNone(projected.context_capacity)
        invalid = dict(technical_fields)
        invalid["used"] = "12000"
        with self.assertRaisesRegex(ValueError, "original source age"):
            technical_metadata.decode_projection(invalid)
        observed = dict(technical_fields, used="0", capacity="128000", cumulative="18446744073709551615",
                        input="0", output="0", usageage="119999", effort="high".encode("ascii").hex())
        decoded = technical_metadata.decode_projection(observed)
        self.assertEqual((decoded.context_used, decoded.context_capacity, decoded.cumulative_tokens,
                          decoded.input_tokens, decoded.output_tokens, decoded.usage_age_ms, decoded.effort),
                         (0, 128000, 0xffffffffffffffff, 0, 0, 119999, "high"))
        partial = dict(observed, used="-", capacity="-")
        self.assertIsNone(technical_metadata.decode_projection(partial).context_used)
        self.assertEqual(technical_metadata.decode_projection(partial).cumulative_tokens, 0xffffffffffffffff)
        over_limit = dict(observed, used="128001")
        self.assertEqual(technical_metadata.decode_projection(over_limit).context_used, 128001)
        for name, value in (("used", "18446744073709551616"), ("used", "01"), ("used", "-1"),
                            ("used", "+1"), ("input", " 0"), ("capacity", "0"), ("usageage", "-"),
                            ("turn", "0" * 64), ("effort", "00"), ("effort", "gg")):
            with self.subTest(field=name, value=value), self.assertRaises(ValueError):
                technical_metadata.decode_projection(dict(observed, **{name: value}))
        invalid = dict(technical_fields)
        invalid["modelage"] = "-"
        with self.assertRaisesRegex(ValueError, "incoherent"):
            technical_metadata.decode_projection(invalid)

    # self: Older wire capabilities with authentic synthetic proofs but no admissible current schema.
    # Raises AssertionError if an old version creates a challenge, publishes presence or sends a packet.
    def test_old_activity_versions_are_rejected_without_a_compatibility_path(self) -> None:
        state = Mock(pc_id="a" * 32)
        key = bytes(range(32))
        state.retained_keys.return_value = ccp.RetainedKeys(key, None)
        listener = Mock()
        responder = ccp.CompanionResponder(state, listener, self.store)
        values = ["abcdef012345", state.pc_id, "b" * 32]
        old_versions = (("1", "find-activity"), ("2", "find-activity-v2"), ("4", "find-activity-v4"))
        for version, domain in old_versions:
            with self.subTest(version=version):
                packet = ccp.encode_datagram("FIND", list(zip(("device", "pc", "nonce"), values)) +
                    [("activity", version), ("proof", ccp.make_proof(key, domain, *values))])
                with self.assertRaisesRegex(ValueError, "Unsupported CCP activity capability"):
                    responder._handle_datagram(packet, ("192.0.2.10", ccp.DEVICE_PORT))
        self.assertEqual(responder._commit_challenges, {})
        listener.sendto.assert_not_called()
        state.mark_seen.assert_not_called()

    # self: Authenticated synthetic responder and maximum display label.
    # Raises AssertionError if ACTIVITY lacks nonce/HMAC binding or exceeds the wire limit.
    def test_activity_reply_authenticates_every_field(self) -> None:
        self.observe("UserPromptSubmit", cwd="E:/" + "P" * 24)
        state = Mock(pc_id="a" * 32)
        link_key = bytes(range(32))
        state.retained_keys.return_value = ccp.RetainedKeys(link_key, None)
        listener = Mock()
        responder = ccp.CompanionResponder(state, listener, self.store)
        values = ["abcdef012345", state.pc_id, "b" * 32]
        proof = ccp.make_proof(link_key, "find-activity-v5", *values)
        find = ccp.encode_datagram("FIND", list(zip(("device", "pc", "nonce"), values)) +
                                   [("activity", "5"), ("proof", proof)])
        responder._handle_datagram(find, ("192.0.2.10", ccp.DEVICE_PORT))
        acknowledge_ready(responder, link_key, ("192.0.2.10", ccp.DEVICE_PORT))
        raw = next(call.args[0] for call in listener.sendto.call_args_list
                   if call.args[0].startswith(b"CCP1|ACTIVITY|"))
        kind, fields = ccp.parse_datagram(raw)
        self.assertEqual(kind, "ACTIVITY")
        self.assertLessEqual(len(raw), ccp.MAX_ACTIVITY_DATAGRAM_BYTES)
        field_order = ("device", "pc", "nonce", "chat", "revision", "phase", "project",
                       "description", "branch", "title", "titlestate", "titleage")
        authenticated = [fields[key] for key in field_order]
        expected = ccp.make_proof(link_key, "activity-v3", *authenticated)
        self.assertEqual(fields["proof"], expected)
        self.assertEqual(fields["nonce"], values[2])
        self.assertEqual(bytes.fromhex(fields["project"]), b"P" * 24)
        listener.reset_mock()
        # Stripping the capability cannot reuse its proof as a presence-only FIND.
        stripped = ccp.encode_datagram("FIND", list(zip(("device", "pc", "nonce"), values)) + [("proof", proof)])
        with self.assertRaises(ValueError):
            responder._handle_datagram(stripped, ("192.0.2.10", ccp.DEVICE_PORT))
        listener.sendto.assert_not_called()

    # self: Ended followed chat and a new broker without stored activity metadata.
    # Raises AssertionError if an old chat is guessed or a new prompt needs manual binding.
    def test_ended_chat_and_restart_wait_for_a_genuine_prompt(self) -> None:
        self.observe("UserPromptSubmit")
        self.observe("SessionEnd")
        self.assertEqual(self.store.snapshot()["phase"], "ended")
        self.observe("SessionStart", session="chat-b")
        self.assertEqual(self.store.snapshot()["phase"], "ended")
        restarted = activity.ActivityStore()
        self.assertEqual(restarted.list_sessions(), [])
        self.assertEqual(restarted.snapshot()["phase"], "none")
        self.store = restarted
        self.observe("UserPromptSubmit", session="chat-b")
        self.assertEqual(self.store.snapshot()["phase"], "working")

    # self: Public MCP API, including authenticated settings and progress, without manual chat selection.
    # Raises AssertionError if the obsolete selection tools remain callable or advertised.
    def test_manual_selection_is_removed_from_public_tools(self) -> None:
        names = {tool["name"] for tool in ccp.tool_catalog()}
        self.assertEqual(names, {"ccp_discover_devices", "ccp_pair_device",
                                 "ccp_connection_status", "ccp_list_sessions", "ccp_read_state", "ccp_ask_question",
                                 "ccp_publish_notification", "ccp_poll_request", "ccp_cancel_request",
                                 "ccp_reset_device", "ccp_factory_reset_device", "ccp_debug_screen",
                                 "ccp_read_clock", "ccp_configure_clock", "ccp_report_progress",
                                 "ccp_read_name", "ccp_set_name", "ccp_audio_status"})
        for name in ("ccp_select_session", "ccp_clear_session"):
            with self.assertRaisesRegex(ValueError, "Unknown CCP tool"):
                ccp.call_tool(Mock(), name, {})

    # self: Bounded same-user control requests represented without opening sockets.
    # Raises AssertionError if releasing one transport drops another's lease.
    def test_shared_runtime_releases_only_its_own_lease(self) -> None:
        server = Mock()
        server.lease_lock = threading.Lock()
        server.service.responder.app_presence = app_presence.AppPresence()
        runtime.dispatch(server, "lease", {"id": "a" * 32})
        runtime.dispatch(server, "lease", {"id": "a" * 32})
        runtime.dispatch(server, "lease", {"id": "b" * 32})
        runtime.dispatch(server, "release", {"id": "a" * 32, "normal": True})
        self.assertEqual(server.service.responder.app_presence.snapshot().state, app_presence.AppState.OPEN)
        runtime.dispatch(server, "release", {"id": "b" * 32, "normal": True})
        self.assertEqual(server.service.responder.app_presence.snapshot().state, app_presence.AppState.CLOSED)
        self.assertEqual(server.pricing.start_daily_refresh.call_count, 2)

    # self: Mocked Winsock reservation with no real socket or state access.
    # Raises AssertionError if availability depends on a failed connection attempt.
    def test_local_startup_uses_exclusive_port_ownership(self) -> None:
        with patch.object(windows.socket, "socket") as factory:
            reservation = factory.return_value.__enter__.return_value
            with patch.object(windows.socket, "create_connection") as connect:
                self.assertTrue(runtime.control_port_available())
            connect.assert_not_called()
            reservation.bind.assert_called_once_with(("127.0.0.1", runtime.CONTROL_PORT))
            factory.return_value.__exit__.assert_called_once()

    # No parameters. Exercise the normal, already-windowless and console-only interpreter selections.
    # Raises AssertionError if launch can use incompatible flags or chooses an executable outside its environment.
    @unittest.skipUnless(sys.platform == "win32", "Windows launch flags")
    def test_windows_shared_runtime_has_no_console(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            owner = Path(directory)
            interpreter = owner / "python.exe"
            interpreter.touch()
            windowless = interpreter.with_name("pythonw.exe")
            script = owner / "ccp_server.py"
            with patch.object(windows, "runtime_directory", return_value=owner), \
                    patch.object(windows, "broker_python", return_value=str(interpreter)) as select, \
                    patch.object(windows.subprocess, "Popen") as launch, \
                    patch.dict(windows.os.environ, {"OPENAI_API_KEY": "synthetic-only"}):
                windows.launch_runtime(script)
                self.assertEqual(launch.call_args.args[0], [str(interpreter), "-B", str(script), "--broker"])
                self.assertEqual(launch.call_args.kwargs["creationflags"], windows.subprocess.CREATE_NO_WINDOW)
                self.assertIs(launch.call_args.kwargs["stdout"], launch.call_args.kwargs["stderr"])
                windowless.touch()
                windows.launch_runtime(script)
                self.assertEqual(launch.call_args.args[0][0], str(windowless))
                select.return_value = str(windowless)
                windows.launch_runtime(script)
                self.assertEqual(launch.call_args.args[0][0], str(windowless))

    # No parameters. Windows reads an existing per-user key only when its host omitted the variable.
    # Raises AssertionError if a launch persists the credential, overrides it, or puts it in argv.
    @unittest.skipUnless(sys.platform == "win32", "Windows user environment")
    def test_windows_voice_uses_the_existing_user_key(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            with patch.object(windows, "runtime_directory", return_value=path), \
                    patch.object(windows, "broker_python", return_value="synthetic-python"), \
                    patch.object(windows, "windows_user_variable", return_value="fixture-key") as lookup, \
                    patch.object(windows.subprocess, "Popen") as launch:
                with patch.dict(windows.os.environ, {}, clear=True):
                    windows.launch_runtime(path / "ccp_server.py")
                    self.assertNotIn("OPENAI_API_KEY", windows.os.environ)
                    self.assertEqual(launch.call_args.kwargs["env"]["OPENAI_API_KEY"], "fixture-key")
                    self.assertNotIn("fixture-key", launch.call_args.args[0])
                    lookup.assert_called_once_with("OPENAI_API_KEY")
                with patch.dict(windows.os.environ, {"OPENAI_API_KEY": "explicit-fixture"}, clear=True):
                    lookup.reset_mock()
                    windows.launch_runtime(path / "ccp_server.py")
                    lookup.assert_not_called()
                    self.assertNotIn("env", launch.call_args.kwargs)

    # self: An already occupied control address represented by the original socket error.
    # Raises AssertionError if another owner is treated as an available address.
    def test_occupied_control_port_preserves_existing_owner(self) -> None:
        with patch.object(windows.socket, "socket") as factory:
            reservation = factory.return_value.__enter__.return_value
            reservation.bind.side_effect = OSError(errno.EADDRINUSE, "synthetic occupied address")
            self.assertFalse(runtime.control_port_available())

    # self: A denied reservation whose cause cannot establish port availability.
    # Raises AssertionError if an ambiguous access failure admits a new broker.
    def test_control_port_access_failure_is_not_absence(self) -> None:
        failure = OSError(errno.EACCES, "synthetic denied reservation")
        with patch.object(windows.socket, "socket") as factory:
            factory.return_value.__enter__.return_value.bind.side_effect = failure
            with self.assertRaises(OSError) as raised:
                runtime.control_port_available()
            self.assertIs(raised.exception, failure)

    # self: Native child hooks for a separately identified or parent-associated turn.
    # Raises AssertionError if a delegated event can change the selected chat or its counters.
    def test_marked_subagent_stays_out_of_the_followed_chat(self):
        for name in ("UserPromptSubmit", "PreToolUse", "Stop"):
            with self.subTest(hook=name):
                event = {"session_id": "parent-chat", "turn_id": "child-turn", "agent_id": "child-agent",
                         "cwd": "E:/fixture", "hook_event_name": name, "tool_name": "Bash"}
                input_stream = Mock(buffer=io.BytesIO(json.dumps(event).encode()))
                output = io.StringIO()
                with patch.object(runtime.sys, "stdin", input_stream), contextlib.redirect_stdout(output), \
                        patch.object(runtime, "ensure_runtime") as ensure, patch.object(runtime, "exchange") as exchange:
                    self.assertEqual(runtime.run_hook(), 0)
                self.assertEqual(json.loads(output.getvalue()), {})
                ensure.assert_not_called()
                exchange.assert_not_called()

    # self: Only the user prompt is admitted as a bounded display excerpt on this hook.
    # Raises AssertionError if tool inputs or an unrelated assistant message reach the broker.
    def test_hook_ingestion_only_includes_the_event_specific_display_excerpt(self) -> None:
        original = {"hook_event_name": "UserPromptSubmit", "session_id": "chat-a",
                    "turn_id": "turn-a", "cwd": "E:/synthetic-project", "prompt": "private prompt",
                    "transcript_path": "E:/synthetic-home/sessions/fixture.jsonl", "tool_input": {"secret": "private"},
                    "last_assistant_message": "private response", "model": "reported-model", "trigger": "auto"}
        input_stream = Mock(buffer=io.BytesIO(json.dumps(original).encode("utf-8")))
        with patch.object(runtime.sys, "stdin", input_stream), contextlib.redirect_stdout(io.StringIO()):
            with patch.object(runtime, "ensure_runtime", return_value="synthetic"), patch.object(runtime, "exchange") as exchange, \
                    patch.object(runtime, "read_branch", return_value="synthetic-branch"):
                runtime.run_hook()
        submitted = exchange.call_args.args[1]
        self.assertEqual(set(submitted), {"hook_event_name", "session_id", "turn_id", "cwd", "emitted_ns", "branch",
                                          "model", "transcript_path", "preview_text", "preview_truncated"})
        self.assertEqual((submitted["preview_text"], submitted["preview_truncated"]), ("private prompt", False))
        self.assertEqual(submitted["transcript_path"], original["transcript_path"])
        self.assertEqual(submitted["model"], "reported-model")
        self.assertNotIn("trigger", submitted)


class HookRoutingTests(unittest.TestCase):
    # self: Real activity/ticket owners with synthetic peers, clocks and no live service constructor.
    def setUp(self) -> None:
        self.device = "abcdef012345"
        self.key = bytes(range(32))
        self.service = ccp.CcpService.__new__(ccp.CcpService)
        self.service.activity = activity.ActivityStore()
        self.service.interactions = interactions.InteractionStore(lambda: 100.0)
        self.service.notifications_error = None
        self.service._hook_lock = threading.Lock()
        self.service.state = Mock()
        self.service.state.public_status.return_value = [{
            "device_id": self.device, "retained_pairing": True, "source": "LAN", "pairing_pending": False}]
        self.service.state.retained_keys.return_value = ccp.RetainedKeys(self.key, None)
        self.service.responder = Mock()
        self.service.responder.supports_events.return_value = True
        self.service.responder.supports_reply_speech.return_value = False
        self.event_ns = 100_000_000_000
        self.usage = patch.object(self.service.activity._usage, "poll",
                                  side_effect=AssertionError("Hook routing must not read a native journal"))
        self.usage.start()
        self.addCleanup(self.usage.stop)
        title_read = patch.object(self.service.activity._titles, "read_once",
                                  return_value=native_title.ChatTitleObservation())
        self.title_read = title_read.start()
        self.addCleanup(title_read.stop)
        enqueue = patch.object(self.service.interactions, "enqueue", wraps=self.service.interactions.enqueue)
        self.enqueue = enqueue.start()
        self.addCleanup(enqueue.stop)

    # self: Isolated service fixture with monotonically ordered native hook metadata.
    # name: Documented lifecycle hook identity.
    # session: Opaque native session identity, never a workspace-derived identity.
    # turn: Exact native turn identity.
    # fields: Additional allowlisted native tool metadata for the selected lifecycle event.
    # Raises ValueError if production correlation rejects the fixture event.
    def observe(self, name: str, session: str = "chat-a", turn: str = "turn-a", **fields) -> dict:
        self.event_ns += 1
        event = {"hook_event_name": name, "session_id": session, "turn_id": turn,
                 "cwd": "E:/same-long-project-name", "emitted_ns": self.event_ns, **fields}
        with patch.object(activity.time, "monotonic_ns", return_value=self.event_ns + 1):
            return self.service.observe_hook(event)

    # self: Real prompt handling with a native title lookup for each chat before any heartbeat.
    # Raises AssertionError if the focused chat supplies the title of another live directory row.
    def test_two_prompt_titles_are_bound_before_heartbeat(self):
        from ccp_state_registry import key_for

        titles = {"chat-a": "First chat", "chat-b": "Second chat"}
        def title_for(session, cwd):
            return native_title.ChatTitleObservation(titles[session], native_title.TitleState.CURRENT,
                                                    self.event_ns / 1e9)

        owner = self.service.activity
        with patch.object(owner._titles, "poll", side_effect=title_for) as sampled:
            self.observe("UserPromptSubmit", "chat-a", "turn-a")
            self.observe("UserPromptSubmit", "chat-b", "turn-b")
        self.assertEqual([call.args[0] for call in sampled.call_args_list], ["chat-a", "chat-b"])
        page = ccp.state_tools.read_state(owner.state_registry, "a" * 32, {"view": "chats", "limit": 8})
        actual = {row["id"]: row["title"]["value"] for row in page["rows"]}
        self.assertEqual(actual, {key_for("chat", (identity,))[1]: name for identity, name in titles.items()})

    # self: Native display text with paired Markdown, literal punctuation and bounded long words.
    # Raises AssertionError if the preview invents content, removes literal markers or ends mid-word unnecessarily.
    def test_reply_excerpt_preserves_words_and_only_unwraps_paired_markdown(self):
        excerpt = ccp.display_excerpt
        self.assertEqual(excerpt("Il **plugin 0.7.9** usa `x-y`; fine."), ("Il plugin 0.7.9 usa x-y; fine.", False))
        self.assertEqual(excerpt("`**literal**` e **test con `comando`!**"), ("**literal** e test con comando!", False))
        self.assertEqual(excerpt("2 * 3, **senza chiusura e `anche qui"), ("2 * 3, **senza chiusura e `anche qui", False))
        prefix = "A" * 119 + " sul"
        self.assertEqual(excerpt(prefix + " display di Cody"), (prefix, True))
        self.assertEqual(excerpt("x" * 129), ("x" * 128, True))

    # self: Two genuine concurrent chats, followed by new turns whose hook fields are independently absent.
    # Raises AssertionError if excerpts cross turns, sources, recipients, associations or notice identities.
    def test_reply_previews_follow_exact_turn_and_association(self):
        def observe_native(name, session, turn, **fields):
            metadata = runtime.hook_metadata({"hook_event_name": name, **fields})
            metadata.pop("hook_event_name")
            self.observe(name, session, turn, **metadata)

        def preview(session):
            store = self.service.interactions
            association = hashlib.sha256(self.key).hexdigest()
            ticket = next(item for item in reversed(tuple(store._tickets.values())) if item.native_session == session)
            identity = ticket.request_id
            store.snapshot(self.device, association, selection_request_id=identity)
            self.assertIsNone(store.reply_preview("123456abcdef", association, identity))
            self.assertIsNone(store.reply_preview(self.device, "0" * 64, identity))
            self.assertNotIn("reply_preview", store.poll(identity, ticket.capability))
            return store.reply_preview(self.device, association, identity)

        observe_native("UserPromptSubmit", "chat-a", "turn-a", prompt="Qual è la domanda?")
        observe_native("UserPromptSubmit", "chat-b", "turn-b", prompt="B" * 200)
        try:
            observe_native("Stop", "chat-a", "turn-b", last_assistant_message="Different turn")
        except ValueError:
            pass  # Unknown historical turns may be rejected by the native registry.
        self.enqueue.assert_not_called()
        observe_native("Stop", "chat-a", "turn-a", last_assistant_message="Risposta A")
        self.assertEqual(preview("chat-a"), interactions.ReplyPreview("Qual e la domanda?", "Risposta A"))
        observe_native("Stop", "chat-b", "turn-b", last_assistant_message="C" * 129)
        self.assertEqual(preview("chat-b"), interactions.ReplyPreview("B" * 128, "C" * 128, True, True))
        observe_native("UserPromptSubmit", "chat-a", "turn-c", prompt="Nuova domanda")
        observe_native("Stop", "chat-a", "turn-c", tool_response={"content": "No final answer"})
        self.assertEqual(preview("chat-a"), interactions.ReplyPreview("Nuova domanda", ""))
        observe_native("UserPromptSubmit", "chat-a", "turn-d", tool_input={"text": "No user prompt"})
        observe_native("Stop", "chat-a", "turn-d", last_assistant_message="Only final")
        self.assertEqual(preview("chat-a"), interactions.ReplyPreview("", "Only final"))
        observe_native("UserPromptSubmit", "chat-a", "turn-e")
        observe_native("Stop", "chat-a", "turn-e")
        self.assertIsNone(preview("chat-a"))

    # self: Strict documented hook output, including unavailable and maliciously truthy broker values.
    # Raises AssertionError if any hook except an eligible prompt adds context or leaks private contents.
    def test_prompt_additional_context_requires_explicit_physical_availability(self) -> None:
        for hook, available in (("UserPromptSubmit", True), ("UserPromptSubmit", False),
                                ("UserPromptSubmit", "true"), ("UserPromptSubmit", 1),
                                ("PermissionRequest", True), ("Stop", True)):
            with self.subTest(hook=hook, available=available):
                original = {"hook_event_name": hook, "session_id": "private-chat-id", "turn_id": "turn-a",
                            "cwd": "E:/fixture", "prompt": "PRIVATE PROMPT",
                            "last_assistant_message": "PRIVATE RESPONSE", "tool_input": {"key": "PRIVATE KEY"}}
                output = io.StringIO()
                stream = Mock(buffer=io.BytesIO(json.dumps(original).encode("utf-8")))
                with patch.object(runtime.sys, "stdin", stream), contextlib.redirect_stdout(output), \
                        patch.object(runtime, "ensure_runtime", return_value="fixture"), \
                        patch.object(runtime, "control_secret", return_value="fixture"), \
                        patch.object(runtime, "read_branch", return_value=""), \
                        patch.object(runtime, "exchange", return_value={"physical_question_routing": available}) as exchange:
                    runtime.run_hook()
                actual = json.loads(output.getvalue())
                if hook == "UserPromptSubmit" and available is True:
                    self.assertEqual(actual, {"hookSpecificOutput": {
                        "hookEventName": "UserPromptSubmit", "additionalContext": runtime.QUESTION_ROUTING_CONTEXT}})
                    context = actual["hookSpecificOutput"]["additionalContext"]
                    for term in ("ccp_ask_question", "ccp_poll_request", "answer_id", "delivered", "PC-only"):
                        self.assertIn(term, context)
                else:
                    self.assertEqual(actual, {})
                for private in ("PRIVATE PROMPT", "PRIVATE RESPONSE", "PRIVATE KEY", "private-chat-id"):
                    self.assertNotIn(private, output.getvalue())
                self.assertNotIn("prompt", exchange.call_args.args[1])
                self.assertNotIn("tool_input", exchange.call_args.args[1])
                self.assertNotIn("last_assistant_message", exchange.call_args.args[1])

    # self: Retained state alone, simulated observations and stale extension support cannot enable routing.
    # Raises AssertionError if a physical-only hook opts a simulator or unavailable peer in implicitly.
    def test_question_routing_requires_recent_retained_physical_peer(self) -> None:
        cases = (("LAN", True, False, True, True), ("LAN", False, False, True, False),
                 ("LAN", True, True, True, False), ("LAN", True, False, False, False),
                 ("SIMULATED", True, False, True, False), ("UNOBSERVED", True, False, True, False))
        for index, (source, retained, pending, supported, expected) in enumerate(cases):
            with self.subTest(source=source, retained=retained, pending=pending, supported=supported):
                self.service.state.public_status.return_value[0].update(
                    source=source, retained_pairing=retained, pairing_pending=pending)
                self.service.responder.supports_events.return_value = supported
                self.assertEqual(self.observe("UserPromptSubmit", turn=f"turn-{index}"),
                                 {"physical_question_routing": expected})
        self.enqueue.assert_not_called()

    # self: Background completion alongside a real recipient-owned question and unrelated chat prompts.
    # Raises AssertionError if a notice steals focus, erases a question or repeats on a duplicate Stop.
    def test_background_reply_notice_preserves_question_focus_and_other_chat_lifetime(self) -> None:
        self.observe("UserPromptSubmit")
        self.observe("UserPromptSubmit", "chat-b", "turn-b")
        question = interactions.EventPayload(interactions.EventKind.QUESTION, "Actual caller", "Choose cache",
            "Which cache should I use?", (
                interactions.Choice("memory", "Memory", "Keep it in memory.", interactions.Tone.POSITIVE),
                interactions.Choice("disk", "Disk", "Keep it on disk.", interactions.Tone.INFO)))
        association = hashlib.sha256(self.key).hexdigest()
        created = self.service.interactions.enqueue(self.device, question, "LAN", association_id=association)
        self.enqueue.reset_mock()
        self.observe("Stop")
        self.enqueue.assert_called_once()
        call = self.enqueue.call_args
        notice_payload = call.args[1]
        self.assertEqual((notice_payload.kind, notice_payload.title, notice_payload.body),
                         (interactions.EventKind.REPLY_READY, "Chat waiting", "Open Codex to read the reply"))
        self.assertNotEqual(notice_payload.title, notice_payload.body)
        self.title_read.assert_called_once_with("chat-a", "E:/same-long-project-name")
        self.assertEqual(call.kwargs["native_session"], "chat-a")
        self.assertNotIn(hashlib.sha256(b"chat-a").hexdigest()[:8], notice_payload.context)
        self.assertEqual(notice_payload.context, "same-long-project-name")
        self.assertLessEqual(len(notice_payload.context), 24)
        self.assertNotIn("success", notice_payload.body.lower())
        active = self.service.interactions.snapshot(self.device, association)
        self.assertEqual(active[0], created["request_id"])
        self.assertEqual([item["session_id"] for item in self.service.activity.list_sessions() if item["followed"]],
                         ["chat-b"])
        notices = [ticket for ticket in self.service.interactions._tickets.values()
                   if ticket.payload.kind == interactions.EventKind.REPLY_READY]
        self.assertEqual(len(notices), 1)
        notice = notices[0]
        self.observe("UserPromptSubmit", "chat-c", "turn-c")
        self.observe("Stop")
        self.enqueue.assert_called_once()
        self.title_read.assert_called_once()
        self.assertEqual(self.service.interactions.poll(notice.request_id, notice.capability)["state"], "pending")
        self.observe("UserPromptSubmit", "chat-a", "turn-a-next")
        self.assertEqual(self.service.interactions.poll(notice.request_id, notice.capability)["state"], "pending")
        self.assertEqual(self.service.interactions._tickets[notice.request_id].payload.status, "Earlier reply")
        self.assertEqual(self.service.interactions.poll(created["request_id"], created["capability"])["state"], "pending")

    # self: Current and background completions with one historical native turn.
    # Raises AssertionError if historical completion produces a new notice or changes the followed turn.
    def test_only_current_native_turn_stop_can_publish_reply_ready(self) -> None:
        self.observe("UserPromptSubmit", turn="turn-first")
        self.observe("Stop", turn="turn-first")
        self.enqueue.assert_called_once()
        self.title_read.assert_called_once()
        self.enqueue.reset_mock()
        self.title_read.reset_mock()
        self.observe("UserPromptSubmit")
        self.observe("UserPromptSubmit", turn="turn-next")
        self.observe("UserPromptSubmit", "chat-b", "turn-b")
        self.assertEqual(self.observe("Stop"), {})
        self.enqueue.assert_not_called()
        self.title_read.assert_not_called()
        self.observe("Stop", turn="turn-next")
        self.enqueue.assert_called_once()
        self.title_read.assert_called_once()

    # self: Genuine background lifecycle with explicitly injected canonical title observations.
    # Raises AssertionError if absent, expired or oversized titles are guessed, clipped or duplicated.
    def test_reply_ready_uses_complete_current_title_or_distinct_fallback(self) -> None:
        fallback = "Open Codex to read the reply"
        current = native_title.TitleState.CURRENT
        cases = (
            (native_title.ChatTitleObservation("SIMULATED real chat", current, 100.0), "SIMULATED real chat"),
            (native_title.ChatTitleObservation("T" * 63, current, 100.0), "T" * 63),
            (native_title.ChatTitleObservation("T" * 64, current, 100.0), fallback),
            (native_title.ChatTitleObservation("Expired title", current, 55.0), fallback),
            (native_title.ChatTitleObservation("Future title", current, 101.0), fallback),
            (native_title.ChatTitleObservation(), fallback),
            (native_title.ChatTitleObservation(state=native_title.TitleState.UNSUPPORTED), fallback),
            (native_title.ChatTitleObservation(state=native_title.TitleState.ERROR), fallback),
        )
        with patch.object(activity.time, "monotonic", return_value=100.0):
            for index, (title, expected) in enumerate(cases):
                with self.subTest(state=title.state, title_length=len(title.title)):
                    self.observe("UserPromptSubmit", turn=f"turn-{index}")
                    self.observe("UserPromptSubmit", "chat-b", f"other-{index}")
                    self.enqueue.reset_mock()
                    self.title_read.reset_mock()
                    self.title_read.return_value = title
                    self.observe("Stop", turn=f"turn-{index}")
                    self.title_read.assert_called_once_with("chat-a", "E:/same-long-project-name")
                    self.enqueue.assert_called_once()
                    payload = self.enqueue.call_args.args[1]
                    self.assertEqual((payload.kind, payload.title, payload.body),
                                     (interactions.EventKind.REPLY_READY, "Chat waiting", expected))
                    expected_origin = title.title if title.state == current and 55.0 < title.observed_at <= 100.0 else ""
                    self.assertEqual(payload.origin_title, expected_origin)
                    self.assertEqual(payload.choices, ())
                    self.assertFalse(payload.progress_valid)
                    self.assertEqual([item["session_id"] for item in self.service.activity.list_sessions()
                                      if item["followed"]], ["chat-b"])

    # self: Accepted completion whose native title read races a later genuine user prompt.
    # Raises AssertionError if an obsolete completion changes focus or publishes the previous turn's title.
    def test_background_title_refresh_rechecks_lifecycle_after_source_io(self) -> None:
        self.observe("UserPromptSubmit")
        self.observe("UserPromptSubmit", "chat-b", "turn-b")

        # session: Exact completion identity requested by the production title owner.
        # cwd: Original source checkout, retained unchanged during the race.
        # Returns stale completion metadata after accepting a newer native turn.
        def new_turn_during_read(session, cwd):
            self.event_ns += 1
            with patch.object(activity.time, "monotonic_ns", return_value=self.event_ns + 1):
                self.service.activity.observe({"hook_event_name": "UserPromptSubmit", "session_id": session,
                    "turn_id": "turn-next", "cwd": cwd, "emitted_ns": self.event_ns})
            return native_title.ChatTitleObservation("Obsolete completion title", native_title.TitleState.CURRENT,
                                                    activity.time.monotonic())

        self.title_read.side_effect = new_turn_during_read
        with patch.object(activity.time, "monotonic", return_value=100.0):
            self.observe("Stop")
            self.title_read.assert_called_once()
            self.enqueue.assert_not_called()
            followed = next(item for item in self.service.activity.list_sessions() if item["followed"])
        self.assertEqual((followed["session_id"], followed["turn_id"], followed["phase"]),
                         ("chat-a", "turn-next", "working"))

    # self: A genuine background completion with no eligible physical Cody recipient.
    # Raises AssertionError if a completion probes native metadata without a delivery target.
    def test_background_title_refresh_requires_an_eligible_physical_target(self) -> None:
        self.observe("UserPromptSubmit")
        self.observe("UserPromptSubmit", "chat-b", "turn-b")
        self.service.responder.supports_events.return_value = False
        self.observe("Stop")
        self.title_read.assert_not_called()
        self.enqueue.assert_not_called()

    # self: Exact approval origin with the maximum native ASCII title and unchanged question bounds.
    # Raises AssertionError if a title is shortened, replaced by project/ID or accepted for another kind.
    def test_approval_preserves_complete_origin_title_and_per_kind_body_bounds(self) -> None:
        title = "Origin " + "T" * 248
        self.title_read.return_value = native_title.ChatTitleObservation(
            title, native_title.TitleState.CURRENT, 100.0)
        with patch.object(activity.time, "monotonic", return_value=100.0):
            self.observe("UserPromptSubmit")
            self.observe("PermissionRequest")
        self.title_read.assert_called_once_with("chat-a", "E:/same-long-project-name")
        payload = self.enqueue.call_args.args[1]
        self.assertEqual(payload.body, title)
        self.assertEqual(interactions.decode_payload(interactions.encode_payload(payload)), payload)
        self.assertEqual(self.enqueue.call_args.kwargs["native_session"], "chat-a")
        with self.assertRaises(ValueError):
            interactions.encode_payload(replace(payload, kind=interactions.EventKind.NOTICE))
        with self.assertRaises(ValueError):
            interactions.encode_payload(replace(payload, body=title + "X"))

    # self: Accepted approval title read racing a genuine prompt in another native chat.
    # Raises AssertionError if stale metadata publishes after the originating lifecycle loses eligibility.
    def test_approval_title_read_revalidates_origin_after_source_io(self) -> None:
        self.observe("UserPromptSubmit")

        # session: Original genuine approval session, deliberately not the newly followed session.
        # cwd: Original exact checkout identity retained by the metadata owner.
        # Returns obsolete source text after a newer prompt changes the canonical followed chat.
        # Raises ValueError if the injected canonical lifecycle observation is rejected.
        def switched_during_read(session, cwd):
            # Inject at the lifecycle owner; service hook delivery is already serialized.
            # Re-entering observe_hook() here would deadlock the fixture on its own hook lock.
            self.event_ns += 1
            with patch.object(activity.time, "monotonic_ns", return_value=self.event_ns + 1):
                self.service.activity.observe({
                    "hook_event_name": "UserPromptSubmit",
                    "session_id": "chat-b",
                    "turn_id": "turn-b",
                    "cwd": cwd,
                    "emitted_ns": self.event_ns,
                })
            return native_title.ChatTitleObservation("Old approval", native_title.TitleState.CURRENT, 100.0)

        self.title_read.side_effect = switched_during_read
        with patch.object(activity.time, "monotonic", return_value=100.0):
            self.observe("PermissionRequest")
        self.enqueue.assert_not_called()
        self.assertEqual(next(item["session_id"] for item in self.service.activity.list_sessions()
                              if item["followed"]), "chat-b")

    # self: Native approval and optional notice failure remain separate from native authorization.
    # Raises AssertionError if a failure invents a decision, loses its cause or reads the journal.
    def test_native_approval_stays_on_pc_and_delivery_error_is_observable(self) -> None:
        self.observe("UserPromptSubmit")
        self.observe("PermissionRequest")
        payload = self.enqueue.call_args.args[1]
        self.assertEqual((payload.kind, payload.title, payload.body),
                         (interactions.EventKind.APPROVAL_ON_PC, "Approval needed", "Chat title unavailable"))
        self.assertEqual(payload.choices, ())
        self.observe("UserPromptSubmit", "chat-b", "turn-b")
        self.enqueue.side_effect = ValueError("synthetic queue full")
        result = self.observe("Stop")
        self.assertEqual(result, {"notification_error": "synthetic queue full"})
        self.assertEqual(self.service.notifications_error, "synthetic queue full")
        self.assertEqual(next(item for item in self.service.activity.list_sessions()
                              if item["session_id"] == "chat-a")["phase"], "ready")
        self.assertNotIn("decision", result)
        self.observe("Stop")
        self.assertEqual(self.service.notifications_error, "synthetic queue full")


    # self: Genuine focus change with an already published approval and a background reply.
    # Raises AssertionError if switching chats closes another chat's unresolved approval.
    def test_new_followed_prompt_preserves_other_chat_approval(self) -> None:
        self.observe("UserPromptSubmit")
        self.observe("PermissionRequest")
        association = hashlib.sha256(self.key).hexdigest()
        identity = next(iter(self.service.interactions._tickets))
        self.assertEqual(self.service.interactions.snapshot(self.device, association)[0], interactions.ZERO_TICKET)
        approval = self.service.interactions.snapshot(self.device, association, selection_request_id=identity)
        self.assertEqual(interactions.decode_payload(approval[3]).kind, interactions.EventKind.APPROVAL_ON_PC)

        reply_payload = interactions.EventPayload(interactions.EventKind.REPLY_READY, "Other project",
                                                   "Chat waiting", "Other chat finished")
        reply = self.service.interactions.enqueue(self.device, reply_payload, "LAN",
                                                  association_id=association, native_session="chat-other")

        self.observe("UserPromptSubmit", "chat-b", "turn-b")
        current = self.service.interactions.snapshot(self.device, association)
        self.assertEqual(current[:2], (approval[0], "pending"))
        self.assertEqual(interactions.decode_payload(current[3]).status, "")
        self.service.interactions.acknowledge_notice(self.device, approval[0], association)
        self.assertEqual(self.service.interactions.snapshot(self.device, association)[0], interactions.ZERO_TICKET)
        self.assertEqual(self.service.interactions.snapshot(self.device, association, selection_request_id=reply["request_id"])[0],
                         reply["request_id"])

    # self: Genuine repeated permission events, a device dismissal and an expired registry record.
    # Raises AssertionError if one native turn reopens its informational notice or blocks the next turn.
    def test_approval_notice_is_once_per_turn_after_dismissal_and_expiry(self) -> None:
        self.observe("UserPromptSubmit")
        self.observe("PermissionRequest")
        association = hashlib.sha256(self.key).hexdigest()
        identity = next(iter(self.service.interactions._tickets))
        first = self.service.interactions.snapshot(self.device, association, selection_request_id=identity)
        self.service.interactions.acknowledge_notice(self.device, first[0], association)
        self.observe("PermissionRequest")
        self.service.interactions._clock = lambda: 1000.0
        self.service.interactions.snapshot(self.device, association)
        self.observe("PermissionRequest")
        self.enqueue.assert_called_once()
        self.title_read.assert_called_once()
        self.observe("UserPromptSubmit", turn="turn-next")
        self.observe("PermissionRequest", turn="turn-next")
        self.assertEqual(self.enqueue.call_count, 2)
        self.assertNotEqual(self.service.interactions.snapshot(self.device, association)[0], first[0])

    # self: Resumed native tool activity alongside a caller-owned question and another chat's notice.
    # Raises AssertionError if retirement changes question ownership or erases an unrelated chat notice.
    def test_resumed_tool_activity_retires_only_the_origin_approval(self) -> None:
        self.observe("UserPromptSubmit")
        self.observe("PreToolUse", tool_use_id="tool-a", tool_name="Bash")
        self.observe("PermissionRequest")
        origin = next(iter(self.service.interactions._tickets.values()))
        association = hashlib.sha256(self.key).hexdigest()
        other_payload = interactions.EventPayload(interactions.EventKind.REPLY_READY, "Other chat",
                                                 "Chat waiting", "Other chat finished")
        other = self.service.interactions.enqueue(self.device, other_payload, "LAN",
                                                  association_id=association, native_session="chat-other")
        question_payload = interactions.EventPayload(interactions.EventKind.QUESTION, "Caller", "Choose cache",
            "Which cache?", (
                interactions.Choice("memory", "Memory", "Keep it in memory.", interactions.Tone.POSITIVE),
                interactions.Choice("disk", "Disk", "Keep it on disk.", interactions.Tone.INFO)))
        question = self.service.interactions.enqueue(self.device, question_payload, "LAN", association_id=association)
        self.enqueue.reset_mock()
        self.observe("PostToolUse", tool_use_id="tool-a")
        self.assertEqual(self.service.interactions._tickets[origin.request_id].state, "pending")
        self.assertEqual(self.service.interactions._tickets[origin.request_id].payload.status, "No longer pending on PC")
        self.assertEqual(self.service.interactions._tickets[other["request_id"]].state, "pending")
        self.assertEqual(self.service.interactions._tickets[question["request_id"]].state, "pending")
        self.observe("PermissionRequest")
        self.enqueue.assert_not_called()

    # self: Real optional queue rejection followed by another genuine permission event in the same turn.
    # Raises AssertionError if failed admission consumes the one notice or hides its structured error.
    def test_failed_approval_admission_can_retry_without_consuming_the_notice(self) -> None:
        self.observe("UserPromptSubmit")
        self.enqueue.side_effect = ValueError("synthetic queue full")
        self.assertEqual(self.observe("PermissionRequest"), {"notification_error": "synthetic queue full"})
        self.assertEqual(self.service.notifications_error, "synthetic queue full")
        self.enqueue.side_effect = None
        self.assertEqual(self.observe("PermissionRequest"), {})
        self.assertIsNone(self.service.notifications_error)
        self.assertEqual(self.enqueue.call_count, 2)
        self.observe("PermissionRequest")
        self.assertEqual(self.enqueue.call_count, 2)

    # self: Two explicit physical recipients with one partial admission and a later genuine retry.
    # Raises AssertionError if retry replaces the first ticket, refreshes its deadline or loses the second peer.
    def test_partial_approval_admission_preserves_the_first_ticket_and_deadline(self) -> None:
        other_device = "abcdef012346"
        self.service.state.public_status.return_value.append({
            "device_id": other_device, "retained_pairing": True, "source": "LAN", "pairing_pending": False})
        failed_once = False

        # device_id: Exact retained physical recipient from the production target projection.
        # payload: Complete native informational content generated by the notice owner.
        # source: Authenticated observation source, unchanged by the fixture.
        # fields: Association and native session metadata forwarded to the real queue.
        # Raises ValueError once for the second target to model partial admission.
        def admit_with_one_failure(device_id, payload, source, **fields):
            nonlocal failed_once
            if device_id == other_device and not failed_once:
                failed_once = True
                raise ValueError("synthetic second recipient failure")
            return interactions.InteractionStore.enqueue(self.service.interactions, device_id, payload, source, **fields)

        self.enqueue.side_effect = admit_with_one_failure
        self.observe("UserPromptSubmit")
        self.assertIn("notification_error", self.observe("PermissionRequest"))
        first = next(iter(self.service.interactions._tickets.values()))
        self.service.interactions._clock = lambda: 105.0
        self.title_read.return_value = native_title.ChatTitleObservation(
            "New complete native title", native_title.TitleState.CURRENT, activity.time.monotonic())
        self.assertEqual(self.observe("PermissionRequest"), {})
        self.assertEqual(len(self.service.interactions._tickets), 2)
        self.assertIs(self.service.interactions._tickets[first.request_id], first)
        self.assertEqual((first.state, first.created_at, first.expires_at), ("pending", 100.0, 280.0))
        self.observe("PermissionRequest")
        self.assertEqual(self.enqueue.call_count, 3)

    # self: Genuine lifecycle diagnostics with deliberately private native IDs and title metadata.
    # Raises AssertionError if the trace exposes identities/title text or omits queue/suppression outcomes.
    def test_approval_trace_uses_only_hashed_origin_and_fixed_outcomes(self) -> None:
        output = io.StringIO()
        with contextlib.redirect_stderr(output):
            self.observe("UserPromptSubmit", session="private-chat", turn="private-turn")
            self.observe("PermissionRequest", session="private-chat", turn="private-turn")
            self.observe("PermissionRequest", session="private-chat", turn="private-turn")
        trace = output.getvalue()
        for private in ("private-chat", "private-turn", "same-long-project-name", "Chat title unavailable"):
            self.assertNotIn(private, trace)
        for outcome in ("event=PermissionRequest", "state=queued", "state=suppressed"):
            self.assertIn(outcome, trace)


class AppPresenceTests(unittest.TestCase):
    # self: Pure lease owner with explicit clocks; no thread, network, OS process or native state.
    # Raises AssertionError if independent clients or final normal closure lose their evidence.
    def test_last_normal_transport_close_is_distinct_from_a_chat_end(self):
        owner = app_presence.AppPresence()
        self.assertEqual(owner.snapshot(1).reason, "unobserved")
        self.assertTrue(owner.lease("a", 1))
        self.assertFalse(owner.lease("a", 2))
        self.assertTrue(owner.lease("b", 3))
        owner.release("b", True, 4)
        self.assertEqual(owner.snapshot(5), app_presence.PresenceObservation(app_presence.AppState.OPEN, "none", 3000))
        with self.assertRaisesRegex(ValueError, "no live owned lease"):
            owner.release("unknown", True, 5)
        self.assertEqual(owner.snapshot(5).state, app_presence.AppState.OPEN)
        server = Mock()
        server.lease_lock = threading.Lock()
        server.service.responder.app_presence = owner
        runtime.dispatch(server, "hook", {"hook_event_name": "SessionEnd", "session_id": "synthetic-chat"})
        self.assertEqual(owner.snapshot(5).state, app_presence.AppState.OPEN)
        owner.release("a", True, 6)
        self.assertEqual(owner.snapshot(7), app_presence.PresenceObservation(app_presence.AppState.CLOSED, "none", 1000))
        owner.lease("c", 8)
        self.assertEqual(owner.snapshot(8).state, app_presence.AppState.OPEN)

    # self: Expired and failed transport evidence, including another still-live client.
    # Raises AssertionError if loss, late cleanup or a subsequent release manufactures Closed.
    def test_expiry_and_abnormal_release_remain_unavailable(self):
        owner = app_presence.AppPresence()
        owner.lease("a", 1)
        self.assertEqual(owner.snapshot(60.999).state, app_presence.AppState.OPEN)
        self.assertEqual(owner.snapshot(61), app_presence.PresenceObservation(app_presence.AppState.UNAVAILABLE, "expired"))
        with self.assertRaisesRegex(ValueError, "no live owned lease"):
            owner.release("a", True, 62)
        owner.lease("b", 63)
        owner.release("b", True, 64)
        self.assertEqual(owner.snapshot(64).state, app_presence.AppState.UNAVAILABLE)
        owner = app_presence.AppPresence()
        owner.lease("a", 1)
        owner.lease("b", 2)
        owner.release("a", False, 3)
        self.assertEqual(owner.snapshot(4).state, app_presence.AppState.OPEN)
        owner.release("b", True, 5)
        self.assertEqual(owner.snapshot(5), app_presence.PresenceObservation(app_presence.AppState.UNAVAILABLE, "transport"))

    # self: The exact lease budget and renewal boundary, without waiting on a wall clock.
    # Raises AssertionError if renewal becomes a second client or the owner grows without a bound.
    def test_lease_budget_and_renewal_are_bounded(self):
        owner = app_presence.AppPresence()
        for index in range(app_presence.MAX_TRANSPORTS):
            owner.lease(str(index), 1)
        with self.assertRaisesRegex(ValueError, "limit"):
            owner.lease("overflow", 2)
        owner.lease("0", 60)
        self.assertEqual(owner.snapshot(61), app_presence.PresenceObservation(app_presence.AppState.OPEN, "none", 1000))
        owner.release("0", True, 62)
        self.assertEqual(owner.snapshot(62).state, app_presence.AppState.UNAVAILABLE)
        with self.assertRaisesRegex(ValueError, "clock"):
            owner.snapshot(float("nan"))

    # self: Real stdio lifecycle with synthetic streams and a mocked local broker transport.
    # Raises AssertionError if an exceptional exit is released as normal EOF or hides its original cause.
    def test_stdio_distinguishes_eof_from_processing_failure(self):
        client = Mock()
        with patch.object(runtime, "BrokerClient", return_value=client), patch.object(ccp.sys, "stdin", io.StringIO("")):
            self.assertEqual(ccp.run_stdio(), 0)
        client.close.assert_called_once_with(normal=True)
        client.reset_mock()
        original = RuntimeError("synthetic broker transport failure")
        client.request.side_effect = original
        client.close.side_effect = OSError("synthetic release failure")
        with patch.object(runtime, "BrokerClient", return_value=client), \
                patch.object(ccp.sys, "stdin", io.StringIO('{"method":"initialize"}\n')), \
                contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(RuntimeError) as raised:
                ccp.run_stdio()
        self.assertIs(raised.exception, original)
        client.close.assert_called_once_with(normal=False)

    # self: Current and already-loaded development client releases, without HTTP or UDP.
    # Raises AssertionError if an old release gains normal-close evidence or malformed fields retire a client.
    def test_old_release_is_abnormal_and_new_normal_requires_boolean(self):
        server = Mock()
        server.lease_lock = threading.Lock()
        server.service.responder.app_presence = app_presence.AppPresence()
        for fields in ({"id": "a" * 32, "normal": "true"},
                       {"id": "a" * 32, "normal": 1}, {"id": "a" * 32, "normal": True, "extra": 1}):
            with self.assertRaises(ValueError):
                runtime.dispatch(server, "release", fields)
        self.assertEqual(server.service.responder.app_presence.snapshot().state, app_presence.AppState.UNAVAILABLE)
        runtime.dispatch(server, "lease", {"id": "a" * 32})
        diagnostics = io.StringIO()
        with contextlib.redirect_stderr(diagnostics):
            runtime.dispatch(server, "release", {"id": "a" * 32})
        self.assertIn("lacks normal EOF evidence", diagnostics.getvalue())
        self.assertEqual(server.service.responder.app_presence.snapshot().state, app_presence.AppState.UNAVAILABLE)
        with self.assertRaisesRegex(ValueError, "no live owned lease"):
            server.service.responder.app_presence.release("a" * 32, True)


class AppPresenceWireTests(unittest.TestCase):
    # self: Actual encoder/responder with mocked socket and synthetic retained pairing.
    def setUp(self):
        self.device = "abcdef012345"
        self.key = bytes(range(32))
        self.state = Mock(pc_id="a" * 32)
        self.state.retained_keys.return_value = ccp.RetainedKeys(self.key, None)
        self.listener = Mock()
        self.responder = ccp.CompanionResponder(self.state, self.listener, activity.ActivityStore())
        self.source = ("127.0.0.1", ccp.DEVICE_PORT)
        self.clock = patch.object(ccp.time, "monotonic", return_value=100.0)
        self.clock.start()
        self.addCleanup(self.clock.stop)
        self.peer = ccp.EventPeer("b" * 32, self.key, self.source, 100.0)
        self.responder._event_peers[self.device] = self.peer

    # self: Synthetic capability owner retaining the existing nonce and endpoint.
    # proof: Optional forged signature used only by negative fixtures.
    # Returns one production-encoded APPCAP packet.
    def capability(self, proof=None):
        values = [self.device, self.state.pc_id, self.peer.nonce, "1"]
        return ccp.encode_datagram("APPCAP", list(zip(("device", "pc", "nonce", "app"), values))
            + [("proof", proof or ccp.make_proof(self.key, "app-cap-v1", *values))])

    # self: Current paired peer with no app capability until the explicit signed advertisement.
    # Raises AssertionError if presence broadcasts to incapable, stale, forged or wrong-source clients.
    def test_capability_binds_active_key_nonce_and_endpoint(self):
        self.responder.app_presence.lease("a", 100)
        self.responder.publish_app_presence()
        self.listener.sendto.assert_not_called()
        with self.assertRaisesRegex(ValueError, "authentication failed"):
            self.responder._handle_datagram(self.capability("0" * 64), self.source)
        with self.assertRaisesRegex(ValueError, "authentication failed"):
            self.responder._handle_datagram(self.capability(), (self.source[0], self.source[1] + 1))
        self.responder._event_peers[self.device] = replace(self.peer, nonce="c" * 32)
        with self.assertRaisesRegex(ValueError, "authentication failed"):
            self.responder._handle_datagram(self.capability(), self.source)
        self.responder._event_peers[self.device] = replace(self.peer, observed_at=89.0)
        with self.assertRaisesRegex(ValueError, "authentication failed"):
            self.responder._handle_datagram(self.capability(), self.source)
        self.responder._event_peers[self.device] = self.peer
        self.state.retained_keys.return_value = ccp.RetainedKeys(bytes(reversed(self.key)), None)
        with self.assertRaisesRegex(ValueError, "authentication failed"):
            self.responder._handle_datagram(self.capability(), self.source)
        self.listener.sendto.assert_not_called()

    # self: Actual bounded wire packets covering Open, Closed and Unavailable without a real network.
    # Raises AssertionError if sequence/proof/source-age admission or optional failure evidence is lost.
    def test_signed_transitions_preserve_age_and_retry_real_send_failure(self):
        self.responder.app_presence.lease("a", 99)
        self.responder._handle_datagram(self.capability(), self.source)
        payload, destination = self.listener.sendto.call_args.args
        kind, fields = ccp.parse_datagram(payload)
        self.assertEqual(kind, "APPSTATE")
        self.assertEqual(destination, self.source)
        self.assertLessEqual(len(payload), 512)
        self.assertEqual((fields["state"], fields["reason"], fields["age"]), ("open", "none", "1000"))
        names = ("device", "pc", "nonce", "sequence", "state", "reason", "age")
        self.assertEqual(fields["proof"], ccp.make_proof(self.key, "app-state-v1", *(fields[name] for name in names)))
        first_sequence = int(fields["sequence"], 16)
        self.responder.app_presence.release("a", True, 100)
        original = OSError("synthetic UDP send failure")
        self.listener.sendto.side_effect = original
        with contextlib.redirect_stderr(io.StringIO()):
            self.responder.publish_app_presence()
        self.assertIs(self.responder.app_presence_error, original)
        self.listener.sendto.side_effect = None
        self.responder.publish_app_presence()
        _, closed = ccp.parse_datagram(self.listener.sendto.call_args.args[0])
        self.assertEqual((closed["state"], closed["reason"], closed["age"]), ("closed", "none", "0"))
        self.assertGreater(int(closed["sequence"], 16), first_sequence)
        self.assertIsNone(self.responder.app_presence_error)
        self.responder.app_presence.lease("b", 100)
        self.responder.app_presence.release("b", False, 100)
        self.responder.publish_app_presence()
        _, missing = ccp.parse_datagram(self.listener.sendto.call_args.args[0])
        self.assertEqual((missing["state"], missing["reason"], missing["age"]), ("unavailable", "transport", "-"))
        self.assertEqual(self.responder.app_presence_status()["source"], "mcp_transport")


class BrokerRecoveryTests(unittest.TestCase):
    # self: Detached lease fixture; no constructor, thread, socket or protected state is used.
    def setUp(self) -> None:
        self.client = runtime.BrokerClient.__new__(runtime.BrokerClient)
        self.client._secret = "synthetic-retained-credential"
        self.client._lease = "a" * 32
        self.client._stop = threading.Event()
        self.client._state_lock = threading.Lock()
        self.client._error = None
        diagnostics = contextlib.redirect_stderr(io.StringIO())
        diagnostics.__enter__()
        self.addCleanup(diagnostics.__exit__, None, None, None)

    # self: Failed lease followed by the same authenticated broker identity.
    # Raises AssertionError if recovery rotates identity or clears an error before renewal succeeds.
    def test_lease_recovers_without_replaying_tools_or_rotating_identity(self) -> None:
        failure = ConnectionRefusedError("synthetic stopped broker")
        with patch.object(runtime, "exchange", side_effect=failure):
            with self.assertRaises(ConnectionRefusedError):
                self.client._renew_once()
        self.assertIs(self.client._error, failure)
        with patch.object(runtime, "control_secret", return_value=self.client._secret) as secret:
            with patch.object(runtime, "ensure_runtime", return_value=self.client._secret) as ensure:
                with patch.object(runtime, "exchange", return_value={}) as exchange:
                    self.client._renew_once()
        secret.assert_called_once_with()
        ensure.assert_called_once_with()
        exchange.assert_called_once_with("lease", {"id": "a" * 32}, "synthetic-retained-credential")
        self.assertIsNone(self.client._error)

    # self: A replaced local credential that cannot identify the retained broker.
    # Raises AssertionError if recovery launches or adopts a different control identity.
    def test_changed_credential_stays_an_explicit_error(self) -> None:
        self.client._error = ConnectionRefusedError("synthetic stopped broker")
        with patch.object(runtime, "control_secret", return_value="different"):
            with patch.object(runtime, "ensure_runtime") as ensure, patch.object(runtime, "exchange") as exchange:
                with self.assertRaisesRegex(RuntimeError, "identity changed"):
                    self.client._renew_once()
        ensure.assert_not_called()
        exchange.assert_not_called()
        self.assertEqual(self.client._secret, "synthetic-retained-credential")
        self.assertEqual(self.client._lease, "a" * 32)
        self.assertIsNotNone(self.client._error)

    # self: A failed mutating MCP exchange whose remote outcome is unknown.
    # Raises AssertionError if the client automatically retries that operation.
    def test_tool_request_is_never_replayed(self) -> None:
        failure = ConnectionResetError("synthetic ambiguous tool response")
        with patch.object(runtime, "exchange", side_effect=failure) as exchange:
            with self.assertRaises(ConnectionResetError) as raised:
                self.client.request("mcp", {"method": "tools/call"})
        self.assertIs(raised.exception, failure)
        exchange.assert_called_once()

    # self: Repeated transport failure with synthetic waits and no real delay.
    # Raises AssertionError if cadence is unbounded or a terminal error is hidden.
    def test_transient_retries_are_bounded_and_stoppable(self) -> None:
        self.client._stop = Mock()
        self.client._stop.wait.side_effect = [False] * 6 + [True]
        self.client._renew_once = Mock(side_effect=ConnectionRefusedError("synthetic offline"))
        self.client._renew()
        self.assertEqual([call.args[0] for call in self.client._stop.wait.call_args_list],
                         [10.0, 1.0, 3.0, 10.0, 30.0, 30.0, 30.0])
        self.client._stop.reset_mock()
        self.client._stop.wait.side_effect = [False]
        self.client._renew_once.side_effect = RuntimeError("synthetic authentication rejected")
        self.client._renew()
        self.client._stop.wait.assert_called_once_with(10.0)

    # self: Public discovery contract with mocked transport service.
    # Raises AssertionError if loopback discovery becomes implicit or loses its source label.
    def test_simulator_discovery_requires_explicit_boolean(self) -> None:
        service = Mock()
        service.discover.return_value = []
        ccp.call_tool(service, "ccp_discover_devices", {})
        service.discover.assert_called_once_with(1200, False)
        service.discover.reset_mock()
        ccp.call_tool(service, "ccp_discover_devices", {"include_simulator": True})
        service.discover.assert_called_once_with(1200, True)
        with self.assertRaises(ValueError):
            ccp.call_tool(service, "ccp_discover_devices", {"include_simulator": "true"})
        self.assertEqual(ccp.observation_source("127.0.0.1"), "SIMULATED")
        self.assertEqual(ccp.observation_source("192.0.2.10"), "LAN")
        self.assertEqual(ccp.observation_source(""), "UNOBSERVED")


class ResetTests(unittest.TestCase):
    # self: Isolated reset admission owner; no physical device, hook or protected identity is used.
    def setUp(self) -> None:
        self.now = 50.0
        self.store = ccp.reset.ResetRequests(lambda: self.now)
        self.device, self.digest, self.nonce = "abcdef012345", "a" * 64, "b" * 32
        self.endpoint = ("127.0.0.1", 49101)

    # self: Strict distinction between explicit confirmation, restart and destructive factory reset.
    # Raises AssertionError if missing/wrong/numeric confirmation queues any command.
    def test_confirmation_is_explicit_and_operations_cannot_be_substituted(self) -> None:
        for operation in ccp.reset.ResetOperation:
            for invalid in (None, "", 43533477, "43533477", "043533478", "ÃƒÂ¨" * 9):
                with self.subTest(operation=operation, code_type=type(invalid).__name__):
                    with self.assertRaises(ValueError):
                        self.store.enqueue(self.device, "SIMULATED", self.digest, invalid, operation)
        self.assertFalse(self.store._requests)
        created = self.store.enqueue(self.device, "SIMULATED", self.digest, ccp.reset.CONFIRMATION_CODE,
                                     ccp.reset.ResetOperation.FACTORY_RESET)
        self.store.claim(self.device, self.digest, self.nonce, self.endpoint)
        with self.assertRaises(ValueError):
            self.store.acknowledge(created, self.device, self.digest, self.nonce, self.endpoint,
                                   ccp.reset.ResetOperation.RESTART)
        for _ in range(2):
            self.store.acknowledge(created, self.device, self.digest, self.nonce, self.endpoint,
                                   ccp.reset.ResetOperation.FACTORY_RESET)
        result = self.store.wait(created)
        self.assertTrue(result["accepted"])
        self.assertFalse(result["boot_verified"] or result["settings_erasure_verified"] or result["preserve_pairing"])
        self.assertIsNone(self.store.claim(self.device, self.digest, self.nonce, self.endpoint))

    # self: One-shot admission across no FIND, lost ACK, socket failure and changed pairing.
    # Raises AssertionError if ambiguous or retired requests become automatic retransmissions.
    def test_single_transmission_timeout_and_pairing_change_are_explicit(self) -> None:
        for mode in ("no_find", "lost_ack", "send_error", "new_pairing"):
            self.store = ccp.reset.ResetRequests(lambda: self.now)
            created = self.store.enqueue(self.device, "SIMULATED", self.digest, ccp.reset.CONFIRMATION_CODE,
                                         ccp.reset.ResetOperation.RESTART)
            if mode != "no_find":
                claimed = self.store.claim(self.device, "c" * 64 if mode == "new_pairing" else self.digest,
                                           self.nonce, self.endpoint)
                self.assertEqual(claimed is None, mode == "new_pairing")
            if mode == "send_error":
                self.store.fail_send(created, OSError("SIMULATED UDP send failure"))
            self.now += ccp.reset.REQUEST_SECONDS + .01
            result = self.store.wait(created)
            self.assertEqual(result["state"], "not_sent" if mode in {"no_find", "new_pairing"} else "ambiguous")
            self.assertFalse(result["accepted"] or result["retry_automatically"])
            self.assertIsNone(self.store.claim(self.device, self.digest, "d" * 32, self.endpoint))

    # self: Real RESET/FACTORYRESET wire proofs with mocked transport and synthetic peer identities.
    # Raises AssertionError if ACK authentication, endpoint/operation binding or 512-byte bounds weaken.
    def test_authenticated_reset_ack_and_fresh_find_route(self) -> None:
        key, pc = b"K" * 32, "e" * 32
        state, listener = Mock(), Mock()
        state.pc_id = pc
        state.retained_keys.return_value = ccp.RetainedKeys(key, None)
        source_activity = ccp.ActivityStore()
        for operation in ccp.reset.ResetOperation:
            responder = ccp.CompanionResponder(state, listener, source_activity)
            responder._resets = self.store = ccp.reset.ResetRequests(lambda: self.now)
            identity = self.store.enqueue(self.device, "SIMULATED", hashlib.sha256(key).hexdigest(),
                                           ccp.reset.CONFIRMATION_CODE, operation)
            values = [self.device, pc, self.nonce]
            find = ccp.encode_datagram("FIND", list(zip(("device", "pc", "nonce"), values))
                                      + [("activity", "5"), ("events", "3"), ("current", "0" * 32), ("state", "none"), ("event_select", "0" * 32),
                                         ("proof", ccp.make_proof(key, "find-events-activity-v6", *values, "0" * 32, "none", "0" * 32))])
            listener.sendto.reset_mock()
            responder._handle_datagram(find, self.endpoint)
            acknowledge_ready(responder, key, self.endpoint)
            command, acknowledgement, _, ack_domain = ccp.reset.COMMANDS[operation]
            sent = [call.args[0] for call in listener.sendto.call_args_list]
            self.assertEqual(ccp.parse_datagram(sent[-1])[0], command)
            self.assertLessEqual(len(sent[-1]), 512)
            ack_values = [self.device, pc, self.nonce, identity, "accepted"]
            ack = ccp.encode_datagram(acknowledgement,
                list(zip(("device", "pc", "nonce", "id", "status"), ack_values))
                + [("proof", ccp.make_proof(key, ack_domain, *ack_values))])
            with self.assertRaisesRegex(ValueError, "current authenticated peer"):
                responder._handle_datagram(ack, (self.endpoint[0], self.endpoint[1] + 1))
            with self.assertRaisesRegex(ValueError, "authentication"):
                responder._handle_datagram(ack[:-1] + (b"0" if ack[-1:] != b"0" else b"1"), self.endpoint)
            state.retained_keys.return_value = ccp.RetainedKeys(b"N" * 32, None)
            with self.assertRaisesRegex(ValueError, "retired association"):
                responder._handle_datagram(ack, self.endpoint)
            state.retained_keys.return_value = ccp.RetainedKeys(key, None)
            other_operation = (ccp.reset.ResetOperation.FACTORY_RESET if operation == ccp.reset.ResetOperation.RESTART
                               else ccp.reset.ResetOperation.RESTART)
            other_command = ccp.reset.COMMANDS[other_operation]
            wrong_operation_ack = ccp.encode_datagram(other_command[1],
                list(zip(("device", "pc", "nonce", "id", "status"), ack_values))
                + [("proof", ccp.make_proof(key, other_command[3], *ack_values))])
            with self.assertRaisesRegex(ValueError, "live transmitted reset request"):
                responder._handle_datagram(wrong_operation_ack, self.endpoint)
            responder._handle_datagram(ack, self.endpoint)
            responder._handle_datagram(ack, self.endpoint)
            self.assertEqual(self.store.wait(identity)["state"], "accepted")
            before = len(listener.sendto.call_args_list)
            responder._handle_datagram(find, self.endpoint)
            acknowledge_ready(responder, key, self.endpoint)
            self.assertFalse(any(ccp.parse_datagram(call.args[0])[0] == command
                                 for call in listener.sendto.call_args_list[before:]))

    # self: Public tool boundary and the skill's explicit-current-message execution constraint.
    # Raises AssertionError if the known code becomes a default or factory intent is conflated with restart.
    def test_tools_reject_implicit_reset_and_skill_requires_current_user_intent(self) -> None:
        service = ccp.CcpService.__new__(ccp.CcpService)
        service.state, service.responder = Mock(), Mock()
        for name in ("ccp_reset_device", "ccp_factory_reset_device"):
            with self.assertRaises(ValueError):
                ccp.call_tool(service, name, {"device_id": self.device})
            service.state.public_status.assert_not_called()
        skill = (ROOT / "cody-desktop/plugins/cody-codex-plugin/skills/cody-codex/SKILL.md").read_text(encoding="utf-8")
        self.assertIn("current user", skill)
        self.assertIn("ccp_reset_device", skill)
        self.assertIn("ccp_factory_reset_device", skill)
        definitions = {item["name"]: item for item in ccp.tool_catalog()}
        self.assertFalse(definitions["ccp_reset_device"]["annotations"]["destructiveHint"])
        self.assertTrue(definitions["ccp_factory_reset_device"]["annotations"]["destructiveHint"])


class ArchivedChatHandoffTests(unittest.TestCase):
    # self: A returning device whose live bank belongs to a previous epoch of the same PC source.
    # Raises AssertionError if it misses the terminal observation or a new device receives old activity.
    def test_previous_epoch_sees_archive_then_removal(self):
        from ccp_codex_hooks import decode_hook
        from ccp_state_registry import Fact, SOURCE_LIMITS, StateRegistry, ZERO, key_for

        pc = "a" * 32
        registry = StateRegistry()
        binding = registry.binding(pc)
        request = {"request_id": "b" * 16, "source_id": binding["source_id"], "epoch": binding["epoch"]}
        now = time.monotonic_ns()
        registry.observe(decode_hook({"hook_event_name": "SessionStart", "session_id": "old-chat",
                                     "cwd": "D:/example", "emitted_ns": now}, now))
        key = key_for("chat", ("old-chat",))
        staged = registry._records.copy()
        observed = registry._new_observation(now + 1, "native_read")
        registry._replace(staged, key, staged[key], lifecycle=Fact("archived", observed))
        registry._commit(staged)
        staged = registry._records.copy()
        del staged[key]
        registry._commit(staged)

        # Each request goes through the production projection and negotiates its documented baseline.
        for reason in ("epoch_changed", "reconciliation"):
            archived = registry.respond(pc, {**request, "kind": "resync", "revision": ZERO, "reason": reason},
                                        SOURCE_LIMITS)
            self.assertEqual(archived["kind"], "snapshot")
            self.assertEqual([row["lifecycle"]["value"] for row in archived["upserts"] if row["type"] == "chat"],
                             ["archived"])
            removed = registry.respond(pc, {**request, "kind": "next", "base_revision": archived["revision"]},
                                       SOURCE_LIMITS)
            self.assertEqual(removed["kind"], "delta")
            self.assertEqual([(row["type"], row["id"]) for row in removed["remove"]], [key])

        fresh = registry.respond(pc, {**request, "kind": "resync", "revision": ZERO, "reason": "initial"},
                                 SOURCE_LIMITS)
        self.assertEqual(fresh["revision"], removed["revision"])
        self.assertFalse(any(row["type"] == "chat" for row in fresh["upserts"]))


class CompactChatPageTests(unittest.TestCase):
    # self: An isolated native registry with two authenticated test recipients and no network listener.
    def setUp(self):
        from ccp_state_registry import StateRegistry, token

        self.registry = StateRegistry()
        self.pc = "a" * 32
        self.recipient = ("b" * 12, "c" * 64)
        self.zero = "0" * 16
        self.clock = time.monotonic_ns() - 2_000_000
        self.identity = lambda name: token("chat", (name,))

    # session, event, fields: Decoded public hook input for the selected test turn.
    def observe(self, session, event="UserPromptSubmit", **fields):
        from ccp_codex_hooks import decode_hook

        self.clock += 1
        payload = dict(session_id=session, turn_id="turn", hook_event_name=event,
                       cwd="D:/Cody", emitted_ns=self.clock, **fields)
        self.registry.observe(decode_hook(payload, self.clock))

    # view, chat, offset, anchor: The exact compact page and its cursor.
    # colors: Optional genuine project-color metadata, isolated by session ID.
    # expected_work: Current legacy hook intake which the registry may have failed to admit.
    def page(self, view="chats", chat=None, offset=0, anchor=None, colors=None, expected_work=False):
        encoded = self.registry.compact_chat_page(self.pc, self.recipient, view,
            chat or self.zero, offset, anchor or self.zero, colors or {}, expected_work)
        return self._decode_page(view, encoded)

    # view, encoded: Native compact query kind and its complete, authenticated binary page data.
    def _decode_page(self, view, encoded):
        import base64
        import struct

        data = base64.urlsafe_b64decode(encoded + "=" * (-len(encoded) % 4))
        version, status, first, total, count, source = struct.unpack_from("!BBHHBQ", data)
        self.assertEqual(version, 1)
        self.assertEqual(source, int(self.registry.binding(self.pc)["source_id"], 16))
        cursor = 15

        def text_field():
            nonlocal cursor
            end = cursor + 1 + data[cursor]
            text = data[cursor + 1:end].decode("ascii")
            cursor = end
            return text

        rows = []
        for _ in range(count):
            if view == "chats":
                identity, pending, color = struct.unpack_from("!QBB", data, cursor)
                cursor += 10
                rows.append((f"{identity:016x}", pending, color, text_field(), text_field()))
            else:
                identity, kind, state, repeats = struct.unpack_from("!QBBH", data, cursor)
                cursor += 12
                rows.append((f"{identity:016x}", kind, state, repeats, text_field()))
        self.assertEqual(cursor, len(data))
        return status, first, total, rows

    # self: Distinct open turns, an ended chat, an idle chat and a pending question scoped to one recipient.
    def test_only_five_live_chats_and_own_question_first(self):
        for name in "abcdefgh":
            self.observe(name)
        self.observe("g", "Stop")
        self.observe("h", "SessionEnd")
        self.observe("idle", "SessionStart")
        self.registry.observe_title("a", "A" * 120, self.clock / 1e9)
        owner = Mock()
        owner.pending_chat_observations.side_effect = lambda device, association: (
            {"a": self.clock} if (device, association) == self.recipient else {})
        self.registry.attach_questions(owner)
        status, first, count, rows = self.page(colors={"a": 8})
        self.assertEqual((status, first, count), (0, 0, 5))
        self.assertEqual([row[0] for row in rows], [self.identity(n) for n in "afedc"])
        self.assertEqual(rows[0][1:], (1, 8, "Cody", "A" * 93 + "..."))
        owner.pending_chat_observations.assert_called_once_with(*self.recipient)
        with patch("ccp_state_registry.time.monotonic_ns", return_value=self.clock + 121_000_000_000):
            self.assertEqual([r[0] for r in self.page()[3]], [self.identity("a")])
            owner.pending_chat_observations.side_effect = None
            owner.pending_chat_observations.return_value = {}
            self.assertEqual(self.page(), (0, 0, 0, []))
            self.assertEqual(self.page(expected_work=True), (2, 0, 0, []))

    # self: Genuine grouped calls to two chats and a changed list while paging through one.
    def test_stable_feed_anchor_and_exclusive_next(self):
        for session in ("one", "two"):
            self.observe(session)
        for tool, identity in (("Read", "r1"), ("Read", "r2"), ("Write", "w"), ("Bash", "b"), ("Glob", "g")):
            self.observe("one", "PreToolUse", tool_name=tool, tool_use_id=identity)
            self.observe("one", "PostToolUse", tool_name=tool, tool_use_id=identity)
        self.observe("two", "PreToolUse", tool_name="OtherTool", tool_use_id="other")
        chosen = self.identity("one")
        first = self.page("events", chosen)
        self.assertEqual(first[:3], (0, 0, 4))
        last = first[3][-1][0]
        tail = self.page("events", chosen, 1, last)
        self.assertEqual(tail[:3], (0, 3, 4))
        self.assertEqual(tail[3][0][2:4], (2, 2))
        self.observe("one", "PreToolUse", tool_name="Additional", tool_use_id="new")
        resumed = self.page("events", chosen, 0, last)
        self.assertEqual(resumed[3][0], first[3][-1])
        self.assertEqual(self.page("events", chosen, 0, "f" * 16), (1, 0, 0, []))
        self.assertEqual(self.page("events", self.identity("missing")), (1, 0, 0, []))

    # self: The real 64-slot hook cache receives stopped sessions, a pending question and an unfinished tool.
    def test_completed_sessions_make_room_without_losing_pending_work(self):
        from ccp_state_registry import SOURCE_LIMITS

        ledger = interactions.InteractionStore()
        owner = activity.ActivityStore(state_registry=self.registry)
        self.registry.attach_questions(ledger)
        device, association = self.recipient

        def observe(session, name="UserPromptSubmit", **fields):
            self.clock += 1
            owner.observe(dict(session_id=session, turn_id="turn", hook_event_name=name,
                               cwd="D:/Cody", emitted_ns=self.clock, **fields))

        question = interactions.EventPayload(interactions.EventKind.QUESTION, "Cody",
            "Choose view", "Which view?", (
                interactions.Choice("events", "Events", "Show events.", interactions.Tone.POSITIVE),
                interactions.Choice("list", "Chat list", "Show the list.", interactions.Tone.NEUTRAL)))
        with patch.dict(SOURCE_LIMITS, chats=68):
            observe("question-owner")
            ticket = ledger.enqueue(device, question, "LAN", association_id=association)
            ledger.associate_question(ticket["request_id"], "question-owner", "turn")
            observe("question-owner", "Stop")
            observe("tool-owner")
            observe("tool-owner", "PreToolUse", tool_use_id="unfinished", tool_name="Read")
            observe("tool-owner", "Stop")

            for index in range(62):
                session = f"finished-{index:02d}"
                observe(session)
                observe(session, "Stop")
            self.assertEqual(len(owner.list_sessions()), 64)

            observe("new-one")
            observe("new-two")
            sessions = owner.list_sessions()
            retained = {session["session_id"] for session in sessions}
            self.assertEqual(len(retained), 64)
            self.assertTrue({"question-owner", "tool-owner", "new-one", "new-two"} <= retained)
            self.assertFalse({"finished-00", "finished-01"} & retained)
            self.assertEqual({session["session_id"] for session in sessions if session["followed"]}, {"new-two"})
            status, _, total, rows = self._decode_page("chats", owner.compact_chat_page(
                self.pc, self.recipient, "chats", self.zero, 0, self.zero))
            self.assertEqual((status, total), (0, 3))
            self.assertEqual([row[:2] for row in rows],
                             [(self.identity("question-owner"), 1), (self.identity("new-two"), 0),
                              (self.identity("new-one"), 0)])

    # self: Two observed chats share one diagnostic slot. A paired recipient asks for the second chat.
    def test_live_chat_and_anchored_events_survive_full_diagnostic_registry(self):
        from ccp_codex_hooks import decode_hook
        from ccp_state_registry import SOURCE_LIMITS, StateRegistry

        limited = StateRegistry()
        owner = activity.ActivityStore(state_registry=limited)
        ledger = interactions.InteractionStore()
        limited.attach_questions(ledger)
        device, association = self.recipient
        history = []

        def observe(session, event="UserPromptSubmit", **fields):
            self.clock += 1
            payload = dict(session_id=session, turn_id="turn", hook_event_name=event,
                           cwd="D:/Cody", emitted_ns=self.clock, **fields)
            owner.observe(payload)
            history.append(payload)

        def live(view="chats", chat=None, anchor=None):
            data = owner.compact_chat_page(self.pc, self.recipient, view, chat or self.zero,
                                           0, anchor or self.zero)
            return self._decode_page(view, data)

        alpha, beta = [self.identity(name) for name in ("first", "second")]
        with patch.dict(SOURCE_LIMITS, chats=1):
            observe("first")
            observe("second")
            for tool, identity in (("Read", "r1"), ("Read", "r2"), ("Write", "w1")):
                observe("second", "PreToolUse", tool_name=tool, tool_use_id=identity)
                observe("second", "PostToolUse", tool_name=tool, tool_use_id=identity)
            observe("first", "PreToolUse", tool_name="Bash", tool_use_id="a1")

            observed_chats = ccp.state_tools.read_state(limited, self.pc, {"view": "chats", "limit": 8})
            self.assertEqual([row["id"] for row in observed_chats["rows"]], [alpha])
            self.assertEqual([row[0:2] for row in live()[3]], [(alpha, 0), (beta, 0)])

            entries = live("events", beta)
            self.assertEqual(entries[:3], (0, 0, 2))
            repeated = entries[3][1]
            self.assertEqual([row[2:4] for row in entries[3]], [(2, 1), (2, 2)])
            self.assertEqual(live("events", beta, repeated[0])[3], [repeated])
            self.assertNotIn(live("events", alpha)[3][0][0], [row[0] for row in entries[3]])

            question = interactions.EventPayload(interactions.EventKind.QUESTION, "Cody",
                "Choose view", "Which view?", (
                    interactions.Choice("events", "Events", "Show events.", interactions.Tone.POSITIVE),
                    interactions.Choice("list", "Chat list", "Show the list.", interactions.Tone.NEUTRAL)))
            pending = ledger.enqueue(device, question, "LAN", association_id=association)
            ledger.associate_question(pending["request_id"], "second", "turn")
            self.assertEqual([row[0:2] for row in live()[3]], [(beta, 1), (alpha, 0)])
            self.assertEqual(ledger.answer(device, pending["request_id"], "events", association), "received")
            observe("second", "Stop")
            self.assertEqual([row[0] for row in live()[3]], [alpha])

        # The fully admitted reference graph is reconstructed only from the same accepted hook boundaries.
        for payload in history:
            self.registry.observe(decode_hook(payload, payload["emitted_ns"]))
        self.assertEqual(self.page("events", beta), entries)
        self.assertEqual(self.page("events", beta, anchor=repeated[0])[3], [repeated])

    # self: Confirmed heartbeat and its independently bound, read-only CHATCAP request.
    def test_wire_rejects_forged_cursor_endpoint_and_signed_invalid_offset(self):
        key = bytes(range(32))
        device = self.recipient[0]
        source = ("192.0.2.30", ccp.DEVICE_PORT)
        peer = ccp.EventPeer("d" * 32, key, source, time.monotonic())
        state = Mock(pc_id=self.pc)
        state.retained_keys.return_value = ccp.RetainedKeys(key, None)
        wire = ccp.CompanionResponder(state, Mock(), activity.ActivityStore(state_registry=self.registry))
        wire._event_peers[device] = peer
        fields = dict(device=device, pc=self.pc, nonce=peer.nonce, seq="1" * 16, view="chats",
                      chat=self.zero, offset="0", anchor=self.zero)
        proof = ccp.make_proof(key, "chat-cap-v1", *fields.values())
        wire._accept_chat_page(dict(fields, proof=proof), source)
        raw, sent_to = wire._socket.sendto.call_args.args
        self.assertEqual(sent_to, source)
        kind, reply = ccp.parse_datagram(raw)
        self.assertEqual((kind, reply["seq"], reply["view"]), ("CHATPAGE", fields["seq"], "chats"))
        self.assertEqual(reply["proof"], ccp.make_proof(key, "chat-page-v1", *fields.values(), reply["data"]))
        with self.assertRaises(ValueError):
            wire._accept_chat_page(dict(fields, proof=proof, seq="2" * 16), source)
        with self.assertRaises(ValueError):
            wire._accept_chat_page(dict(fields, proof=proof), ("192.0.2.31", ccp.DEVICE_PORT))
        fields.update(view="events", chat="a" * 16, offset="2", anchor="4" * 16)
        with self.assertRaises(ValueError):
            wire._accept_chat_page(dict(fields, proof=ccp.make_proof(key, "chat-cap-v1", *fields.values())), source)


class CompactChatReceiverTests(unittest.TestCase):
    # self: A native build of the firmware receiver consumes wire frames from the real PC encoder.
    def test_live_directory_and_anchored_chat_feed(self):
        import struct
        from ccp_compact_chat import EVENT_ROW, pack_page

        source = "123456789abcdef0"
        directory_rows = []
        for identity in range(1, 6):
            title = f"Chat {identity}".encode("ascii")
            directory_rows.append(struct.pack("!QBB", identity, identity == 1, 4)
                                  + b"\x04Cody" + bytes([len(title)]) + title)
        events = [EVENT_ROW.pack(identity, 0, 2, 2) + b"\x04Read" for identity in range(91, 95)]
        directory = pack_page(source, 0, total=5, rows=directory_rows)
        first = pack_page(source, 0, total=4, rows=events[:3])
        last = pack_page(source, 0, first=3, total=4, rows=events[3:])
        output = ROOT / "artifacts/checks/cody-ccp/compact-chat-receiver"
        output.mkdir(parents=True, exist_ok=True)
        net = "cody-device/components/LUNASHELL_platform/src/network"
        executable = output / "compact-chat-receiver.exe"
        includes = (net, "cody-device/components/CODY_domain/include", "cody-device/simulator/native/platform",
                    "cody-device/simulator/native/audio_platform")
        inputs = [f"{net}/LUNASHELL_codex_compact_chats.cpp", "scripts/tests/cody_native/compact_chat_receiver.cpp"]
        command = compile_command(prepare_host_compiler(), includes, inputs, executable, cxx_standard=20)
        run_stage(command, output, "compile")
        run_stage([str(executable), directory, first, last], output, "contract")


class ChatFlowTests(unittest.TestCase):
    # self: A source with one chat slot, an actual rejection and then a changed generation.
    # Raises AssertionError if permanent partial history keeps a recovered receiver in an error loop.
    def test_capacity_error_expires_with_its_generation_but_partial_coverage_survives(self):
        from ccp_codex_hooks import decode_hook
        from ccp_state_registry import RegistryRejection, SOURCE_LIMITS, StateRegistry, ZERO

        pc = "a" * 32
        registry = StateRegistry()
        binding = registry.binding(pc)
        common = dict(request_id="b" * 16, source_id=binding["source_id"], epoch=binding["epoch"])
        clock = time.monotonic_ns()

        def event(session, name):
            nonlocal clock
            clock += 1
            payload = dict(session_id=session, turn_id="turn", hook_event_name=name,
                           cwd="D:/example", emitted_ns=clock)
            registry.observe(decode_hook(payload, clock))

        def request(kind, **params):
            return registry.respond(pc, dict(common, kind=kind, **params), SOURCE_LIMITS)

        with patch.dict(SOURCE_LIMITS, chats=1):
            event("held", "UserPromptSubmit")
            revision = request("resync", revision=ZERO)["revision"]
            with self.assertRaises(RegistryRejection):
                event("other", "UserPromptSubmit")
            self.assertEqual(request("next", base_revision=revision)["code"], "capacity_exceeded")
            event("held", "Stop")
            update = request("next", base_revision=revision)
            self.assertEqual(update["kind"], "delta")
            chats = next(row for row in update["coverage"] if row["kind"] == "chat")
            self.assertEqual((chats["state"], chats["admitted"]), ("partial", 1))
            revision = update["revision"]
            self.assertEqual(request("next", base_revision=revision)["kind"], "no_change")
            with self.assertRaises(RegistryRejection):
                event("other", "UserPromptSubmit")
            self.assertEqual(request("next", base_revision=revision)["code"], "capacity_exceeded")

    # self: Real registry and hook decoder with deterministic synthetic native history for two chats.
    # Raises AssertionError if grouping, durable IDs, source labels or profile separation are incorrect.
    def test_grouped_feed_is_scoped_and_identity_survives_new_calls(self):
        from ccp_codex_hooks import decode_hook
        from ccp_state_registry import StateRegistry, SOURCE_LIMITS, ZERO, key_for

        registry = StateRegistry()
        pc = "e" * 32
        binding = registry.binding(pc)
        sequence = time.monotonic_ns()

        def observe(chat, event, **fields):
            nonlocal sequence
            sequence += 1
            payload = {"session_id": chat, "turn_id": "turn", "hook_event_name": event,
                       "cwd": "D:/project-" + chat, "emitted_ns": sequence, **fields}
            registry.observe(decode_hook(payload, sequence))

        def snapshot(profile=True, since=None):
            request = {"request_id": "c" * 16, "source_id": binding["source_id"], "epoch": binding["epoch"]}
            if since is None:
                request.update(kind="resync", revision=ZERO)
            else:
                request.update(kind="next", base_revision=since)
            return registry.respond(pc, request, SOURCE_LIMITS, chat_activity=profile)

        for chat in ("alpha", "beta"):
            observe(chat, "UserPromptSubmit")
            observe(chat, "PreToolUse", tool_name="Bash", tool_use_id="call-1")
        first = snapshot()
        alpha = key_for("turn", ("alpha", "turn"))[1]
        beta = key_for("turn", ("beta", "turn"))[1]
        groups = {row["turn"]: row for row in first["upserts"] if row["type"] == "tool_call" and "activity_key" in row}
        self.assertEqual(set(groups), {alpha, beta})
        anchor = groups[alpha]["activity_key"]
        self.assertNotEqual(anchor, groups[beta]["activity_key"])
        self.assertEqual({row["project"]["value"] for row in first["upserts"] if row["type"] == "chat"},
                         {"project-alpha", "project-beta"})
        observe("alpha", "PreToolUse", tool_name="Bash", tool_use_id="call-2")
        delta = snapshot(since=first["revision"])
        changes = [row for row in delta["upserts"] if row["type"] == "tool_call"]
        self.assertEqual(len(changes), 2)
        self.assertTrue(all(row["turn"] == alpha for row in changes))
        self.assertEqual([(row["activity_key"], row["activity_count"]) for row in changes if "activity_key" in row],
                         [(anchor, 2)])
        observe("alpha", "PostCompact", trigger="auto")
        reported = [row for row in snapshot()["upserts"] if row["type"] == "turn" and "compaction" in row]
        self.assertEqual([(row["id"], row["compaction"]["value"]) for row in reported], [(alpha, "auto")])
        self.assertNotEqual(reported[0]["activity_key"], anchor)
        original_profile = snapshot(profile=False)
        for row in original_profile["upserts"]:
            self.assertTrue({"activity_key", "activity_count", "project", "activity_label", "compaction"}.isdisjoint(row))
        refs = {value["evidence"] for row in original_profile["upserts"] for value in row.values()
                if isinstance(value, dict) and value.get("evidence")}
        self.assertEqual(refs, {evidence["id"] for evidence in original_profile["evidence"]})
        tight = registry.respond(pc, {"kind": "resync", "request_id": "c" * 16, "revision": ZERO,
            "source_id": binding["source_id"], "epoch": binding["epoch"]},
            {**SOURCE_LIMITS, "evidence": len(refs)})
        self.assertEqual(tight["kind"], "snapshot")


class NativeArchiveAdmissionTests(unittest.TestCase):
    # self: Real metadata reader, bounded source registry and a private temporary native index.
    def test_only_confirmed_archives_release_quiescent_chats_and_can_reopen(self):
        from ccp_chat_title import NativeChatTitleReader
        from ccp_codex_hooks import decode_hook
        from ccp_state_registry import RegistryRejection, SOURCE_LIMITS, StateRegistry, key_for

        owner = "e" * 32
        storage = Mock()
        storage.load.return_value = None
        storage.save.side_effect = lambda document: setattr(storage.load, "return_value", document)
        pinned = Mock()
        pinned.associated_question_turns.return_value = {("question", "turn-old")}

        with tempfile.TemporaryDirectory() as directory, patch.dict(SOURCE_LIMITS, chats=5), contextlib.ExitStack() as resources:
            reader = NativeChatTitleReader()
            reader.home = Path(directory).resolve()
            db = resources.enter_context(contextlib.closing(sqlite3.connect(reader.home / "state_5.sqlite")))
            db.execute("CREATE TABLE threads(id TEXT PRIMARY KEY, archived INTEGER)")
            db.executemany("INSERT INTO threads VALUES (?,?)",
                           [("old-a", 1), ("old-b", 1), ("working", 1), ("question", 1), ("keep", 0)])
            db.commit()
            registry = StateRegistry(storage, owner, archive_reader=reader.read_archive_states)
            registry.attach_questions(pinned)

            def observe(chat, event, turn="turn-old", **fields):
                now = time.monotonic_ns()
                payload = dict(session_id=chat, turn_id=turn, hook_event_name=event,
                               cwd="C:/Cody", emitted_ns=now, **fields)
                registry.observe(decode_hook(payload, now))

            def response(request_kind, revision):
                binding = registry.binding(owner)
                request = dict(kind=request_kind, epoch=binding["epoch"], source_id=binding["source_id"],
                               request_id="c" * 16)
                request["revision" if request_kind == "resync" else "base_revision"] = revision
                return registry.respond(owner, request, SOURCE_LIMITS, chat_activity=True)

            for name in ("old-a", "old-b", "working", "question", "keep"):
                observe(name, "UserPromptSubmit")
                if name == "working":
                    observe(name, "PreToolUse", tool_name="Bash", tool_use_id="running-call")
                observe(name, "Stop")
            before = response("resync", "0000000000000000")
            self.assertEqual(before["kind"], "snapshot")
            observe("live-a", "UserPromptSubmit")
            observe("live-b", "UserPromptSubmit")
            closing = response("next", before["revision"])
            archived = {row["id"] for row in closing["upserts"] if row["type"] == "chat"
                        and row["lifecycle"]["value"] == "archived"}
            self.assertEqual(archived, {key_for("chat", (name,))[1] for name in ("old-a", "old-b")})
            self.assertTrue(any(e["provenance"] == "native_read" for e in closing["evidence"]))
            latest = response("next", closing["revision"])
            self.assertEqual({row["id"] for row in latest["remove"] if row["type"] == "chat"}, archived)

            registry = StateRegistry(storage, owner, archive_reader=reader.read_archive_states)
            registry.attach_questions(pinned)
            with self.assertRaisesRegex(RegistryRejection, "retired"):
                observe("old-a", "UserPromptSubmit", "turn-new")
            with self.assertRaisesRegex(RegistryRejection, "No closed chat"):
                observe("no-room", "UserPromptSubmit")
            db.execute("UPDATE threads SET archived=0 WHERE id='old-a'")
            db.execute("UPDATE threads SET archived=1 WHERE id='keep'")
            db.commit()
            with self.assertRaisesRegex(RegistryRejection, "retired"):
                observe("old-a", "SessionStart", "turn-new")
            with self.assertRaisesRegex(RegistryRejection, "retired"):
                observe("old-a", "UserPromptSubmit")
            observe("old-a", "UserPromptSubmit", "turn-new")
            self.assertIn(key_for("chat", ("old-a",)), registry._records)
            self.assertIn(key_for("turn", ("old-a", "turn-new")), registry._records)
            self.assertNotIn(key_for("turn", ("old-a", "turn-old")), registry._records)
            self.assertIn(key_for("chat", ("question",)), registry._records)
            self.assertIn(key_for("tool_call", ("working", "turn-old", "running-call")), registry._records)


class InteractionTests(unittest.TestCase):
    # self: Independent paired recipients, a queued question and its exact native chat association.
    # Raises AssertionError if expired, answered, unassociated or foreign tickets appear in the directory.
    def test_compact_question_directory_is_scoped_and_only_until_user_answers(self):
        association = "e" * 64
        ticket = self.store.enqueue(self.device, self.payload, "LAN", association_id=association)
        self.assertEqual(self.store.pending_chat_observations(self.device, association), {})
        self.store.associate_question(ticket["request_id"], "visible-chat", "active-turn")
        self.assertEqual(set(self.store.pending_chat_observations(self.device, association)), {"visible-chat"})
        self.assertEqual(self.store.pending_chat_observations(self.device, "d" * 64), {})
        self.assertEqual(self.store.pending_chat_observations("123456789abc", association), {})
        self.store.answer(self.device, ticket["request_id"], "redis", association)
        self.assertEqual(self.store.pending_chat_observations(self.device, association), {})
        late = self.store.enqueue(self.device, self.payload, "LAN", association_id=association)
        self.store.associate_question(late["request_id"], "late-chat", "turn")
        self.now += 181
        self.assertEqual(self.store.pending_chat_observations(self.device, association), {})

    # self: Three independently owned questions with one explicit authenticated navigation request.
    # Raises AssertionError if navigation changes capabilities, selects answers or extends parked deadlines.
    def test_question_queue_keeps_private_ownership_and_explicit_navigation(self) -> None:
        association = "a" * 64
        tickets = [self.store.enqueue(self.device, replace(self.payload, title=f"Question {index}"),
                   "LAN", association_id=association) for index in range(3)]
        first = self.store.snapshot(self.device, association)
        projection = interactions.decode_payload(first[3])
        self.assertEqual(projection.pending_question_count, 3)
        self.assertEqual([entry.request_id for entry in projection.pending_questions],
                         [ticket["request_id"] for ticket in tickets[:2]])
        self.now += 5
        second = self.store.snapshot(self.device, association, first[0], "pending", tickets[1]["request_id"])
        self.assertEqual(second[:3], (tickets[1]["request_id"], "pending", "175"))
        self.assertEqual([entry.request_id for entry in interactions.decode_payload(second[3]).pending_questions],
                         [ticket["request_id"] for ticket in tickets[1:]])
        confirmed = self.store.snapshot(self.device, association, second[0], "pending")
        self.assertEqual(confirmed[0], second[0])
        for ticket in tickets:
            self.assertEqual(self.store.poll(ticket["request_id"], ticket["capability"])["state"], "pending")
        with self.assertRaises(ValueError):
            self.store.poll(tickets[0]["request_id"], tickets[1]["capability"])
        with self.assertRaises(ValueError):
            self.store.snapshot(self.device, association, second[0], "sending", tickets[2]["request_id"])

    # self: Lost EVENT handoff followed by cancellation of the offered successor.
    # Raises AssertionError if the unpublished ownership transfer strands the original question behind an impossible ACK.
    def test_lost_handoff_can_withdraw_target_without_stranding_current_question(self) -> None:
        association = "a" * 64
        first = self.store.enqueue(self.device, self.payload, "LAN", association_id=association)
        second = self.store.enqueue(self.device, self.payload, "LAN", association_id=association)
        self.store.snapshot(self.device, association)
        offered = self.store.snapshot(self.device, association, first["request_id"], "pending", second["request_id"])
        self.assertEqual(offered[0], second["request_id"])
        self.store.cancel(second["request_id"], second["capability"])
        retry = self.store.snapshot(self.device, association, first["request_id"], "pending", second["request_id"])
        self.assertEqual(retry[0], first["request_id"])
        self.assertEqual(interactions.decode_payload(retry[3]).pending_question_count, 1)
        self.store.cancel(first["request_id"], first["capability"])
        self.assertEqual(self.store.snapshot(self.device, association, first["request_id"], "pending")[:2],
                         (first["request_id"], "cancelled"))

    # self: A deliberate Back on a manually opened history row uses an authenticated FIND.
    # Raises AssertionError if parking consumes a notice, chooses a reply or blocks a later arrival.
    def test_history_back_keeps_unread_and_releases_next_event(self):
        key = bytes(range(32))
        association = hashlib.sha256(key).hexdigest()
        pc = "a" * 32
        source = ("192.0.2.10", ccp.DEVICE_PORT)
        owner = Mock(pc_id=pc)
        owner.retained_keys.return_value = ccp.RetainedKeys(key, None)
        responder = ccp.CompanionResponder(owner, Mock(), activity.ActivityStore(), self.store)
        notice = interactions.EventPayload(interactions.EventKind.NOTICE, "", "Update", "Update available")
        first = self.store.enqueue(self.device, notice, "LAN", association_id=association)
        later = self.store.enqueue(self.device, notice, "LAN", association_id=association)

        def back(request_id, nonce):
            values = [self.device, pc, nonce]
            fields = list(zip(("device", "pc", "nonce"), values))
            fields += [("activity", "5"), ("events", "3"), ("current", request_id),
                       ("state", "parked"), ("event_select", interactions.ZERO_TICKET)]
            signature = ccp.make_proof(key, "find-events-activity-v6", *values,
                                       request_id, "parked", interactions.ZERO_TICKET)
            responder._handle_datagram(ccp.encode_datagram("FIND", fields + [("proof", signature)]), source)
            acknowledge_ready(responder, key, source)

        self.store.snapshot(self.device, association, selection_request_id=first["request_id"])
        self.store.park_presentation(self.device, "f" * 64, first["request_id"])
        self.assertEqual(self.store.snapshot(self.device, association)[0], first["request_id"])
        question = self.store.enqueue(self.device, self.payload, "LAN", association_id=association)
        self.assertEqual(self.store.snapshot(self.device, association)[0], question["request_id"])
        back(first["request_id"], "b" * 32)
        back(first["request_id"], "c" * 32)
        self.assertEqual(self.store.snapshot(self.device, association)[0], question["request_id"])
        self.assertTrue(self.store.poll(first["request_id"], first["capability"])["retained_until_read"])
        self.store.snapshot(self.device, association, selection_request_id=question["request_id"])
        back(question["request_id"], "d" * 32)
        self.assertEqual(self.store.snapshot(self.device, association)[0], interactions.ZERO_TICKET)
        self.assertEqual(self.store.snapshot(self.device, association, selection_request_id=later["request_id"])[0],
                         later["request_id"])
        self.assertNotIn("answer", self.store.poll(question["request_id"], question["capability"]))
        self.assertEqual(self.store.snapshot(self.device, association, selection_request_id=first["request_id"])[0],
                         first["request_id"])
        self.assertEqual(self.store.snapshot(self.device, association, selection_request_id=question["request_id"])[0],
                         question["request_id"])

    # self: Two native completion notices and an independent caller-owned question.
    # Raises AssertionError if explicit notice dismissal cannot release the selected item or retires a question.
    def test_informational_dismissal_advances_notices_and_cannot_answer_questions(self) -> None:
        association = "a" * 64
        notice = interactions.EventPayload(interactions.EventKind.REPLY_READY, "", "Chat waiting", "Review the reply.")
        first = self.store.enqueue(self.device, notice, "LAN", association_id=association, native_session="chat-one")
        second = self.store.enqueue(self.device, notice, "LAN", association_id=association, native_session="chat-two")
        self.assertEqual(self.store.snapshot(self.device, association, selection_request_id=first["request_id"])[0], first["request_id"])
        with self.assertRaises(ValueError):
            self.store.acknowledge_notice(self.device, first["request_id"], "b" * 64)
        self.store.acknowledge_notice(self.device, first["request_id"], association)
        self.store.acknowledge_notice(self.device, first["request_id"], association)
        self.assertEqual(self.store.snapshot(self.device, association)[0], interactions.ZERO_TICKET)
        self.assertEqual(self.store.snapshot(self.device, association, selection_request_id=second["request_id"])[0],
                         second["request_id"])
        question = self.store.enqueue(self.device, self.payload, "LAN", association_id=association)
        self.store.snapshot(self.device, association)
        with self.assertRaises(ValueError):
            self.store.acknowledge_notice(self.device, question["request_id"], association)
        self.assertEqual(self.store.poll(question["request_id"], question["capability"])["state"], "pending")

    # self: Restarted volatile broker with a successor already queued before the device reconnects.
    # Raises AssertionError if a lost question blocks until timeout, exposes the successor early or invents an answer.
    def test_restart_retires_unknown_open_question_before_publishing_successor(self) -> None:
        association = "a" * 64
        first = self.store.enqueue(self.device, self.payload, "LAN", association_id=association)
        self.store.snapshot(self.device, association)
        restarted = interactions.InteractionStore(lambda: self.now)
        second = restarted.enqueue(self.device, self.payload, "LAN", association_id=association)
        for state in ("pending", "sending", "received"):
            self.assertEqual(restarted.snapshot(self.device, association, first["request_id"], state),
                             (first["request_id"], "unavailable", "0", "-"))
        self.assertFalse(restarted._tickets[second["request_id"]].published)
        self.assertEqual(restarted.answer(self.device, first["request_id"], "memory"), "unknown")
        self.assertEqual(restarted.snapshot(self.device, association, first["request_id"], "rejected")[:2],
                         (second["request_id"], "pending"))
        self.assertEqual(restarted.poll(second["request_id"], second["capability"])["state"], "pending")

    # self: Signed device observation admitted through the production responder after loss of host tickets.
    # Raises AssertionError if identity/state tampering bypasses retirement or authentic retirement suppresses the successor.
    def test_find_question_observation_is_bound_to_its_proof(self) -> None:
        key = bytes(range(32))
        state, listener = Mock(pc_id="a" * 32), Mock()
        state.retained_keys.return_value = ccp.RetainedKeys(key, None)
        association = hashlib.sha256(key).hexdigest()
        queued = self.store.enqueue(self.device, self.payload, "LAN", association_id=association)
        responder = ccp.CompanionResponder(state, listener, activity.ActivityStore(), self.store)
        source = ("192.0.2.10", ccp.DEVICE_PORT)
        values = [self.device, state.pc_id, "b" * 32, "c" * 32, "sending"]
        fields = list(zip(("device", "pc", "nonce", "current", "state"), values))
        fields += [("activity", "5"), ("events", "3"), ("event_select", "0" * 32)]
        proof = ccp.make_proof(key, "find-events-activity-v6", *values, "0" * 32)
        for name, changed in (("current", "d" * 32), ("state", "rejected")):
            altered = [(field, changed if field == name else value) for field, value in fields]
            with self.assertRaises(ValueError):
                responder._handle_datagram(ccp.encode_datagram("FIND", altered + [("proof", proof)]), source)
        self.assertFalse(self.store._tickets[queued["request_id"]].published)
        responder._handle_datagram(ccp.encode_datagram("FIND", fields + [("proof", proof)]), source)
        acknowledge_ready(responder, key, source)
        kind, event = ccp.parse_datagram(listener.sendto.call_args.args[0])
        self.assertEqual((kind, event["id"], event["state"], event["data"]),
                         ("EVENT", values[3], "unavailable", "-"))
        values[-1] = "rejected"
        fields = list(zip(("device", "pc", "nonce", "current", "state"), values))
        responder._handle_datagram(ccp.encode_datagram("FIND", fields + [("activity", "5"), ("events", "3"), ("event_select", "0" * 32),
            ("proof", ccp.make_proof(key, "find-events-activity-v6", *values, "0" * 32))]), source)
        acknowledge_ready(responder, key, source)
        self.assertEqual(ccp.parse_datagram(listener.sendto.call_args.args[0])[1]["id"], queued["request_id"])

    # self: Two sequential questions with a lost terminal packet/ACK and one active association.
    # Raises AssertionError if publication bypasses device closure or extends the queued deadline.
    def test_next_question_waits_for_authenticated_device_closure(self) -> None:
        association = "a" * 64
        first = self.store.enqueue(self.device, self.payload, "LAN", association_id=association)
        self.store.snapshot(self.device, association)
        self.store.answer(self.device, first["request_id"], "memory")
        answer = self.store.poll(first["request_id"], first["capability"])
        self.store.poll(first["request_id"], first["capability"], acknowledge_answer_id=answer["answer_id"])
        second = self.store.enqueue(self.device, self.payload, "LAN", association_id=association)
        self.now += 9
        self.assertEqual(self.store.snapshot(self.device, association)[:2], (first["request_id"], "delivered"))
        for device, state, digest in ((self.device, "pending", association),
                                      (self.device, "delivered", "b" * 64),
                                      ("012345abcdef", "delivered", association)):
            with self.assertRaises(ValueError):
                self.store.acknowledge_terminal(device, first["request_id"], state, digest)
        self.assertEqual(self.store.snapshot(self.device, association)[0], first["request_id"])
        self.store.acknowledge_terminal(self.device, first["request_id"], "delivered", association)
        self.store.acknowledge_terminal(self.device, first["request_id"], "delivered", association)
        # The transport receipt precedes the visible result. Retain it until Cody leaves that question.
        self.assertEqual(self.store.snapshot(self.device, association, first["request_id"], "delivered")[0],
                         first["request_id"])
        self.assertEqual(self.store.snapshot(self.device, association)[:3],
                         (second["request_id"], "pending", str(180 - int(self.now - 100))))

    # self: Local expiry after recipient delivery and an unpublished cancellation.
    # Raises AssertionError if local closure rewrites the answer or an unseen cancellation blocks a question.
    def test_local_expiry_ack_preserves_recipient_result_and_unpublished_ticket_does_not_block(self) -> None:
        association = "a" * 64
        first = self.store.enqueue(self.device, self.payload, "LAN", association_id=association)
        self.store.snapshot(self.device, association)
        self.store.answer(self.device, first["request_id"], "redis")
        answer = self.store.poll(first["request_id"], first["capability"])
        self.store.poll(first["request_id"], first["capability"], acknowledge_answer_id=answer["answer_id"])
        self.store.acknowledge_terminal(self.device, first["request_id"], "expired", association)
        self.assertEqual(self.store.poll(first["request_id"], first["capability"])["state"], "delivered")
        cancelled = self.store.enqueue(self.device, self.payload, "LAN", association_id=association)
        self.store.cancel(cancelled["request_id"], cancelled["capability"])
        with self.assertRaises(ValueError):
            self.store.acknowledge_terminal(self.device, cancelled["request_id"], "cancelled", association)
        next_ticket = self.store.enqueue(self.device, self.payload, "LAN", association_id=association)
        self.assertEqual(self.store.snapshot(self.device, association)[0], next_ticket["request_id"])

    # self: Real signed EVENTACK packets against the production responder and isolated socket mock.
    # Raises AssertionError if a wrong source, stale nonce, forged proof or retired key releases the next ticket.
    def test_terminal_ack_requires_current_peer_nonce_proof_and_association(self) -> None:
        key = bytes(range(32))
        association = hashlib.sha256(key).hexdigest()
        first = self.store.enqueue(self.device, self.payload, "LAN", association_id=association)
        state = Mock(pc_id="a" * 32)
        state.retained_keys.return_value = ccp.RetainedKeys(key, None)
        responder = ccp.CompanionResponder(state, Mock(), activity.ActivityStore(), self.store)
        source = ("192.0.2.10", ccp.DEVICE_PORT)
        values = [self.device, state.pc_id, "b" * 32]
        find = ccp.encode_datagram("FIND", list(zip(("device", "pc", "nonce"), values)) +
            [("activity", "5"), ("events", "3"), ("current", "0" * 32), ("state", "none"), ("event_select", "0" * 32), ("proof", ccp.make_proof(key, "find-events-activity-v6", *values, "0" * 32, "none", "0" * 32))])
        responder._handle_datagram(find, source)
        acknowledge_ready(responder, key, source)
        self.store.cancel(first["request_id"], first["capability"])
        second = self.store.enqueue(self.device, self.payload, "LAN", association_id=association)
        ack_values = values + [first["request_id"], "cancelled"]
        fields = list(zip(("device", "pc", "nonce", "id", "state"), ack_values))
        ack = ccp.encode_datagram("EVENTACK", fields + [("proof", ccp.make_proof(key, "event-ack", *ack_values))])
        with self.assertRaises(ValueError):
            responder._handle_datagram(ack, (source[0], source[1] + 1))
        with self.assertRaises(ValueError):
            responder._handle_datagram(ccp.encode_datagram("EVENTACK", fields + [("proof", "0" * 64)]), source)
        stale_values = [*values[:2], "c" * 32, *ack_values[3:]]
        with self.assertRaises(ValueError):
            responder._handle_datagram(ccp.encode_datagram("EVENTACK",
                list(zip(("device", "pc", "nonce", "id", "state"), stale_values)) +
                [("proof", ccp.make_proof(key, "event-ack", *stale_values))]), source)
        state.retained_keys.return_value = ccp.RetainedKeys(bytes(reversed(key)), None)
        with self.assertRaises(ValueError):
            responder._handle_datagram(ack, source)
        self.assertEqual(self.store.snapshot(self.device, association)[0], first["request_id"])
        state.retained_keys.return_value = ccp.RetainedKeys(key, None)
        responder._handle_datagram(ack, source)
        self.assertEqual(self.store.snapshot(self.device, association)[0], second["request_id"])

    # self: Pure interaction owner with synthetic clocks; no hook, protected state or socket is used.
    def setUp(self) -> None:
        self.now = 100.0
        self.store = interactions.InteractionStore(lambda: self.now)
        self.device = "abcdef012345"
        self.payload = interactions.EventPayload(interactions.EventKind.QUESTION, "SIMULATED fixture",
            "Choose cache", "Which cache should I use?", (
                interactions.Choice("memory", "Memory", "Keep the cache in memory.", interactions.Tone.POSITIVE),
                interactions.Choice("redis", "Redis", "Use the configured Redis cache.", interactions.Tone.INFO)))

    # self: Shared production-encoded vectors also consumed by the portable firmware decoder.
    # Raises AssertionError if host admission differs from the shared wire contract.
    def test_shared_payload_vectors_and_original_pairing_bound(self) -> None:
        self.assertEqual({kind.name: kind.value for kind in interactions.EventKind}, {
            "NOTICE": 1, "QUESTION": 2, "APPROVAL_ON_PC": 3, "PR_PENDING": 4,
            "CHECKS_RUNNING": 5, "CHECKS_FAILED": 6, "CHECKS_PASSED": 7, "REPLY_READY": 8})
        for name, encoded, valid in event_vectors():
            with self.subTest(vector=name):
                if valid:
                    payload = interactions.decode_payload(encoded)
                    self.assertEqual(interactions.encode_payload(payload), encoded)
                    event = ccp.encode_datagram("EVENT", [("device", self.device), ("pc", "a" * 32),
                        ("nonce", "b" * 32), ("id", "c" * 32), ("state", "pending"), ("ttl", "180"),
                        ("data", encoded), ("proof", "d" * 64)])
                    self.assertLessEqual(len(event), 4096)
                    self.assertEqual(ccp.parse_datagram(event)[0], "EVENT")
                else:
                    with self.assertRaises(ValueError):
                        interactions.decode_payload(encoded)
        with self.assertRaises(ValueError):
            ccp.encode_datagram("PAIR", [("data", "0" * 510)])
        with self.assertRaises(ValueError):
            ccp.parse_datagram(b"CCP1|PAIR|data=" + b"0" * 510)

    # self: Public notification arguments, which cannot claim an unobserved native lifecycle edge.
    # Raises AssertionError if an ordinary tool caller can manufacture the typed background completion event.
    def test_reply_ready_kind_is_reserved_for_genuine_native_lifecycle(self) -> None:
        with self.assertRaisesRegex(ValueError, "Notification kind must be"):
            interactions.payload_from_arguments({"kind": "reply_ready", "title": "Chat waiting",
                "body": "An unobserved completion claim."}, question=False)

    # self: One real semantic choice represented with synthetic identities and a fixed deadline.
    # Raises AssertionError if a UDP receipt is mistaken for recipient-confirmed delivery.
    def test_reply_is_idempotent_and_delivery_requires_recipient_ack(self) -> None:
        created = self.store.enqueue(self.device, self.payload, "SIMULATED")
        identity, capability = created["request_id"], created["capability"]
        self.assertEqual(self.store.answer(self.device, identity, "redis"), "received")
        self.assertEqual(self.store.answer(self.device, identity, "redis"), "received")
        self.assertEqual(self.store.answer(self.device, identity, "memory"), "conflict")
        reply = self.store.poll(identity, capability)
        self.assertEqual(reply["state"], "received")
        self.assertFalse(reply["recipient_acknowledged"])
        self.assertEqual(self.store.snapshot(self.device)[1], "received")
        with self.assertRaises(ValueError):
            self.store.poll(identity, "0" * 64)
        with self.assertRaises(ValueError):
            self.store.poll(identity, capability, acknowledge_answer_id="0" * 32)
        acknowledged = self.store.poll(identity, capability, acknowledge_answer_id=reply["answer_id"])
        self.assertEqual(acknowledged["state"], "delivered")
        self.assertTrue(acknowledged["recipient_acknowledged"])
        self.assertEqual(self.store.answer(self.device, identity, "redis"), "delivered")
        self.assertEqual(self.store.snapshot(self.device)[1], "delivered")
        self.assertEqual(self.store.poll(identity, capability, acknowledge_answer_id=reply["answer_id"])["state"], "delivered")
        with self.assertRaises(ValueError):
            self.store.cancel(identity, capability)

    # self: Received-but-unacknowledged and explicitly cancelled questions.
    # Raises AssertionError if expiry, wrong-device input or cancellation manufactures a decision.
    def test_expiry_cancel_and_wrong_device_never_select_an_option(self) -> None:
        first = self.store.enqueue(self.device, self.payload, "LAN", 15)
        self.assertEqual(self.store.answer("012345abcdef", first["request_id"], "memory"), "unknown")
        self.assertEqual(self.store.answer(self.device, first["request_id"], "redis"), "received")
        reply = self.store.poll(first["request_id"], first["capability"])
        self.now = 115.0
        expired = self.store.poll(first["request_id"], first["capability"])
        self.assertEqual(expired["state"], "expired")
        self.assertNotIn("answer", expired)
        with self.assertRaises(ValueError):
            self.store.poll(first["request_id"], first["capability"], acknowledge_answer_id=reply["answer_id"])
        second = self.store.enqueue(self.device, self.payload, "LAN")
        self.store.cancel(second["request_id"], second["capability"])
        self.assertEqual(self.store.answer(self.device, second["request_id"], "redis"), "cancelled")
        self.assertNotIn("answer", self.store.poll(second["request_id"], second["capability"]))

    # self: Question ownership alongside a bounded notification queue and background activity.
    # Raises AssertionError if another request displaces the pending question or restores stale ownership.
    def test_notices_do_not_replace_pending_questions_and_restart_loses_no_choice(self) -> None:
        created = self.store.enqueue(self.device, self.payload, "LAN")
        notice = interactions.EventPayload(interactions.EventKind.NOTICE, "", "Notice", "A real notification.")
        self.store.enqueue(self.device, notice, "LAN")
        self.assertEqual(self.store.snapshot(self.device)[0], created["request_id"])
        queued = self.store.enqueue(self.device, self.payload, "LAN")
        self.assertEqual(self.store.snapshot(self.device)[0], created["request_id"])
        self.assertEqual(self.store.poll(queued["request_id"], queued["capability"])["state"], "pending")
        self.now += 60
        self.assertEqual(self.store.snapshot(self.device)[1:3], ("pending", "120"))
        restarted = interactions.InteractionStore(lambda: self.now)
        self.assertEqual(restarted.answer(self.device, created["request_id"], "redis"), "unknown")
        self.assertEqual(restarted.snapshot(self.device)[1], "none")

    # self: Independent informational snapshots retained beyond their initial display windows.
    # Raises AssertionError if a newer event or TTL silently deletes an unread notification.
    def test_new_notification_preserves_unread_history_beyond_display_ttl(self) -> None:
        old = interactions.EventPayload(interactions.EventKind.CHECKS_FAILED, "", "Checks failed", "Old current result.", failures=("compile",))
        association = "a" * 64
        first = self.store.enqueue(self.device, old, "LAN", 180, association_id=association)
        current = interactions.EventPayload(interactions.EventKind.CHECKS_PASSED, "", "Checks passed", "New current result.",
                                            progress_valid=True, passed=1, total=1)
        second = self.store.enqueue(self.device, current, "LAN", 15, association_id=association)
        self.assertEqual(self.store.snapshot(self.device, association)[0], interactions.ZERO_TICKET)
        self.assertEqual(self.store.poll(first["request_id"], first["capability"])["state"], "pending")
        self.now = 116.0
        for item in (first, second):
            self.assertEqual(self.store.snapshot(self.device, association, selection_request_id=item["request_id"])[0],
                             item["request_id"])
            self.store.acknowledge_notice(self.device, item["request_id"], association)
            self.assertEqual(self.store.snapshot(self.device, association)[0], interactions.ZERO_TICKET)
        question = self.store.enqueue(self.device, self.payload, "LAN", association_id=association)
        self.assertEqual(self.store.snapshot(self.device, association)[0], question["request_id"])

    # self: Synthetic informational metadata beside an unanswered question and its exact source identity.
    # Raises AssertionError if selecting a notice answers/discards the question or replaces its origin with context.
    def test_notifications_include_event_label_origin_and_explicit_notice_selection(self) -> None:
        association = "a" * 64
        question = self.store.enqueue(self.device, replace(self.payload, origin_title="Question origin"), "LAN",
                                      association_id=association)
        self.store.snapshot(self.device, association)
        payload = interactions.EventPayload(interactions.EventKind.NOTICE, "Project label", "Files updated",
            "Review changes in Codex.", origin_title="Long originating chat " + "T" * 120, status="Voice unavailable")
        notice = self.store.enqueue(self.device, payload, "LAN", 15, association_id=association)
        self.now = 116.0
        reader = interactions.PayloadReader(self.store.inbox_page(self.device, association, 0, "0" * 32))
        self.assertEqual((reader.byte(), reader.byte(), reader.byte()), (2, 0, 2))
        self.assertEqual(reader.byte(), int(interactions.EventKind.QUESTION))
        self.assertEqual(reader.take(16).hex(), question["request_id"])
        self.assertEqual((reader.text(24), reader.text(63), reader.text(63)),
                         (self.payload.title, "Question origin", self.payload.body))
        self.assertEqual(reader.byte(), int(interactions.EventKind.NOTICE))
        self.assertEqual(reader.take(16).hex(), notice["request_id"])
        self.assertEqual((reader.text(24), reader.text(63), reader.text(63, True)),
                         ("Files updated", payload.origin_title[:60] + "...", ""))
        self.assertEqual(reader.offset, len(reader.data))
        selected = self.store.snapshot(self.device, association, question["request_id"], "pending", notice["request_id"])
        self.assertEqual(selected[:3], (notice["request_id"], "pending", "180"))
        self.assertEqual(interactions.decode_payload(selected[3]).origin_title, payload.origin_title)
        self.assertEqual(self.store.poll(question["request_id"], question["capability"])["state"], "pending")
        self.assertNotIn("answer", self.store.poll(question["request_id"], question["capability"]))

    # self: Separate authenticated checkpoints represented in memory, plus an original question and native reply.
    # Raises AssertionError if restart loses unread metadata/origin, revives a question deadline or restores speech.
    def test_unread_notification_checkpoint_preserves_origin_without_restoring_speech(self) -> None:
        questions, notifications = Mock(), Mock()
        questions.load.return_value = notifications.load.return_value = None
        association = "a" * 64
        owner = interactions.InteractionStore(lambda: self.now, storage=questions, notification_storage=notifications,
                                              owner_id="b" * 32)
        question = owner.enqueue(self.device, self.payload, "LAN", association_id=association)
        owner.associate_question(question["request_id"], "source-chat", "source-turn")
        owner.set_question_origin(question["request_id"], "Known question origin")
        payload = interactions.EventPayload(interactions.EventKind.REPLY_READY, "Project", "Chat waiting",
            "Open Codex to read the reply", origin_title="Full origin " + "T" * 150)
        notice = owner.enqueue(self.device, payload, "LAN", association_id=association,
                               native_session="source-chat", reply_speech="Private final reply",
                               reply_preview=interactions.ReplyPreview("Private prompt excerpt", "Private answer excerpt"))
        questions.load.return_value = json.loads(json.dumps(questions.save.call_args.args[0]))
        notifications.load.return_value = json.loads(json.dumps(notifications.save.call_args.args[0]))
        for text in ("Private final reply", "Private prompt excerpt", "Private answer excerpt"):
            self.assertNotIn(text, json.dumps(notifications.load.return_value))
            self.assertNotIn(text, json.dumps(questions.load.return_value))
        self.now = 10000.0
        restored = interactions.InteractionStore(lambda: self.now, storage=questions, notification_storage=notifications,
                                                 owner_id="b" * 32)
        self.assertIsNone(restored._tickets[notice["request_id"]].reply_preview)
        self.assertEqual(restored._tickets[notice["request_id"]].payload.origin_title, payload.origin_title)
        self.assertEqual(restored._tickets[question["request_id"]].payload.origin_title, "Known question origin")
        self.assertEqual(restored._tickets[question["request_id"]].state, "unavailable")
        self.assertEqual(restored.snapshot(self.device, association)[0], interactions.ZERO_TICKET)
        self.assertEqual(restored.snapshot(self.device, association, selection_request_id=notice["request_id"])[0],
                         notice["request_id"])
        self.assertIsNone(restored.reply_speech(self.device, association, notice["request_id"]))
        restored.acknowledge_notice(self.device, notice["request_id"], association)
        self.assertEqual(notifications.save.call_args.args[0]["notifications"], [])

    # self: Volatile native reply with an unread notice retained beyond its speech-delivery deadline.
    # Raises AssertionError if metadata expires with speech or private speech remains available indefinitely.
    def test_reply_speech_expires_independently_of_unread_metadata(self) -> None:
        association = "a" * 64
        payload = interactions.EventPayload(interactions.EventKind.REPLY_READY, "", "Chat waiting", "Read the reply",
                                              origin_title="Original chat")
        preview = interactions.ReplyPreview("Private question", "Private answer")
        notice = self.store.enqueue(self.device, payload, "LAN", association_id=association,
                                    native_session="source-chat", reply_speech="Private final reply", reply_preview=preview)
        self.store.snapshot(self.device, association, selection_request_id=notice["request_id"])
        self.assertIsNotNone(self.store.reply_speech(self.device, association, notice["request_id"]))
        self.assertEqual(self.store.reply_preview(self.device, association, notice["request_id"]), preview)
        self.now += 3600.0
        self.assertIsNone(self.store.reply_preview(self.device, association, notice["request_id"]))
        self.assertIsNone(self.store.reply_speech(self.device, association, notice["request_id"]))
        self.assertEqual(self.store.poll(notice["request_id"], notice["capability"])["state"], "pending")
        self.assertEqual(self.store._tickets[notice["request_id"]].payload.origin_title, "Original chat")

    # self: One active association replaced before a reply reaches the host.
    # Raises AssertionError if a new key can answer an old ticket, even before its first snapshot publication.
    def test_pairing_replacement_retires_old_ticket_before_answer_or_snapshot(self) -> None:
        first = self.store.enqueue(self.device, self.payload, "LAN", association_id="a" * 64)
        self.assertEqual(self.store.answer(self.device, first["request_id"], "memory", "b" * 64), "unknown")
        self.assertEqual(self.store.poll(first["request_id"], first["capability"])["state"], "cancelled")
        second = self.store.enqueue(self.device, self.payload, "LAN", association_id="a" * 64)
        self.assertEqual(self.store.snapshot(self.device, "b" * 64)[1], "none")
        self.assertEqual(self.store.poll(second["request_id"], second["capability"])["state"], "cancelled")

    # self: Last fraction of an otherwise live lifetime.
    # Raises AssertionError if Pending/Received is published with an invalid zero-second TTL.
    def test_last_fraction_of_lifetime_is_ceil_bounded_then_expires(self) -> None:
        created = self.store.enqueue(self.device, self.payload, "LAN", 15)
        self.now = 114.75
        self.assertEqual(self.store.snapshot(self.device)[1:3], ("pending", "1"))
        self.store.answer(self.device, created["request_id"], "memory")
        self.assertEqual(self.store.snapshot(self.device)[1:3], ("received", "1"))
        self.now = 115.0
        self.assertEqual(self.store.snapshot(self.device)[1:3], ("expired", "0"))

    # self: Explicit read-only PR metadata tied to one exact head.
    # Raises AssertionError if partial/stale lists produce progress or imply successful checks.
    def test_pr_metadata_requires_current_complete_head_and_whole_failure_names(self) -> None:
        metadata = {"head": "a" * 40, "checks_head": "a" * 40, "complete": False,
                    "current": True, "checks": [{"name": "compile", "state": "passed"}]}
        self.assertEqual(interactions.check_metadata(interactions.EventKind.CHECKS_RUNNING, metadata), ((), False, 0, 0))
        with self.assertRaises(ValueError):
            interactions.check_metadata(interactions.EventKind.CHECKS_PASSED, metadata)
        metadata["complete"] = True
        self.assertEqual(interactions.check_metadata(interactions.EventKind.CHECKS_PASSED, metadata), ((), True, 1, 1))
        metadata["checks_head"] = "b" * 40
        with self.assertRaises(ValueError):
            interactions.check_metadata(interactions.EventKind.CHECKS_PASSED, metadata)
        metadata["checks_head"] = metadata["head"]
        metadata["checks"] = [{"name": "F" * 49, "state": "failed"}]
        with self.assertRaisesRegex(ValueError, "48"):
            interactions.check_metadata(interactions.EventKind.CHECKS_FAILED, metadata)
        metadata["checks"] = [{"name": f"failure-{index}", "state": "failed"} for index in range(7)]
        with self.assertRaisesRegex(ValueError, "six"):
            interactions.check_metadata(interactions.EventKind.CHECKS_FAILED, metadata)

    # self: Full authenticated extension exchange through the production responder without a real socket.
    # Raises AssertionError if capability stripping, proof alteration or source mismatch is admitted.
    def test_event_extension_authenticates_request_reply_and_recipient_delivery(self) -> None:
        created = self.store.enqueue(self.device, self.payload, "LAN")
        state = Mock(pc_id="a" * 32)
        key = bytes(range(32))
        state.retained_keys.return_value = ccp.RetainedKeys(key, None)
        listener = Mock()
        responder = ccp.CompanionResponder(state, listener, activity.ActivityStore(), self.store)
        values = [self.device, state.pc_id, "b" * 32]
        find = ccp.encode_datagram("FIND", list(zip(("device", "pc", "nonce"), values)) +
            [("activity", "5"), ("events", "3"), ("current", "0" * 32), ("state", "none"), ("event_select", "0" * 32), ("proof", ccp.make_proof(key, "find-events-activity-v6", *values, "0" * 32, "none", "0" * 32))])
        source = ("192.0.2.10", ccp.DEVICE_PORT)
        responder._handle_datagram(find, source)
        acknowledge_ready(responder, key, source)
        kind, event = ccp.parse_datagram(listener.sendto.call_args.args[0])
        self.assertEqual(kind, "EVENT")
        self.assertEqual(event["id"], created["request_id"])
        projected = interactions.decode_payload(event["data"])
        self.assertEqual(replace(projected, pending_question_count=0, pending_questions=()), self.payload)
        self.assertEqual(projected.pending_question_count, 1)
        reply_values = values + [created["request_id"], "memory"]
        reply = ccp.encode_datagram("REPLY", list(zip(("device", "pc", "nonce", "id", "choice"), reply_values)) +
                                   [("proof", ccp.make_proof(key, "reply", *reply_values))])
        with self.assertRaises(ValueError):
            responder._handle_datagram(reply, (source[0], source[1] + 1))
        responder._handle_datagram(reply, source)
        self.assertEqual(ccp.parse_datagram(listener.sendto.call_args.args[0])[1]["status"], "received")
        result = self.store.poll(created["request_id"], created["capability"])
        self.store.poll(created["request_id"], created["capability"], acknowledge_answer_id=result["answer_id"])
        responder._handle_datagram(reply, source)
        self.assertEqual(ccp.parse_datagram(listener.sendto.call_args.args[0])[1]["status"], "delivered")
        stripped = ccp.encode_datagram("FIND", list(zip(("device", "pc", "nonce"), values)) +
            [("activity", "5"), ("proof", ccp.make_proof(key, "find-events-activity-v6", *values, "0" * 32, "none", "0" * 32))])
        with self.assertRaises(ValueError):
            responder._handle_datagram(stripped, source)

    # self: Long-poll dispatch using the real request store while the unrelated pairing lock is occupied.
    # Raises AssertionError if recipient polling acquires the global tool lock or leaks response ownership.
    def test_interaction_poll_does_not_hold_pairing_tool_lock(self) -> None:
        created = self.store.enqueue(self.device, self.payload, "LAN")
        server = Mock()
        server.service.interactions = self.store
        server.tool_lock = Mock()
        server.tool_lock.__enter__ = Mock(side_effect=AssertionError("global lock must remain available"))
        result = runtime.dispatch(server, "mcp", {"jsonrpc": "2.0", "id": 1, "method": "tools/call", "params": {
            "name": "ccp_poll_request", "arguments": {"request_id": created["request_id"], "capability": created["capability"]}}})
        self.assertEqual(result["result"]["structuredContent"]["state"], "pending")
        server.tool_lock.__enter__.assert_not_called()

    # self: Native hook fixture, with all private command arguments deliberately excluded.
    # Raises AssertionError if a native permission is answered or an approval tool is exposed.
    def test_native_permission_hook_never_returns_an_approval(self) -> None:
        original = {"hook_event_name": "PermissionRequest", "session_id": "chat-fixture",
                    "turn_id": "turn-fixture", "cwd": "E:/SIMULATED", "tool_name": "Bash",
                    "tool_input": {"command": "SYNTHETIC PRIVATE COMMAND"}}
        stream = io.StringIO()
        with patch.object(runtime.sys, "stdin", Mock(buffer=io.BytesIO(json.dumps(original).encode()))):
            with patch.object(runtime, "control_secret", return_value="fixture"), patch.object(runtime, "exchange") as exchange:
                with contextlib.redirect_stdout(stream):
                    runtime.run_hook()
        self.assertEqual(json.loads(stream.getvalue()), {})
        self.assertNotIn("tool_input", exchange.call_args.args[1])
        self.assertFalse(any("approve" in tool["name"] or "permission" in tool["name"] for tool in ccp.tool_catalog()))


class DebugScreenContractTests(unittest.TestCase):
    # self: Pure authenticated Debug fixture with no socket/files/device/UI side effects.
    def setUp(self):
        self.device = "abcdef012345"
        self.key = bytes(range(32))
        self.state = Mock(pc_id="a" * 32)
        self.state.retained_keys.return_value = ccp.RetainedKeys(self.key, None)
        self.listener = Mock()
        self.responder = ccp.CompanionResponder(self.state, self.listener, activity.ActivityStore())
        self.source = ("127.0.0.1", ccp.DEVICE_PORT)
        self.peer = ccp.EventPeer("b" * 32, self.key, self.source, ccp.time.monotonic())
        self.responder._event_peers[self.device] = self.peer

    # self: Fixture with a genuine active event lease but no automatic Debug capability.
    # proof: Optional exact proof substitution for a forged capability case.
    # Returns a real bounded signed capability envelope.
    def capability(self, proof=None):
        values = [self.device, self.state.pc_id, self.peer.nonce, "1"]
        return ccp.encode_datagram("DEBUGCAP", list(zip(("device", "pc", "nonce", "debug"), values))
            + [("proof", proof or ccp.make_proof(self.key, "debug-cap", *values))])

    # self: Synthetic UDP transport which authenticates the UI worker's actual signed result.
    # packet: Real DEBUG packet emitted by the production responder.
    # destination: Exact authenticated endpoint selected by the responder.
    def reject_view(self, packet, destination):
        kind, fields = ccp.parse_datagram(packet)
        self.assertEqual(kind, "DEBUG")
        self.assertEqual(destination, self.source)
        names = ("device", "pc", "nonce", "id", "mode", "scroll", "status", "error", "count")
        values = [fields[name] for name in names[:6]] + ["rejected", "-1", "34"]
        ack = ccp.encode_datagram("DEBUGACK", list(zip(names, values))
            + [("proof", ccp.make_proof(self.key, "debug-ack", *values))])
        self.responder._handle_datagram(ack, self.source)

    # self: Debug capability/authentication boundary without a live connection.
    # Raises AssertionError if forged, missing or wrong-source capabilities authorize a command.
    def test_debug_capability_requires_active_key_and_exact_endpoint(self):
        with self.assertRaisesRegex(ValueError, "No recent authenticated diagnostic-screen"):
            self.responder.debug_screen(self.device, "character", 0, True)
        with self.assertRaisesRegex(ValueError, "authentication failed"):
            self.responder._handle_datagram(self.capability("0" * 64), self.source)
        with self.assertRaisesRegex(ValueError, "authentication failed"):
            self.responder._handle_datagram(self.capability(), (self.source[0], self.source[1] + 1))
        self.listener.sendto.assert_not_called()

    # self: Production Debug round trip with a native worker rejecting ESP_FAIL.
    # Raises AssertionError if a signed failure is coerced to success/u32, or same-nonce replay reauthorizes a command.
    def test_debug_ack_preserves_signed_error_and_never_claims_pixels(self):
        self.responder._handle_datagram(self.capability(), self.source)
        with self.assertRaisesRegex(ValueError, "explicit include_simulator"):
            self.responder.debug_screen(self.device, "character", 0, False)
        self.listener.sendto.side_effect = self.reject_view
        result = self.responder.debug_screen(self.device, "character", 0, True)
        self.assertEqual(result["status"], "rejected")
        self.assertEqual(result["error"], -1)
        self.assertEqual(result["channel_count"], 34)
        self.assertFalse(result["pixels_verified"])
        self.assertEqual(result["source"], "SIMULATED")
        self.responder._handle_datagram(self.capability(), self.source)
        with self.assertRaisesRegex(ValueError, "No recent authenticated diagnostic-screen"):
            self.responder.debug_screen(self.device, "normal", 0, True)
        self.listener.sendto.assert_called_once()

    # self: Malformed MCP inputs which must remain structured invalid-command errors.
    # Raises AssertionError if removed modes, untyped inputs or reserved offsets authorize a command.
    def test_debug_rejects_untyped_commands_before_network_use(self):
        for mode in ([], {}, None, "face_channels"):
            with self.assertRaises(ValueError):
                self.responder.debug_screen(self.device, mode, 0, True)
        for mode, scroll in (("normal", 1), ("character", True), ("character", 256)):
            with self.assertRaises(ValueError):
                self.responder.debug_screen(self.device, mode, scroll, True)
        self.listener.sendto.assert_not_called()


class AccountTokenSamplerTests(unittest.TestCase):
    # self: In-memory counter fixture; no worker, App Server process or network is started.
    def setUp(self) -> None:
        self.reader = account_limits.AccountUsageReader()
        self.slot = 20_000 * account_limits.QUARTERS_PER_DAY + 20

    # self: One synthetic account observation source.
    # offset: Slot distance from the fixture's first quarter.
    # lifetime: Optional observed account cumulative total.
    # daily: Optional observed current UTC day's total.
    def observe(self, offset: int, lifetime: int | None, daily: int | None = None):
        with self.reader._lock:
            return self.reader._observe_quarter(account_limits.AccountTokenSample(self.slot + offset, daily, lifetime))

    # self: A public usage response with lifetime tokens and no daily buckets.
    # Raises AssertionError if summary extraction cannot start the sampler without today's total.
    def test_documented_lifetime_counter_is_read_without_today(self) -> None:
        client = object.__new__(account_limits.AccountLimitClient)
        client.stop_event = threading.Event()
        client.read_account = Mock(return_value={"type": "chatgpt", "planType": "pro"})
        client.read_optional = Mock(side_effect=[None, {"summary": {"lifetimeTokens": 123456}}, None])
        verify_account = Mock()
        with patch.object(account_limits.time, "time_ns", return_value=self.slot * 900 * 1_000_000_000):
            observation, sample = client.read_observation(verify_account)
        self.assertIsNotNone(observation.details)
        self.assertEqual((sample.total, sample.daily_total, sample.source),
                         (123456, None, account_limits.TokenCounterSource.LIFETIME))
        self.assertEqual(verify_account.call_count, 3)

    # self: Adjacent observations whose unrelated daily counters must not affect the result.
    # Raises AssertionError if a repeated slot rewrites history or daily/context totals are combined.
    def test_lifetime_precedes_daily_and_published_intervals_are_immutable(self) -> None:
        baseline = self.observe(0, 1000, 100)
        self.assertIsNone(baseline.tokens)
        self.assertEqual(self.observe(0, 1050, 999), baseline)
        point = self.observe(1, 1100, 101)
        self.assertEqual((point.quarter, point.tokens, point.series), (self.slot, 100, baseline.series))
        self.assertEqual(self.observe(1, 1120, 999), point)
        self.assertEqual(self.observe(2, 1120, 999).tokens, 20)

    # self: An account cumulative counter observed on both sides of UTC midnight.
    # Raises AssertionError if the missing or reset daily bucket interrupts the lifetime series.
    def test_lifetime_survives_utc_midnight_and_observed_zero_is_valid(self) -> None:
        self.slot = 20_001 * account_limits.QUARTERS_PER_DAY - 1
        baseline = self.observe(0, 1000, 100)
        self.assertEqual(self.observe(1, 1250).tokens, 250)
        zero = self.observe(2, 1250, 0)
        self.assertEqual((zero.tokens, zero.series), (0, baseline.series))

    # self: A source without either counter, followed by its first genuine baseline.
    # Raises AssertionError if missing data fabricates zero or startup history.
    def test_missing_counters_do_not_create_a_series_or_backfill(self) -> None:
        self.assertIsNone(self.observe(0, None))
        self.assertIsNone(self.observe(3, None))
        self.assertIsNone(self.observe(3, 700).tokens)
        self.assertEqual(self.observe(4, 750).tokens, 50)

    # self: Established observations interrupted by missing data, skipped slots and lost native lease.
    # Raises AssertionError if unobserved token changes are assigned to one valid interval.
    def test_gaps_and_invalidated_lease_require_a_new_baseline(self) -> None:
        self.observe(0, 1000)
        self.observe(0, None)
        self.observe(0, 1100)
        self.assertIsNone(self.observe(1, 1200).tokens)
        self.assertEqual(self.observe(2, 1300).tokens, 100)
        self.assertIsNone(self.observe(4, 5000).tokens)
        self.assertEqual(self.observe(5, 5100).tokens, 100)
        self.reader.invalidate()
        self.assertIsNone(self.observe(6, 8000).tokens)
        self.assertEqual(self.observe(7, 8050).tokens, 50)

    # self: Account counter corrections and fallback source changes.
    # Raises AssertionError if different baselines share a series or corrections invent a negative delta.
    def test_counter_decrease_and_source_changes_retire_the_old_series(self) -> None:
        first = self.observe(0, 1000)
        lower = self.observe(1, 900)
        self.assertNotEqual(first.series, lower.series)
        self.assertIsNone(lower.tokens)
        daily = self.observe(2, None, 50)
        self.assertNotEqual(lower.series, daily.series)
        self.assertIsNone(daily.tokens)
        self.assertEqual(self.observe(3, None, 75).tokens, 25)
        lifetime = self.observe(4, 1200, 100)
        self.assertNotEqual(daily.series, lifetime.series)
        self.assertIsNone(lifetime.tokens)

    # self: Daily-only fallback crossing midnight with genuine counters on each date.
    # Raises AssertionError if a daily reset becomes usage or prevents the next valid interval.
    def test_daily_fallback_never_spans_utc_dates(self) -> None:
        self.slot = 20_001 * account_limits.QUARTERS_PER_DAY - 1
        baseline = self.observe(0, None, 1000)
        midnight = self.observe(1, None, 20)
        self.assertEqual(midnight.series, baseline.series)
        self.assertIsNone(midnight.tokens)
        self.assertEqual(self.observe(2, None, 50).tokens, 30)

    # self: One reader observing a change between two synthetic account identities.
    # Raises AssertionError if the next account inherits the previous account's token history.
    def test_account_change_retires_history(self) -> None:
        cancel = threading.Event()
        self.reader._observe_account({"id": "account-a"}, cancel)
        old = self.observe(0, 1000)
        self.reader._observe_account({"id": "account-b"}, cancel)
        fresh = self.observe(1, 99999)
        self.assertNotEqual(old.series, fresh.series)
        self.assertIsNone(fresh.tokens)

    # self: Untrusted public counter fields, including bools and oversized integers.
    # Raises AssertionError if invalid lifetime fields are admitted as token observations.
    def test_invalid_lifetime_values_remain_unavailable(self) -> None:
        for value in (True, -1, 1.25, "100", account_limits.MAX_UINT64 + 1):
            with self.subTest(value=value):
                sample = account_limits.read_account_token_sample({}, self.slot * 900, value)
                self.assertIsNone(sample.total)


# Isolated public-document fixture. Values are reference data, not a real account or chat bill.
PRICING_HTML = """<table><tr><th>Credits per 1M tokens</th><th>Input Tokens</th>
<th>Cached input tokens</th><th>Output Tokens</th></tr>
<tr><td>GPT-6 Luna</td><td>2.5 credits</td><td>0.25 credits</td><td>12.5 credits</td></tr>
<tr><td>GPT-6 Sol</td><td>50 credits</td><td>5 credits</td><td>250 credits</td></tr>
<tr><td>GPT-6 Astra</td><td>250 credits</td><td>25 credits</td><td>1,250 credits</td></tr>
<tr><td colspan="4">These are Standard credit rates.</td></tr></table>"""


# Current-page structure, with deliberately synthetic rates and an unrelated API table.
TOKEN_RATE_SECTION = """<h2 id="token-rates"><span>Token rates</span></h2>
<p>The rates below are for <strong>Standard</strong> speed, quoted in credits per million input
tokens, cached input tokens, and output tokens. <a href="#help">Learn more</a>.</p>
<p>API-key usage follows API pricing.</p>"""
TOKEN_RATE_TABLE = """<div><table><thead><tr><th>Credits per 1M tokens</th><th><p>Input Tokens</p></th>
<th>Cached input tokens</th><th>Output Tokens</th></tr></thead><tbody>
<tr><td>GPT-6.2 Astra</td><td>123 credits</td><td>4 credits</td><td>789 credits</td></tr>
<tr><td>GPT-6.2 Sol</td><td>30 credits</td><td>2 credits</td><td>150 credits</td></tr>
</tbody></table></div>"""
API_RATE_TABLE = "<table><tr><th>USD per 1M tokens</th><th>Input</th><th>Output</th></tr></table>"


class PricingContractTests(unittest.TestCase):
    # self: Portable pricing fixture; all files are under artifacts and all downloads are injected.
    # Raises original filesystem errors before running any contract assertion.
    def setUp(self) -> None:
        directory = ROOT / "artifacts/checks/cody-ccp"
        directory.mkdir(parents=True, exist_ok=True)
        temporary = tempfile.TemporaryDirectory(dir=directory)
        self.addCleanup(temporary.cleanup)
        self.path = Path(temporary.name) / "pricing/codex-standard.json"
        self.now = time.mktime((2026, 10, 11, 12, 0, 0, 0, 0, -1))
        self.fetch = Mock(return_value=pricing.parse_catalog(PRICING_HTML))

    # self: Synthetic local calendar and bounded cache-file owner.
    # fetch: Optional injected failure/source for this particular broker start.
    # Returns a started background owner and waits only for its bounded fixture worker.
    # Raises original cache errors; no HTTP, socket, DPAPI, Codex or device is used.
    def start_cache(self, fetch=None):
        owner = pricing.PriceCache(self.path, self.fetch if fetch is None else fetch, lambda: self.now)
        self.addCleanup(owner.close)
        owner.start_daily_refresh()
        owner.close()
        return owner

    # self: Current public-table fixture plus each malformed/ambiguous source variant.
    # Raises AssertionError if a different price basis or guessed alias is silently accepted.
    def test_only_qualified_unambiguous_standard_table_is_accepted(self):
        rates = pricing.parse_catalog(PRICING_HTML)
        self.assertEqual(set(rates), {"gpt-6-luna", "gpt-6-sol", "gpt-6-astra"})
        self.assertEqual(str(rates["gpt-6-astra"][2]), "1250")
        for document in (PRICING_HTML.replace("Standard credit rates", "Batch credit rates"),
                         PRICING_HTML + PRICING_HTML,
                         PRICING_HTML.replace("GPT-6 Luna", "GPT-6 Sol"),
                         PRICING_HTML.replace("50 credits", "$50"),
                         PRICING_HTML.replace("1,250 credits", "12,50 credits"),
                         PRICING_HTML.replace("0.25 credits", "3 credits"),
                         PRICING_HTML.replace("</table>", "")):
            with self.subTest(document=document[-80:]):
                with self.assertRaises(ValueError):
                    pricing.parse_catalog(document)

    # self: Current public HTML structure with a link, markup and two exact synthetic model rows.
    # Raises AssertionError if the parser confuses units, aliases model names or loses a rate.
    def test_token_rates_section_matches_exact_6_2_models(self):
        rates = pricing.parse_catalog(API_RATE_TABLE + TOKEN_RATE_SECTION + TOKEN_RATE_TABLE)
        self.assertEqual(set(rates), {"gpt-6.2-astra", "gpt-6.2-sol"})
        self.assertEqual(tuple(map(str, rates["gpt-6.2-astra"])), ("123", "4", "789"))
        owner = self.start_cache(Mock(return_value=rates))
        self.assertEqual(owner.projection("gpt-6.2-astra").band, pricing.CostBand.EXPENSIVE)
        self.assertEqual(owner.projection("gpt-6.2-sol").band, pricing.CostBand.BALANCED)
        for name in ("gpt-6-astra", "gpt-6.2-astra-latest"):
            self.assertEqual(owner.projection(name), pricing.PriceProjection())

    # self: Misplaced, contradictory, non-Standard, currency and duplicate table declarations.
    # Raises AssertionError if unrelated prose or tables can supply the credit rate's basis.
    def test_token_rates_rejects_ambiguous_or_unrelated_qualifications(self):
        for prefix, tables in (
            (TOKEN_RATE_SECTION.replace('id="token-rates"', 'id="api-prices"'), TOKEN_RATE_TABLE),
            (TOKEN_RATE_SECTION + "<h3>Fast rates</h3>", TOKEN_RATE_TABLE),
            (TOKEN_RATE_SECTION + API_RATE_TABLE, TOKEN_RATE_TABLE),
            (TOKEN_RATE_SECTION.replace("Standard", "Fast"), TOKEN_RATE_TABLE),
            (TOKEN_RATE_SECTION.replace("credits per million", "USD per million"), TOKEN_RATE_TABLE),
            (TOKEN_RATE_SECTION + "<p>The rates below are for Fast speed.</p>", TOKEN_RATE_TABLE),
            (TOKEN_RATE_SECTION, TOKEN_RATE_TABLE + TOKEN_RATE_TABLE),
            (TOKEN_RATE_SECTION, TOKEN_RATE_TABLE.replace("123 credits", "$123")),
        ):
            with self.subTest(prefix=prefix, tables=tables), self.assertRaises(ValueError):
                pricing.parse_catalog(prefix + tables)

    # self: Documented input/output thresholds, including equality and a single exceeded dimension.
    # Raises AssertionError if a high input/output reference is mislabeled by the other dimension.
    def test_policy_uses_both_uncached_input_and_output_rates(self):
        for input_rate, output_rate, expected in (
            ("10", "50", pricing.CostBand.ECONOMY), ("10.1", "50", pricing.CostBand.BALANCED),
            ("10", "50.1", pricing.CostBand.BALANCED), ("100", "500", pricing.CostBand.BALANCED),
            ("100.1", "50", pricing.CostBand.EXPENSIVE), ("50", "500.1", pricing.CostBand.EXPENSIVE)):
            self.assertEqual(pricing.classify(pricing.rate(input_rate), pricing.rate(output_rate)), expected)

    # self: Cold start, additional MCP startup and new broker in the same local day.
    # Raises AssertionError if first-start caching repeats a download or loses original source age.
    def test_daily_cache_survives_broker_restarts_and_plugin_starts(self):
        owner = self.start_cache()
        self.assertEqual(owner.projection("gpt-6-luna").band, pricing.CostBand.ECONOMY)
        self.assertEqual(owner.projection("gpt-6-sol").band, pricing.CostBand.BALANCED)
        self.assertEqual(owner.projection("gpt-6-astra").band, pricing.CostBand.EXPENSIVE)
        self.now += 60
        owner.start_daily_refresh()
        restarted = self.start_cache()
        self.fetch.assert_called_once()
        self.assertEqual(restarted.projection("gpt-6-sol").age_ms, 60000)
        state = json.loads(self.path.read_text(encoding="utf-8"))
        self.assertEqual(state["source"], pricing.SOURCE)
        self.assertEqual(state["policy"], pricing.POLICY)
        self.assertEqual(state["attempted_day"], "2026-10-11")

    # self: Broker kept alive across midnight; no refresh until a new plugin startup.
    # Raises AssertionError if yesterday's rates are presented as current or lookup performs a download.
    def test_midnight_expires_and_next_plugin_start_refreshes(self):
        owner = self.start_cache()
        self.now = time.mktime((2026, 10, 12, 0, 0, 0, 0, 0, -1))
        self.assertEqual(owner.projection("gpt-6-sol"), pricing.PriceProjection())
        self.fetch.assert_called_once()
        owner.start_daily_refresh()
        owner.close()
        self.assertEqual(self.fetch.call_count, 2)
        self.assertEqual(owner.projection("gpt-6-sol").band, pricing.CostBand.BALANCED)
        self.start_cache()
        self.assertEqual(self.fetch.call_count, 2)

    # self: Last valid catalog followed by a failed first refresh on the next local day.
    # Raises AssertionError if offline failure loses the catalog, retries that day or publishes an old band.
    def test_failed_daily_refresh_preserves_catalog_and_does_not_retry(self):
        self.start_cache()
        previous = json.loads(self.path.read_text(encoding="utf-8"))["catalog"]
        self.now = time.mktime((2026, 10, 12, 12, 0, 0, 0, 0, -1))
        failed = Mock(side_effect=OSError("Synthetic offline source"))
        owner = self.start_cache(failed)
        self.assertEqual(owner.projection("gpt-6-sol"), pricing.PriceProjection())
        self.assertIn("Synthetic offline source", owner.error)
        state = json.loads(self.path.read_text(encoding="utf-8"))
        self.assertEqual(state["catalog"], previous)
        self.assertEqual(state["attempted_day"], "2026-10-12")
        self.assertEqual(self.start_cache(failed).projection("gpt-6-sol"), pricing.PriceProjection())
        failed.assert_called_once()

    # self: Exact model IDs, missing models, unsupported names and backwards PC wall time.
    # Raises AssertionError if a substring alias or future retrieval timestamp becomes a current badge.
    def test_unrecognized_model_and_future_catalog_are_unknown(self):
        owner = self.start_cache()
        for model in ("", "gpt-6-sol-fast", "gpt-6-sol-2026-10-11", "GPT-6 Sol", "new-mini-model"):
            self.assertEqual(owner.projection(model), pricing.PriceProjection())
        self.now -= 1
        self.assertEqual(owner.projection("gpt-6-sol"), pricing.PriceProjection())

    # self: Malformed persisted data with a source download that must never be called.
    # Raises AssertionError if cache corruption is treated as absence or silently overwritten.
    def test_corrupt_cache_is_preserved_and_reported(self):
        self.path.parent.mkdir(parents=True)
        raw = b'{"schema":1,"schema":1}'
        self.path.write_bytes(raw)
        owner = pricing.PriceCache(self.path, self.fetch, lambda: self.now)
        with self.assertRaisesRegex(ValueError, "duplicate"):
            owner.start_daily_refresh()
        self.fetch.assert_not_called()
        self.assertEqual(self.path.read_bytes(), raw)
        self.assertIn("duplicate", owner.error)
        self.assertEqual(owner.projection("gpt-6-sol"), pricing.PriceProjection())

    # self: Atomic attempt publication failure before any network work is admitted.
    # Raises AssertionError if a failed durable claim still fetches or supplies a current band.
    def test_failed_attempt_persistence_prevents_download(self):
        owner = pricing.PriceCache(self.path, self.fetch, lambda: self.now)
        with patch.object(Path, "replace", side_effect=OSError("Synthetic read-only cache")):
            with self.assertRaisesRegex(OSError, "read-only"):
                owner.start_daily_refresh()
        self.fetch.assert_not_called()
        self.assertFalse(self.path.exists())
        self.assertEqual(owner.projection("gpt-6-sol"), pricing.PriceProjection())
        self.assertIn("read-only", owner.error)

    # self: Real activity store, exact observed model and authenticated responder with a synthetic socket.
    # Raises AssertionError if prices leak, a stale model retains a band or any badge field lacks HMAC binding.
    def test_band_is_bound_to_the_followed_current_model_and_signed_fields(self):
        owner = self.start_cache()
        # Distinct synthetic prompts must not depend on the host clock advancing
        # between two fast observations. Keep admission and projection clocks coherent.
        monotonic_clock = patch.object(activity.time, "monotonic", return_value=100.0)
        emission_clock = patch.object(activity.time, "monotonic_ns", return_value=100_000_000_000)
        self.addCleanup(monotonic_clock.stop)
        self.addCleanup(emission_clock.stop)
        monotonic_clock.start()
        emission_clock.start()
        activity_store = activity.ActivityStore(owner)
        event = {"hook_event_name": "UserPromptSubmit", "session_id": "priced-chat", "cwd": "E:/fixture",
                 "turn_id": "priced-turn", "model": "gpt-6-sol", "emitted_ns": 99_000_000_000}
        activity_store.observe(event)
        state = Mock(pc_id="a" * 32)
        key = bytes(range(32))
        state.retained_keys.return_value = ccp.RetainedKeys(key, None)
        listener = Mock()
        responder = ccp.CompanionResponder(state, listener, activity_store)
        values = ["abcdef012345", state.pc_id, "b" * 32]
        find = ccp.encode_datagram("FIND", list(zip(("device", "pc", "nonce"), values)) +
            [("activity", "5"), ("proof", ccp.make_proof(key, "find-activity-v5", *values))])
        source = ("192.0.2.10", ccp.DEVICE_PORT)
        responder._handle_datagram(find, source)
        acknowledge_ready(responder, key, source)
        raw = next(call.args[0] for call in listener.sendto.call_args_list if call.args[0].startswith(b"CCP1|TECH|"))
        _, fields = ccp.parse_datagram(raw)
        decoded = technical_metadata.decode_projection(fields)
        self.assertEqual(decoded.cost_band, pricing.CostBand.BALANCED)
        self.assertEqual(decoded.cost_age_ms, 0)
        self.assertGreater(decoded.cost_valid_for_ms, 0)
        self.assertLessEqual(len(raw), ccp.MAX_TECHNICAL_DATAGRAM_BYTES)
        for name, changed in (("cost", "economy"), ("costage", "1000"), ("costttl", "1")):
            tampered = dict(fields)
            tampered[name] = changed
            self.assertNotEqual(fields["proof"], ccp.make_proof(key, "technical-v2",
                *(tampered[field] for field in technical_metadata.FIELDS)))
        for name, changed in (("cost", "cheap"), ("cost", "unknown"), ("costage", "-"),
                              ("costttl", "0"), ("costttl", "93600001"), ("modelage", "120000")):
            invalid = dict(fields)
            invalid[name] = changed
            with self.assertRaises(ValueError):
                technical_metadata.decode_projection(invalid)
        with patch.object(activity.time, "monotonic", return_value=time.monotonic() + 121):
            _, stale = activity_store.snapshot_bundle()
        self.assertEqual((stale["cost"], stale["costage"], stale["costttl"]), ("unknown", "-", "-"))
        activity_store.observe({**event, "model": "gpt-6-luna", "emitted_ns": 99_000_000_001})
        _, switched = activity_store.snapshot_bundle()
        self.assertEqual(switched["cost"], "economy")
        self.assertTrue(all(switched[name] == "-" for name in technical_metadata.UNAVAILABLE_FIELDS))


class NativeUsageReaderTests(unittest.TestCase):
    # self: Isolated native metadata fixture; no installed Codex state or conversation is read.
    def setUp(self):
        output = ROOT / "artifacts/checks/cody-ccp"
        output.mkdir(parents=True, exist_ok=True)
        temporary = tempfile.TemporaryDirectory(dir=output)
        self.addCleanup(temporary.cleanup)
        self.home = Path(temporary.name)
        self.cwd = str(self.home / "checkout")
        self.path = self.home / "sessions/fixture.jsonl"
        self.path.parent.mkdir()
        environment = patch.dict(os.environ, {"CODEX_HOME": str(self.home)})
        environment.start()
        self.addCleanup(environment.stop)
        wall = patch.object(native_usage.time, "time", return_value=2000000000.0)
        mono = patch.object(native_usage.time, "monotonic", return_value=1000.0)
        wall.start()
        mono.start()
        self.addCleanup(wall.stop)
        self.addCleanup(mono.stop)
        self.reader = native_usage.NativeUsageReader()

    # self: Native fixture owner.
    # kind: Exact native record discriminator.
    # payload: Synthetic metadata only; no real conversation text.
    # seconds: Native event epoch timestamp before the fake current clock.
    def record(self, kind, payload, seconds=1999999990):
        timestamp = native_usage.datetime.fromtimestamp(seconds, native_usage.datetime.now().astimezone().tzinfo).isoformat()
        return json.dumps({"timestamp": timestamp, "type": kind, "payload": payload}).encode() + b"\n"

    # self: Native fixture owner.
    # effort: Optional explicit native reasoning setting.
    def prefix(self, effort="high"):
        context = {"turn_id": "turn-a", "cwd": self.cwd, "model": "gpt-6-astra"}
        if effort is not None:
            context["effort"] = effort
        return (self.record("session_meta", {"id": "chat-a", "session_id": "chat-a", "cwd": self.cwd})
                + self.record("event_msg", {"type": "task_started", "turn_id": "turn-a"})
                + self.record("turn_context", context))

    # self: Native fixture owner.
    # capacity: Optional authoritative window capacity.
    # seconds: Original native timestamp.
    def usage(self, capacity=475000, seconds=1999999995):
        info = {"last_token_usage": {"input_tokens": 100, "output_tokens": 20, "total_tokens": 120},
                "total_token_usage": {"total_tokens": 900000}, "model_context_window": capacity}
        return self.record("event_msg", {"type": "token_count", "info": info}, seconds)

    # self: Native fixture owner.
    # turn: Genuine synthetic hook turn selected by this caller.
    def poll(self, turn="turn-a"):
        return self.reader.poll("chat-a", self.cwd, turn, str(self.path))

    # self: Real parser with a native last-call observation and an optional model-only context.
    def test_original_age_model_only_and_partial_capacity(self):
        self.path.write_bytes(self.prefix(None) + self.usage(None))
        first, context = self.poll()
        self.assertEqual(first[0], {"used": 120, "input": 100, "output": 20, "cumulative": 900000})
        self.assertEqual(context[:2], ("gpt-6-astra", None))
        with patch.object(native_usage.time, "monotonic", return_value=1050.0), patch.object(native_usage.time, "time", return_value=2000000050.0):
            second, _ = self.poll()
        self.assertEqual(second, first)
        self.assertEqual(first[1], 995.0)
        self.assertEqual(self.poll("another-turn"), (None, None))

    # self: Current Desktop records include a numeric ordinal between timestamp and outer type.
    def test_native_ordinal_envelope_is_admitted_without_parsing_response_bodies(self):
        ignored = b"".join(self.record(kind.decode(), {"content": "fixture-only"})
                           for kind in native_usage.IGNORED_RECORDS)
        records = self.prefix() + ignored + self.usage()
        lines = []
        for ordinal, line in enumerate(records.splitlines()):
            lines.append(line.replace(b'"type":', f'"ordinal": {ordinal}, "type":'.encode(), 1))
        self.path.write_bytes(b"\n".join(lines) + b"\n")
        sample, context = self.poll()
        self.assertEqual(sample[0]["used"], 120)
        self.assertEqual(context[:2], ("gpt-6-astra", "high"))

    # self: Exact-session reader; foreign session/parent IDs and native turns cannot populate it.
    def test_session_fork_and_turn_rejections(self):
        for changed in ({"id": "other"}, {"session_id": "parent"}):
            self.reader = native_usage.NativeUsageReader()
            self.path.write_bytes(self.record("session_meta", {"id": "chat-a", "session_id": "chat-a", "cwd": self.cwd, **changed}) + self.usage())
            with self.assertRaises(native_usage.UsageSourceError):
                self.poll()
        self.reader = native_usage.NativeUsageReader()
        self.path.write_bytes(self.prefix() + self.record("turn_context", {
            "turn_id": "another-turn", "cwd": self.cwd, "model": "gpt-6-astra"}) + self.usage())
        self.assertEqual(self.poll(), (None, None))

    # self: A real tool hook may change workdir without changing the selected native chat or turn.
    def test_mutable_hook_workdir_preserves_usage_identity_and_original_age(self):
        self.path.write_bytes(self.prefix() + self.usage())
        first = self.poll()
        changed_cwd = str(self.home / "another-tool-workdir")
        with patch.object(self.reader, "locate", side_effect=AssertionError("Workdir must not rebootstrap usage")):
            self.assertEqual(self.reader.poll("chat-a", changed_cwd, "turn-a", str(self.path)), first)
        reader = native_usage.NativeUsageReader()
        self.assertEqual(reader.poll("chat-a", changed_cwd, "turn-a", str(self.path)), first)
        self.assertEqual(first[0][1], 995.0)

    # self: Real hook, journal and projection owners racing a tool-workdir change with metadata IO.
    def test_tool_workdir_change_during_source_read_keeps_followed_context(self):
        self.path.write_bytes(self.prefix() + self.usage())
        owner = activity.ActivityStore()
        base = {"session_id": "chat-a", "turn_id": "turn-a", "cwd": self.cwd,
                "transcript_path": str(self.path)}

        # session: Original genuine selected identity observed before the tool hook.
        # cwd: Original workdir, which the accepted tool hook is allowed to change.
        def tool_changes_workdir(session, cwd):
            owner.observe({**base, "hook_event_name": "PreToolUse", "cwd": self.cwd + "-tool-workdir",
                           "tool_name": "functions.exec_command", "tool_use_id": "tool-a",
                           "emitted_ns": 999000000001})
            return native_title.ChatTitleObservation("Same followed chat", native_title.TitleState.CURRENT, 999.0)

        with patch.object(activity.time, "monotonic_ns", return_value=1000000000000):
            owner.observe({**base, "hook_event_name": "UserPromptSubmit", "emitted_ns": 999000000000})
            with patch.object(owner._titles, "poll", side_effect=tool_changes_workdir):
                current, technical = owner.snapshot_bundle()
        self.assertEqual((technical["used"], technical["capacity"], technical["usageage"]),
                         ("120", "475000", "5000"))
        self.assertEqual(bytes.fromhex(current["title"]).decode("ascii"), "Same followed chat")
        self.assertEqual([item["session_id"] for item in owner.list_sessions() if item["followed"]], ["chat-a"])

    # self: Incremental parser must not publish incomplete metadata or lose correlation on big items.
    def test_partial_record_and_large_irrelevant_item(self):
        self.path.write_bytes(self.prefix() + self.usage()[:-8])
        self.assertEqual(self.poll(), (None, None))
        with self.path.open("ab") as stream:
            stream.write(self.usage()[-8:])
        self.assertEqual(self.poll()[0][0]["used"], 120)
        huge = self.record("response_item", {"type": "message", "content": "fixture-only" * 40000})
        with self.path.open("ab") as stream:
            stream.write(huge + self.usage(seconds=1999999996))
        for _ in range(6):
            result, _ = self.poll()
            self.assertLessEqual(self.reader.bytes_read_last_poll, native_usage.READ_BUDGET)
        self.assertEqual(result[0]["used"], 120)
        self.assertEqual(self.reader.native_turn, "turn-a")

    # self: A long selected turn with more native measurements than the metadata retention bound.
    # Raises AssertionError if recovering its latest measurement fails, loses age, or exceeds the IO budget.
    def test_cold_long_turn_keeps_only_last_authoritative_count(self):
        final = self.usage(capacity=210000, seconds=1999999998)
        self.path.write_bytes(self.prefix() + self.usage() * (native_usage.RECORD_LIMIT + 20) + final
                              + self.record("event_msg", {"type": "token_count", "info": None}))
        for _ in range(self.path.stat().st_size // native_usage.READ_BUDGET + 3):
            sample, _ = self.poll()
            self.assertLessEqual(self.reader.bytes_read_last_poll, native_usage.READ_BUDGET)
            if sample is not None:
                break
        self.assertIsNotNone(sample)
        self.assertEqual((sample[0]["capacity"], sample[1]), (210000, 998.0))
        self.assertEqual(self.poll("foreign-turn"), (None, None))

    # self: Live appends of partial, already classified content and unclassified metadata.
    # Raises AssertionError if ignored content hides a known measurement or partial metadata publishes one.
    def test_unfinished_ignored_record_preserves_only_the_owned_measurement(self):
        self.path.write_bytes(self.prefix() + self.usage())
        measured = self.poll()
        ignored = self.record("response_item", {"type": "message", "content": "synthetic-only"})
        with self.path.open("ab") as stream:
            stream.write(ignored[:-7])
        self.assertEqual(self.poll(), measured)
        with self.path.open("ab") as stream:
            stream.write(ignored[-7:] + self.usage(seconds=1999999996)[:-8])
        self.assertEqual(self.poll(), (None, None))
        with self.path.open("ab") as stream:
            stream.write(self.usage(seconds=1999999996)[-8:])
        self.assertEqual(self.poll()[0][1], 996.0)

    # self: Large historical transcript fixture; discovery should read the header and recent tail only.
    def test_long_history_bootstrap_has_bounded_tail_cost(self):
        header, _, _ = self.prefix().partition(b"\n")
        history = self.record("response_item", {"type": "message", "content": "old-fixture" * 300000})
        context = self.prefix().split(b"\n")[-2] + b"\n"
        self.path.write_bytes(header + b"\n" + history + context + self.usage())
        result, _ = self.poll()
        self.assertEqual(result[0]["cumulative"], 900000)
        self.assertLessEqual(self.reader.bytes_read_last_poll, native_usage.READ_BUDGET)
        self.assertLess(self.reader.bytes_read_last_poll, self.path.stat().st_size // 10)

    # self: Record-boundary search must resume backward across multiple IO budgets.
    def test_backward_bootstrap_across_large_response(self):
        huge = self.record("response_item", {"content": "x" * 260000})
        self.path.write_bytes(self.prefix() + huge + self.usage())
        self.assertEqual(self.poll(), (None, None))
        result = None
        for _ in range(3):
            result, _ = self.poll()
            self.assertLessEqual(self.reader.bytes_read_last_poll, native_usage.READ_BUDGET)
        self.assertEqual(result[0]["used"], 120)

    # self: Reader may see native metadata before the matching genuine hook reaches its owner.
    def test_late_hook_recovers_already_consumed_native_turn(self):
        self.path.write_bytes(self.prefix() + self.usage())
        self.assertEqual(self.poll()[0][0]["used"], 120)
        with self.path.open("ab") as stream:
            stream.write(self.record("event_msg", {"type": "task_started", "turn_id": "turn-b"}))
            stream.write(self.record("turn_context", {"turn_id": "turn-b", "cwd": self.cwd,
                                                     "model": "gpt-6-sol", "effort": "medium"}))
            stream.write(self.usage(seconds=1999999996))
        self.assertEqual(self.poll(), (None, None))
        sample, context = self.poll("turn-b")
        self.assertEqual(sample[0]["used"], 120)
        self.assertEqual(sample[1], 996.0)
        self.assertEqual(context[:2], ("gpt-6-sol", "medium"))

    # self: Repeated same-turn start metadata cannot erase or renew a native model/usage observation.
    def test_repeated_native_start_preserves_observation(self):
        self.path.write_bytes(self.prefix() + self.usage())
        original = self.poll()
        with self.path.open("ab") as stream:
            stream.write(self.record("event_msg", {"type": "task_started", "turn_id": "turn-a"}, seconds=1999999998))
        self.assertEqual(self.poll(), original)

    # self: Warm and cold readers observing repeated contexts and another model within one turn.
    # Raises AssertionError if unchanged configuration erases or renews a count, or another model inherits it.
    def test_repeated_turn_context_keeps_only_same_model_measurement(self):
        self.path.write_bytes(self.prefix() + self.usage())
        measured, _ = self.poll()
        context = {"turn_id": "turn-a", "cwd": self.cwd, "model": "gpt-6-astra", "effort": "low"}
        with self.path.open("ab") as stream:
            stream.write(self.record("turn_context", context, seconds=1999999998))
        for cold in (False, True):
            if cold:
                self.reader = native_usage.NativeUsageReader()
            retried, configuration = self.poll()
            self.assertEqual(retried, measured)
            self.assertEqual(configuration, ("gpt-6-astra", "low", 998.0))
        with self.path.open("ab") as stream:
            stream.write(self.record("turn_context", {**context, "model": "gpt-6-sol"}, seconds=1999999999))
        for cold in (False, True):
            if cold:
                self.reader = native_usage.NativeUsageReader()
            sample, configuration = self.poll()
            self.assertIsNone(sample)
            self.assertEqual(configuration, ("gpt-6-sol", "low", 999.0))

    # self: Reader of a stable inode; replacing or truncating the source cannot reuse retained data.
    def test_truncation_replacement_and_oversized_metadata_fail_closed(self):
        for operation in ("truncate", "replace", "metadata"):
            self.reader = native_usage.NativeUsageReader()
            self.path.write_bytes(self.prefix() + self.usage())
            self.poll()
            if operation == "truncate":
                self.path.write_bytes(b"")
            elif operation == "replace":
                replacement = self.path.with_suffix(".replacement")
                replacement.write_bytes(self.prefix() + self.usage())
                os.replace(replacement, self.path)
            else:
                with self.path.open("ab") as stream:
                    stream.write(self.record("turn_context", {"turn_id": "turn-a", "cwd": self.cwd, "model": "x" * 150000}))
                self.assertEqual(self.poll(), (None, None))
            with self.assertRaises(native_usage.UsageSourceError):
                self.poll()
            self.assertEqual(self.poll(), (None, None))

    # self: Native counter reader rejects future clocks and malformed values with safe reasons.
    def test_errors_do_not_echo_private_metadata(self):
        for record in (self.usage(seconds=2000000010), self.record("event_msg", {"type": "token_count", "info": {"last_token_usage": {}, "total_token_usage": {}}})):
            self.reader = native_usage.NativeUsageReader()
            self.path.write_bytes(self.prefix() + record)
            with self.assertRaises(native_usage.UsageSourceError) as rejected:
                self.poll()
            self.assertNotIn(self.cwd, native_usage.safe_usage_error(rejected.exception))
        self.assertNotIn("private", native_usage.safe_usage_error(ValueError("private")))

    # self: Locator/index ownership fixture; queries read an existing exact identity, never repair state.
    def test_readonly_index_and_path_ownership(self):
        self.path.write_bytes(self.prefix() + self.usage())
        with contextlib.closing(sqlite3.connect(self.home / "state_5.sqlite")) as database:
            database.execute("CREATE TABLE threads(id TEXT PRIMARY KEY, rollout_path TEXT, cwd TEXT)")
            database.execute("INSERT INTO threads VALUES(?,?,?)", ("chat-a", str(self.path), self.cwd))
            database.commit()
        self.assertEqual(self.reader.poll("chat-a", self.cwd, "turn-a")[0][0]["used"], 120)
        reader = native_usage.NativeUsageReader()
        self.assertEqual(reader.poll("chat-a", self.cwd + "-tool-workdir", "turn-a")[0][0]["used"], 120)
        outsider = self.home / "outside.jsonl"
        outsider.write_bytes(self.prefix() + self.usage())
        with self.assertRaises(native_usage.UsageSourceError):
            self.reader.poll("chat-a", self.cwd, "turn-a", str(outsider))
        missing = native_usage.NativeUsageReader()
        with self.assertRaises(native_usage.UsageSourceError):
            missing.poll("missing-chat", self.cwd, "turn-a")

    # self: Actual filesystem confinement fixture; platforms without symlink rights report a skip.
    def test_symlink_escape_is_rejected(self):
        outsider = self.home / "outside.jsonl"
        outsider.write_bytes(self.prefix() + self.usage())
        try:
            self.path.symlink_to(outsider)
        except OSError as error:
            self.skipTest(f"Symlink creation unavailable: errno={error.errno}")
        with self.assertRaises(native_usage.UsageSourceError):
            self.poll()

    # self: Windows fixture reproducing native SQLite extended-path spelling for the same real file.
    @unittest.skipUnless(os.name == "nt", "Windows extended filesystem paths")
    def test_extended_windows_path_locator_and_index_keep_owner_identity(self):
        self.path.write_bytes(self.prefix() + self.usage())
        extended = "\\\\?\\" + str(self.path.resolve())
        self.assertEqual(self.reader.poll("chat-a", self.cwd, "turn-a", extended)[0][0]["used"], 120)
        self.assertEqual(native_usage.resolved_native_path(extended), native_usage.resolved_native_path(self.path))
        with contextlib.closing(sqlite3.connect(self.home / "state_5.sqlite")) as database:
            database.execute("CREATE TABLE threads(id TEXT PRIMARY KEY, rollout_path TEXT, cwd TEXT)")
            database.execute("INSERT INTO threads VALUES(?,?,?)", ("chat-a", extended, "\\\\?\\" + self.cwd))
            database.commit()
        reader = native_usage.NativeUsageReader()
        self.assertEqual(reader.poll("chat-a", self.cwd, "turn-a")[0][0]["used"], 120)

    # self: Real envelope filter; ignored item bodies must never enter the JSON decoder.
    def test_irrelevant_response_is_not_json_decoded(self):
        for kind in native_usage.IGNORED_RECORDS:
            irrelevant = self.record(kind.decode(), {"content": "fixture-only"})
            with patch.object(native_usage.json, "loads", side_effect=AssertionError("Response content parsed")):
                self.assertIsNone(native_usage.metadata_record(irrelevant))
                self.assertIsNone(native_usage.metadata_record(irrelevant, oversized=True))

    # self: Accepted real lifecycle handler with synthetic private IDs; logs contain only fixed metadata.
    def test_lifecycle_trace_hashes_identity_and_reports_accepted_compaction(self):
        owner = activity.ActivityStore()
        base = {"session_id": "private-chat-id", "cwd": self.cwd, "turn_id": "private-turn-id",
                "prompt": "private prompt must never appear", "trigger": "auto"}
        output = io.StringIO()
        with contextlib.redirect_stderr(output), patch.object(activity.time, "monotonic_ns", return_value=1000000000000):
            for index, name in enumerate(("UserPromptSubmit", "PreCompact", "PostCompact", "Stop")):
                owner.observe({**base, "hook_event_name": name, "emitted_ns": 999000000000 + index})
            for index, name in enumerate(("UserPromptSubmit", "Interrupt", "SessionEnd"), start=4):
                owner.observe({**base, "turn_id": "another-private-turn", "hook_event_name": name,
                               "emitted_ns": 999000000000 + index})
        diagnostic = output.getvalue()
        self.assertEqual(len(diagnostic.splitlines()), 7)
        self.assertNotIn("private", diagnostic)
        self.assertNotIn(self.cwd, diagnostic)
        self.assertIn("event=PreCompact", diagnostic)
        self.assertIn("compaction=active compactseq=0000000000000001", diagnostic)
        self.assertIn("event=PostCompact", diagnostic)
        self.assertIn("compaction=refreshed compactseq=0000000000000001", diagnostic)
        self.assertIn("chat=" + hashlib.sha256(base["session_id"].encode()).hexdigest()[:12], diagnostic)

    # self: Real hook/technical owner; completion cannot relabel pre-compaction usage as refreshed.
    def test_post_compaction_waits_for_new_native_usage_without_renewing_model(self):
        owner = activity.ActivityStore()
        base = {"session_id": "chat-a", "cwd": self.cwd, "turn_id": "turn-a"}
        values = {"used": 120, "capacity": 475000, "cumulative": 900000, "input": 100, "output": 20}
        context = ("gpt-6-astra", "high", 990.0)
        with patch.object(activity.time, "monotonic_ns", return_value=1000000000000):
            owner.observe({**base, "hook_event_name": "UserPromptSubmit", "emitted_ns": 999000000000})
            owner.observe({**base, "hook_event_name": "PreCompact", "trigger": "auto", "emitted_ns": 999100000000})
            with patch.object(owner._usage, "poll", return_value=((values, 995.0), context)):
                _, active = owner.snapshot_bundle()
                self.assertEqual(active["used"], "120")
                owner.observe({**base, "hook_event_name": "PostCompact", "trigger": "auto", "emitted_ns": 999200000000})
                _, pending = owner.snapshot_bundle()
            self.assertEqual(pending["compaction"], "refreshed")
            self.assertTrue(all(pending[name] == "-" for name in
                                ("used", "capacity", "cumulative", "input", "output", "usageage")))
            with patch.object(owner._usage, "poll", return_value=((values, 999.5), context)):
                _, refreshed = owner.snapshot_bundle()
        self.assertEqual(refreshed["used"], "120")
        self.assertEqual(refreshed["usageage"], "500")
        self.assertEqual(active["modelage"], "10000")
        self.assertEqual(pending["modelage"], active["modelage"])
        self.assertEqual(refreshed["modelage"], active["modelage"])

    # self: Real ActivityStore projection with deterministic native reader data and catalog boundary.
    def test_native_model_prices_the_same_identity_and_source_age(self):
        catalog = Mock()
        catalog.projection.return_value = pricing.PriceProjection()
        owner = activity.ActivityStore(catalog)
        with patch.object(activity.time, "monotonic_ns", return_value=1000000000000):
            owner.observe({"hook_event_name": "UserPromptSubmit", "session_id": "chat-a", "cwd": self.cwd,
                           "turn_id": "turn-a", "model": "gpt-6-sol", "emitted_ns": 999000000000})
        with patch.object(owner._usage, "poll", return_value=(None, ("gpt-6-astra", None, 995.0))):
            _, fields = owner.snapshot_bundle()
        self.assertEqual(bytes.fromhex(fields["model"]).decode(), "gpt-6-astra")
        self.assertEqual(fields["effort"], "-")
        self.assertEqual(fields["modelage"], "5000")
        catalog.projection.assert_called_once_with("gpt-6-astra")
        catalog.reset_mock()
        with patch.object(owner._usage, "poll", return_value=(None, ("gpt-6-astra", "high", 800.0))):
            _, hook_fields = owner.snapshot_bundle()
            with patch.object(activity.time, "monotonic", return_value=1010.0):
                _, later_fields = owner.snapshot_bundle()
        self.assertEqual(bytes.fromhex(hook_fields["model"]).decode(), "gpt-6-sol")
        self.assertEqual(hook_fields["modelage"], "1000")
        self.assertEqual(later_fields["modelage"], "11000")
        self.assertEqual(hook_fields["effort"], "-")
        self.assertEqual(later_fields["effort"], "-")
        self.assertEqual(catalog.projection.call_count, 2)
        catalog.projection.assert_called_with("gpt-6-sol")
        catalog.reset_mock()
        with patch.object(owner._usage, "poll", return_value=(None, ("gpt-6-astra", "high", 800.0))), \
                patch.object(activity.time, "monotonic", return_value=1200.0):
            _, stale_fields = owner.snapshot_bundle()
        self.assertEqual(bytes.fromhex(stale_fields["model"]).decode(), "gpt-6-astra")
        self.assertEqual(stale_fields["modelage"], "400000")
        self.assertEqual(stale_fields["effort"], "high".encode().hex())
        catalog.projection.assert_not_called()


class ProjectColorTests(unittest.TestCase):
    # self: Temporary native project settings and two real-format session identities.
    # Raises AssertionError for a cross-project color, stale mapping or guessed fallback.
    def test_exact_membership_nested_roots_and_removed_appearance(self):
        from ccp_project_color import NativeProjectColors, observed_colors

        with tempfile.TemporaryDirectory() as temp:
            home = Path(temp).resolve()
            root = home / "Cody"
            sub = root / "nested"
            roots = {"cody": {"rootPaths": [str(root)]}, "nested": {"rootPaths": [str(sub)]}}
            settings = {"local-projects": roots, "project-appearances": {
                "cody": {"color": "yellow"}, "nested": {"color": "blue"}},
                "thread-project-assignments": {"assigned": {"projectKind": "local", "projectId": "cody"}},
                "projectless-thread-ids": ["none"]}
            chats = {"alpha": str(root), "beta": str(root / "src"), "nested": str(sub),
                     "assigned": str(sub), "other": str(home / "Cody-2"), "none": str(root)}
            path = home / ".codex-global-state.json"
            path.write_text(json.dumps(settings), encoding="utf-8")
            reader = NativeProjectColors(home)
            self.assertEqual(reader.read(chats), {"alpha": 8, "beta": 8, "nested": 2, "assigned": 8})
            roots["ambiguous"] = {"rootPaths": [str(root)]}
            self.assertEqual(observed_colors(settings, chats), {"nested": 2, "assigned": 8})
            settings["project-appearances"].pop("cody")
            self.assertEqual(observed_colors(settings, chats), {"nested": 2})
            path.write_text("{broken", encoding="utf-8")
            with patch("ccp_project_color.time.monotonic", return_value=time.monotonic() + 3):
                self.assertEqual(reader.read(chats), {})


class NativeChatTitleTests(unittest.TestCase):
    # self: Synthetic SQLite metadata owner under artifacts; no real title or transcript is read.
    def setUp(self) -> None:
        output = ROOT / "artifacts/checks/cody-ccp"
        output.mkdir(parents=True, exist_ok=True)
        temporary = tempfile.TemporaryDirectory(dir=output)
        self.addCleanup(temporary.cleanup)
        self.home = Path(temporary.name)
        self.database = self.home / "state_5.sqlite"
        self.cwd = str(self.home / "checkout")
        environment = patch.dict(os.environ, {"CODEX_HOME": str(self.home)})
        environment.start()
        self.addCleanup(environment.stop)
        self.now = 100.0
        self.reader = native_title.NativeChatTitleReader(lambda: self.now)
        with contextlib.closing(sqlite3.connect(self.database)) as connection:
            connection.execute("CREATE TABLE threads(id TEXT PRIMARY KEY, cwd TEXT, history_mode TEXT, title TEXT, name TEXT)")
            connection.commit()

    # self: Ephemeral native index fixture.
    # session: Synthetic native identity.
    # title: Stored legacy title, deliberately distinct from an explicit name.
    # name: Optional native user-facing name for paginated threads.
    # mode: Real native history discriminator or an intentionally unsupported fixture.
    # cwd: Optional original checkout distinct from a later tool working directory.
    # Raises sqlite3.Error if fixture construction fails.
    def put(self, session="chat-a", title="Original title", name=None, mode="legacy", cwd=None) -> None:
        with contextlib.closing(sqlite3.connect(self.database)) as connection:
            connection.execute("INSERT OR REPLACE INTO threads VALUES(?,?,?,?,?)",
                               (session, self.cwd if cwd is None else cwd, mode, title, name))
            connection.commit()

    # self: Real native history/name semantics and a rename observed through the bounded cache.
    # Raises AssertionError if names are guessed, cadence renews age, or the source database changes.
    def test_exact_native_title_semantics_cadence_and_read_only_source(self) -> None:
        self.put(title="Actual legacy title", name="Do not substitute this name")
        before = self.database.read_bytes()
        first = self.reader.poll("chat-a", self.cwd)
        self.assertEqual((first.title, first.state, first.observed_at),
                         ("Actual legacy title", native_title.TitleState.CURRENT, 100.0))
        self.assertEqual(self.database.read_bytes(), before)
        self.put(title="PRIVATE oversized derived title " * 10000, name="The actual renamed chat", mode="paginated")
        self.now += 4.99
        with patch.object(native_title.sqlite3, "connect", side_effect=AssertionError("Cache must not reread SQLite")):
            self.assertIs(self.reader.poll("chat-a", self.cwd), first)
        self.now = 105.0
        renamed = self.reader.poll("chat-a", self.cwd)
        self.assertEqual((renamed.title, renamed.observed_at), ("The actual renamed chat", 105.0))
        self.put(title="Never use a derived title for an unnamed paginated chat", mode="paginated")
        self.now += 5.0
        self.assertEqual(self.reader.poll("chat-a", self.cwd), native_title.ChatTitleObservation())

    # self: Two real metadata rows in an isolated SQLite fixture and one followed-title cache.
    # Raises AssertionError if a completion read changes source bytes, evicts the cache or retains failed text.
    def test_one_shot_completion_title_preserves_followed_cache_and_read_only_source(self) -> None:
        self.put(title="SIMULATED background chat")
        self.put("chat-b", title="SIMULATED followed chat")
        followed = self.reader.poll("chat-b", self.cwd)
        self.now += 1.0
        before = self.database.read_bytes()
        completed = self.reader.read_once("chat-a", self.cwd)
        self.assertEqual((completed.title, completed.state, completed.observed_at),
                         ("SIMULATED background chat", native_title.TitleState.CURRENT, self.now))
        self.assertEqual(self.database.read_bytes(), before)
        with patch.object(self.reader, "_read", side_effect=AssertionError("Followed cache must remain warm")):
            self.assertIs(self.reader.poll("chat-b", self.cwd), followed)
        diagnostics = io.StringIO()
        failure = sqlite3.OperationalError("PRIVATE completion index context")
        with contextlib.redirect_stderr(diagnostics), patch.object(native_title.sqlite3, "connect", side_effect=failure):
            failed = self.reader.read_once("chat-a", self.cwd)
        self.assertEqual(failed, native_title.ChatTitleObservation(state=native_title.TitleState.ERROR))
        self.assertIn("OperationalError", diagnostics.getvalue())
        self.assertNotIn("PRIVATE", diagnostics.getvalue())
        self.assertIs(self.reader.poll("chat-b", self.cwd), followed)

    # self: Production activity/title owners with a long-running background chat and an exact later rename.
    # Raises AssertionError if stale title age prevents refresh, Stop reads usage or a duplicate repeats source IO.
    def test_background_stop_refreshes_exact_native_title_without_follow_switch_or_usage_read(self) -> None:
        self.put(title="SIMULATED original chat")
        self.put("chat-b", title="SIMULATED followed chat")
        owner = activity.ActivityStore()
        owner._titles = self.reader
        with patch.object(activity.time, "monotonic", side_effect=lambda: self.now), \
                patch.object(activity.time, "monotonic_ns", side_effect=lambda: int(self.now * 1_000_000_000) + 1), \
                patch.object(owner._usage, "poll", return_value=(None, None)) as usage:
            owner.observe({"hook_event_name": "UserPromptSubmit", "session_id": "chat-a", "turn_id": "turn-a",
                           "cwd": self.cwd, "emitted_ns": int(self.now * 1_000_000_000)})
            owner.snapshot_bundle()
            self.now += 1.0
            owner.observe({"hook_event_name": "UserPromptSubmit", "session_id": "chat-b", "turn_id": "turn-b",
                           "cwd": self.cwd, "emitted_ns": int(self.now * 1_000_000_000)})
            owner.snapshot_bundle()
            usage.reset_mock()
            self.now += 46.0
            self.put(title="SIMULATED renamed completed chat")
            before = self.database.read_bytes()
            with patch.object(owner._titles, "read_once", wraps=owner._titles.read_once) as read_once:
                observation = owner.observe({"hook_event_name": "Stop", "session_id": "chat-a", "turn_id": "turn-a",
                    "cwd": self.cwd, "emitted_ns": int(self.now * 1_000_000_000)})
                self.assertEqual(observation.title, "")
                refreshed = owner.refresh_notice_title(observation)
                self.assertEqual((refreshed.followed, refreshed.reply_ready, refreshed.title),
                                 (False, True, "SIMULATED renamed completed chat"))
                self.now += 1.0
                repeated = owner.observe({"hook_event_name": "Stop", "session_id": "chat-a", "turn_id": "turn-a",
                    "cwd": self.cwd, "emitted_ns": int(self.now * 1_000_000_000)})
                self.assertFalse(owner.refresh_notice_title(repeated).reply_ready)
                read_once.assert_called_once_with("chat-a", self.cwd)
            usage.assert_not_called()
            self.assertEqual(self.database.read_bytes(), before)
            self.assertEqual([item["session_id"] for item in owner.list_sessions() if item["followed"]], ["chat-b"])

    # self: Several chats, absent identities and a mutable tool workdir distinct from native metadata.
    # Raises AssertionError if any other chat supplies a title or stale cache survives a follow switch.
    def test_title_requires_exact_followed_identity_independent_of_workdir(self) -> None:
        self.put(title="First real title")
        self.put("chat-b", title="Second real title")
        self.assertEqual(self.reader.poll("chat-a", self.cwd).title, "First real title")
        self.assertEqual(self.reader.poll("chat-b", self.cwd).title, "Second real title")
        self.assertEqual(self.reader.poll("unknown", self.cwd), native_title.ChatTitleObservation())
        self.put("chat-moved", title="Same chat across tool workdirs", cwd=str(self.home / "original-checkout"))
        moved = self.reader.poll("chat-moved", self.cwd)
        self.assertEqual(moved.state, native_title.TitleState.CURRENT)
        self.assertEqual(moved.title, "Same chat across tool workdirs")
        with patch.object(self.reader, "_read", side_effect=AssertionError("Workdir must not expire title cache")):
            self.assertIs(self.reader.poll("chat-moved", str(self.home / "another-tool-workdir")), moved)

    # self: Invalid text, oversized native metadata and unsupported history modes.
    # Raises AssertionError if invalid data is truncated, transliterated, logged or replaced by another field.
    def test_title_content_is_bounded_and_never_repaired(self) -> None:
        self.put(title="T" * 255)
        self.assertEqual(self.reader.poll("chat-a", self.cwd).title, "T" * 255)
        cases = (("T" * 256, None, "legacy"), ("PRIVATE\nmultiline", None, "legacy"),
                 ("PRIVATE caf\u00e9", None, "legacy"), ("   ", None, "legacy"),
                 ("Fallback", "N" * 256, "paginated"),
                 ("Fallback", "PRIVATE\x00name", "paginated"), ("Fallback", "Name", "unknown"))
        for title, name, mode in cases:
            with self.subTest(mode=mode, title_length=len(title), name_length=len(name) if name else 0):
                self.put(title=title, name=name, mode=mode)
                self.now += 5.0
                diagnostics = io.StringIO()
                with contextlib.redirect_stderr(diagnostics):
                    rejected = self.reader.poll("chat-a", self.cwd)
                self.assertEqual((rejected.title, rejected.state, rejected.observed_at),
                                 ("", native_title.TitleState.UNSUPPORTED, None))
                self.assertNotIn("PRIVATE", diagnostics.getvalue())
        self.put(title="Recovered title")
        self.now += 5.0
        self.assertEqual(self.reader.poll("chat-a", self.cwd).title, "Recovered title")
        self.assertEqual(self.reader.error, "")

    # self: A successful observation followed by a real source read error and bounded retry.
    # Raises AssertionError if failure leaves current text or retries on every device heartbeat.
    def test_source_failure_retires_title_and_preserves_error_without_hot_retry(self) -> None:
        self.put(title="Valid before failure")
        self.reader.poll("chat-a", self.cwd)
        self.now += 5.0
        failure = sqlite3.OperationalError("PRIVATE database context")
        diagnostics = io.StringIO()
        with contextlib.redirect_stderr(diagnostics), patch.object(native_title.sqlite3, "connect", side_effect=failure) as connect:
            failed = self.reader.poll("chat-a", self.cwd)
            self.now += 1.0
            self.assertIs(self.reader.poll("chat-a", self.cwd), failed)
        connect.assert_called_once()
        self.assertEqual(failed, native_title.ChatTitleObservation(state=native_title.TitleState.ERROR))
        self.assertIn("OperationalError", self.reader.error)
        self.assertNotIn("PRIVATE", diagnostics.getvalue())

    # self: Production ActivityStore with real SQLite titles and an isolated unavailable usage source.
    # Raises AssertionError if renames lose revision, cached age renews, or a concurrent follow leaks a title.
    def test_activity_projection_binds_title_revision_age_and_follow_identity(self) -> None:
        self.put(title="First title")
        self.put("chat-b", title="Second title")
        owner = activity.ActivityStore()
        owner._titles = self.reader
        with patch.object(activity.time, "monotonic", side_effect=lambda: self.now), \
                patch.object(activity.time, "monotonic_ns", side_effect=lambda: int(self.now * 1_000_000_000) + 1), \
                patch.object(owner._usage, "poll", return_value=(None, None)):
            owner.observe({"hook_event_name": "UserPromptSubmit", "session_id": "chat-a", "turn_id": "turn-a",
                           "cwd": self.cwd, "emitted_ns": int(self.now * 1_000_000_000)})
            first, technical = owner.snapshot_bundle()
            self.assertEqual((bytes.fromhex(first["title"]).decode("ascii"), first["titlestate"], first["titleage"]),
                             ("First title", "current", "0"))
            self.assertEqual(first["revision"], technical["revision"])
            self.now += 1.0
            cached, _ = owner.snapshot_bundle()
            self.assertEqual((cached["revision"], cached["titleage"]), (first["revision"], "1000"))
            self.put(title="Renamed title")
            self.now += 4.0
            renamed, technical = owner.snapshot_bundle()
            self.assertEqual(bytes.fromhex(renamed["title"]).decode("ascii"), "Renamed title")
            self.assertNotEqual(renamed["revision"], first["revision"])
            self.assertEqual(renamed["revision"], technical["revision"])

            # A hook can legitimately change ownership while source IO is in
            # progress. The second lock must discard the previous chat's title.
            # args: Original title reader arguments; the fixture simulates an intervening genuine hook.
            # Raises ValueError if native hook correlation rejects the synthetic switch.
            def switch_followed_chat(*args):
                owner.observe({"hook_event_name": "UserPromptSubmit", "session_id": "chat-b", "turn_id": "turn-b",
                               "cwd": self.cwd, "emitted_ns": int(self.now * 1_000_000_000)})
                return native_title.ChatTitleObservation("Wrong chat title", native_title.TitleState.CURRENT, self.now)

            self.now += 1.0
            with patch.object(owner._titles, "poll", side_effect=switch_followed_chat):
                raced, _ = owner.snapshot_bundle()
            self.assertEqual((raced["title"], raced["titlestate"], raced["titleage"]), ("-", "unavailable", "-"))
            current, _ = owner.snapshot_bundle()
            self.assertEqual(bytes.fromhex(current["title"]).decode("ascii"), "Second title")
            self.now += 1.0
            notice = owner.observe({"hook_event_name": "Stop", "session_id": "chat-a", "turn_id": "turn-a",
                                    "cwd": self.cwd, "emitted_ns": int(self.now * 1_000_000_000)})
            self.assertEqual((notice.followed, notice.title), (False, "Renamed title"))
            self.now += 45.0
            expired = owner.observe({"hook_event_name": "Stop", "session_id": "chat-a", "turn_id": "turn-a",
                                     "cwd": self.cwd, "emitted_ns": int(self.now * 1_000_000_000)})
            self.assertEqual(expired.title, "")


class NativeTechnicalUsageTests(unittest.TestCase):
    # self: Existing public CCP suite; the host compiler runs only under its explicit authorization.
    # Raises original extraction, compiler, filesystem or host assertion failures.
    def test_actual_firmware_usage_parsers(self):
        output = ROOT / "artifacts/checks/cody-ccp-technical"
        output.mkdir(parents=True, exist_ok=True)
        path = ROOT / "cody-device/components/LUNASHELL_platform/src/network/LUNASHELL_codex_link.cpp"
        source = path.read_text(encoding="utf-8")
        extracted = "\n\n".join(function_text(source, signature, str(path)) for signature in
                                ("bool parseTechnicalCount(", "bool parseTechnicalDuration("))
        (output / "technical_usage_under_test.inc").write_text(extracted, encoding="utf-8")
        executable = output / "technical-usage.exe"
        command = compile_command(prepare_host_compiler(), [str(output)],
                                  ["scripts/tests/cody_native/technical_usage_contract.cpp"], executable)
        run_stage(command, output, "compile")
        run_stage([str(executable)], output, "contract")


from cody_ccp_animation_contract import AnimationContractTests
from cody_host_compiler_contract import HostCompilerEnvironmentTests


if __name__ == "__main__":
    unittest.main(verbosity=2)
