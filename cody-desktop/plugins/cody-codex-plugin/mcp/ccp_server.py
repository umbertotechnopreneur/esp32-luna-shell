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

"""CCP: Cody's Codex Plugin MCP server and bounded local-network responder."""

from __future__ import annotations

import argparse
from dataclasses import dataclass, replace
import hashlib
import hmac
import ipaddress
import json
import os
import queue
from pathlib import Path
import re
import secrets
import socket
import sys
import threading
import time
from typing import Any, Callable

from ccp_codex_hooks import display_excerpt
from ccp_account_limits import AccountDetails, AccountObservation, AccountUsageReader, FRESH_SECONDS
from ccp_activity import ActivityStore, HookObservation, Phase
from ccp_chat_title import NativeChatTitleReader
from ccp_state_registry import StateRegistry
from ccp_state_storage import RegistryStorage
import ccp_interactions as interactions
import ccp_reset as reset
import ccp_clock as clock
import ccp_animation as animation
import ccp_name as preferred_name
import ccp_technical as technical_metadata
import ccp_voice_input as voice_input
import ccp_state_tools as state_tools
import ccp_state_wire as state_wire
from ccp_presence import AppPresence, AppState
from ccp_pricing import PriceCache
from ccp_security import DatagramAdmission, RejectionReporter
from ccp_subscription_catalog import SubscriptionCatalog
from ccp_windows import configure_exclusive_socket, protect_secret, unprotect_secret, runtime_directory


PROTOCOL = "CCP1"
DEVICE_PORT = 42117
PLUGIN_PORT = 42118
MAX_DATAGRAM_BYTES = 512
MAX_ACTIVITY_DATAGRAM_BYTES = 2048
MAX_TECHNICAL_DATAGRAM_BYTES = 1024
MAX_ACCOUNT_DATAGRAM_BYTES = 672
MAX_ACCOUNT2_DATAGRAM_BYTES = 800
TECHNICAL_FIELDS = technical_metadata.FIELDS
ACCOUNT_DETAILS_FIELDS = ("short_reset", "short_remaining", "short_minutes", "anchor", "days",
                          "streak", "best", "credits", "vouchers", "plan", "messages",
                          "series", "quarter", "tokens15", "age")
SUBSCRIPTION_FIELDS = ("plan_label", "plan_icon", "plan_price")
VOUCHER_FIELDS = ("series", "available", "expiries", "age")
PBKDF2_ITERATIONS = 50_000
SERVER_VERSION = "0.7.13"
LIVENESS_TIMEOUT_SECONDS = 10.0
PC_ALERT_CAPABILITY_WAIT_SECONDS = 1.6
PROJECTION_RETRY_SECONDS = 0.35
MAX_PROJECTION_SENDS = 3
COUNTER_PARTS = frozenset({"allowance", "account", "account2", "vouchers"})
MAX_PREVIOUS_AUDIO_NONCES = 8
CHALLENGE_TIMEOUT_SECONDS = 2.0
MAX_DISCOVERY_OFFERS = 16
MAX_DISCOVERY_OFFERS_PER_SOURCE = 4
MAX_DISCOVERY_PACKETS = 128
PAIRING_VERIFICATION_SECONDS = 2.0
CODE_PATTERN = re.compile(r"^[A-HJ-NP-Z2-9]{6}$")
HEX_PATTERNS = {
    "request": re.compile(r"^[0-9a-f]{16}$"),
    "device": re.compile(r"^[0-9a-f]{12}$"),
    "session": re.compile(r"^[0-9a-f]{8}$"),
    "salt": re.compile(r"^[0-9a-f]{32}$"),
    "tag": re.compile(r"^[0-9a-f]{64}$"),
    "pc": re.compile(r"^[0-9a-f]{32}$"),
    "nonce": re.compile(r"^[0-9a-f]{32}$"),
    "proof": re.compile(r"^[0-9a-f]{64}$"),
    "challenge": re.compile(r"^[0-9a-f]{32}$"),
}


@dataclass(frozen=True)
class Offer:
    address: str
    request_id: str
    device_id: str
    session_id: str
    salt: str
    tag: str
    received_at: float


@dataclass
class PairingRecord:
    device_id: str
    protected_link_key: str
    paired_at: float
    last_seen_at: float = 0.0
    last_address: str = ""
    last_seen_monotonic: float | None = None


@dataclass(frozen=True)
class RetainedKeys:
    active: bytes | None
    pending: bytes | None


@dataclass(frozen=True)
class CommitChallenge:
    nonce: str
    key: bytes
    pending_key: bytes | None
    source: tuple[str, int]
    observed_at: float
    challenge: str
    find_fields: dict[str, str]
    projection_capable: bool = False
    counter_capable: bool = False
    profile: dict[str, str] | None = None
    # At most one signed allowance request and one signed voucher request can await COMMITTED.
    counter_requests: tuple[tuple[str, dict[str, str]], ...] = ()


@dataclass
class ProjectionPacket:
    payload: bytes
    expected_receipt: str
    attempts: int = 0
    applied: bool = False
    retry_at: float = 0.0


@dataclass
class ProjectionFlight:
    nonce: str
    key: bytes
    source: tuple[str, int]
    created: float
    capable: bool
    counter_capable: bool
    chat: str
    revision: str
    parts: dict[str, ProjectionPacket]


@dataclass(frozen=True)
class EventPeer:
    nonce: str
    key: bytes
    source: tuple[str, int]
    observed_at: float
    previous_audio_nonces: tuple[tuple[str, float], ...] = ()
    speech_enabled: bool = False
    find_fields: dict[str, str] | None = None
    pc_alert_capable: bool = False
    pc_alert_status: str = ""
    event_due: float = 0.0
    event_sent: bool = False

    # self: Most recent confirmed endpoint for this active pairing.
    # nonce: Newly confirmed discovery challenge.
    # now: Original observation time of that confirmation.
    def rotate_audio_nonce(self, nonce: str, now: float) -> tuple[tuple[str, float], ...]:
        recent = ((self.nonce, self.observed_at), *self.previous_audio_nonces)
        return tuple((value, observed) for value, observed in recent
                     if value != nonce and 0 <= now - observed <= LIVENESS_TIMEOUT_SECONDS)[:MAX_PREVIOUS_AUDIO_NONCES]

    # self: Current authenticated endpoint, with bounded history from the same active key.
    # nonce: Discovery identity from an authenticated START packet.
    # now: Admission clock; a later discovery never extends an earlier nonce's age.
    def admits_audio_nonce(self, nonce: str, now: float) -> bool:
        confirmed = ((self.nonce, self.observed_at), *self.previous_audio_nonces)
        return any(hmac.compare_digest(nonce, value) and 0 <= now - observed <= LIVENESS_TIMEOUT_SECONDS
                   for value, observed in confirmed)


# data: Public version-4 reply metadata, already signed for its exact ticket by the enclosing EVENT.
# preview: Volatile excerpts and truncation flags belonging to that same native turn.
# link_key: Current authenticated physical association.
# device_id: Recipient device bound into the encryption key.
# request_id: Immutable notification identity bound into the authenticated ciphertext.
# Raises ImportError or ValueError on unavailable encryption, invalid input or overflow.
def seal_reply_preview(data: str, preview: interactions.ReplyPreview, link_key: bytes,
                       device_id: str, request_id: str) -> str:
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM

    raw = bytearray.fromhex(data)
    if len(raw) < 2 or raw[0] != 4 or raw[1] != int(interactions.EventKind.REPLY_READY):
        raise ValueError("Reply preview requires a version-4 ReplyReady event")
    prompt = preview.prompt.encode("ascii", "strict")
    answer = preview.answer.encode("ascii", "strict")
    if (not prompt and not answer or len(prompt) > 128 or len(answer) > 128 or
            any(byte < 32 or byte > 126 for byte in prompt + answer) or
            (not prompt and preview.prompt_truncated) or (not answer and preview.answer_truncated)):
        raise ValueError("Invalid bounded reply preview")
    flags = int(preview.prompt_truncated) | (int(preview.answer_truncated) << 1)
    plain = bytes((flags, len(prompt), len(answer))) + prompt + answer
    domain = b"cody-reply-preview-v1|" + device_id.encode("ascii")
    key = hmac.digest(link_key, domain, "sha256")
    iv = secrets.token_bytes(12)
    cipher = AESGCM(key).encrypt(iv, plain, domain + b"|" + request_id.encode("ascii"))
    raw[0] = 7
    raw.extend(len(plain).to_bytes(2, "big") + iv + cipher)
    if len(raw) > 1728:
        raise ValueError("Encrypted reply preview exceeds the EVENT envelope")
    return raw.hex()


# data: Validated version-4 reply metadata or version-7 metadata with a sealed text preview.
# text: One complete bounded UTF-8 reply segment; never logged or persisted.
# link_key: The confirmed active association credential.
# device_id: Exact authenticated physical recipient.
# request_id: Immutable EVENT ticket identity.
# index: Zero-based segment identity.
# total: Exact total number of segments.
# Returns the negotiated EVENT data with a separate authenticated voice trailer.
# Raises ImportError or ValueError if the cipher or bounded content is unavailable.
def seal_reply_event(data: str, text: str, link_key: bytes, device_id: str, request_id: str,
                     index: int, total: int) -> str:
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM

    plaintext = text.encode("utf-8", "strict")
    if not 1 <= len(plaintext) <= 400 or not 1 <= total <= 64 or not 0 <= index < total:
        raise ValueError("Reply speech exceeds its bounded encrypted payload")
    raw = bytearray.fromhex(data)
    if len(raw) < 2 or raw[0] not in {4, 7} or raw[1] != int(interactions.EventKind.REPLY_READY):
        raise ValueError("Reply speech requires a ReplyReady payload")
    domain = b"cody-reply-speech-v1|" + device_id.encode("ascii")
    key = hmac.digest(link_key, domain, "sha256")
    aad = (domain + b"|" + request_id.encode("ascii") + b"|" + str(index).encode("ascii") +
           b"|" + str(total).encode("ascii"))
    iv = secrets.token_bytes(12)
    sealed = AESGCM(key).encrypt(iv, plaintext, aad)
    if raw[0] == 4:
        raw[0] = 5
    raw.extend(index.to_bytes(2, "big"))
    raw.extend(total.to_bytes(2, "big"))
    raw.extend(len(plaintext).to_bytes(2, "big"))
    raw.extend(iv)
    raw.extend(sealed)
    if len(raw) > 1728:
        raise ValueError("Encrypted reply exceeds the EVENT payload envelope")
    return raw.hex()


# address: Socket-observed IP address, or an empty value before fresh observation.
# Raises ValueError for an invalid observed address.
def observation_source(address: str) -> str:
    if not address:
        return "UNOBSERVED"
    return "SIMULATED" if ipaddress.ip_address(address).is_loopback else "LAN"


# values: Ordered lowercase ASCII fields covered by one protocol proof.
def canonical_text(*values: str) -> bytes:
    return "|".join(values).encode("ascii")


# key: Thirty-two byte verifier or link key.
# values: Ordered protocol fields included in the proof.
def make_proof(key: bytes, *values: str) -> str:
    return hmac.new(key, canonical_text(*values), hashlib.sha256).hexdigest()


# code: Normalized six-character code visible on the explicitly selected target display.
# salt_hex: Sixteen-byte session salt encoded as lowercase hexadecimal.
# Raises ValueError for an invalid code or salt.
def derive_verifier(code: str, salt_hex: str) -> bytes:
    normalized = code.strip().upper()
    if CODE_PATTERN.fullmatch(normalized) is None:
        raise ValueError("The Cody code must contain six characters from A-H, J-N, P-Z, or 2-9")
    if HEX_PATTERNS["salt"].fullmatch(salt_hex) is None:
        raise ValueError("The Cody offer contains an invalid salt")
    return hashlib.pbkdf2_hmac(
        "sha256", normalized.encode("ascii"), bytes.fromhex(salt_hex), PBKDF2_ITERATIONS, 32
    )


# message: Printable ASCII CCP1 datagram; named extensions have explicit bounds.
# Raises ValueError for malformed, ambiguous, oversized, or duplicate fields.
def parse_datagram(message: bytes) -> tuple[str, dict[str, str]]:
    limit = (interactions.MAX_EVENT_DATAGRAM_BYTES if message.startswith(b"CCP1|EVENT|") else
             MAX_ACTIVITY_DATAGRAM_BYTES if message.startswith((b"CCP1|ACTIVITY|", b"CCP1|CHATPAGE|")) else
             MAX_TECHNICAL_DATAGRAM_BYTES if message.startswith(b"CCP1|TECH|") else
             MAX_ACCOUNT2_DATAGRAM_BYTES if message.startswith(b"CCP1|ACCOUNT2|") else
             MAX_ACCOUNT_DATAGRAM_BYTES if message.startswith(b"CCP1|ACCOUNT|") else MAX_DATAGRAM_BYTES)
    if not message or len(message) > limit:
        raise ValueError("CCP datagram size rejected")
    try:
        text = message.decode("ascii")
    except UnicodeDecodeError as error:
        raise ValueError("CCP datagram is not printable ASCII") from error
    parts = text.split("|")
    if len(parts) < 2 or parts[0] != PROTOCOL or not parts[1].isupper():
        raise ValueError("CCP datagram header rejected")
    fields: dict[str, str] = {}
    for field in parts[2:]:
        if "=" not in field:
            raise ValueError("CCP datagram field is malformed")
        name, value = field.split("=", 1)
        if not name or not value or name in fields:
            raise ValueError("CCP datagram field is missing or duplicated")
        fields[name] = value
    return parts[1], fields


# kind: Uppercase CCP1 message identity; named extensions have explicit bounds.
# fields: Ordered field names and already validated printable ASCII values.
# Raises ValueError when the encoded datagram exceeds the protocol bound.
def encode_datagram(kind: str, fields: list[tuple[str, str]]) -> bytes:
    text = "|".join([PROTOCOL, kind, *[f"{name}={value}" for name, value in fields]])
    payload = text.encode("ascii")
    limit = (interactions.MAX_EVENT_DATAGRAM_BYTES if kind == "EVENT" else
             MAX_ACTIVITY_DATAGRAM_BYTES if kind in {"ACTIVITY", "INBOX", "CHATPAGE"} else
             MAX_TECHNICAL_DATAGRAM_BYTES if kind == "TECH" else
             MAX_ACCOUNT2_DATAGRAM_BYTES if kind == "ACCOUNT2" else
             MAX_ACCOUNT_DATAGRAM_BYTES if kind == "ACCOUNT" else MAX_DATAGRAM_BYTES)
    if len(payload) > limit:
        raise ValueError("CCP datagram exceeds its fixed bound")
    return payload


# details: A verified optional account projection, or None when it is unavailable.
# now: Current monotonic time for the age of the current projection.
# extended_days: True only for a device requesting the eighth calendar bucket.
# plan: Optional wire identity for a catalog match whose native token exceeds the legacy field.
def account_details_values(details: AccountDetails | None, now: float, *, extended_days: bool = False,
                           plan: str | None = None) -> list[str]:
    if details is None:
        return ["-"] * len(ACCOUNT_DETAILS_FIELDS)
    short = details.short_window
    quarter = details.quarter_tokens
    days = details.daily_tokens if extended_days else details.daily_tokens[-7:]
    anchor = details.usage_anchor if any(value is not None for value in days) else None
    values = [
        short.reset_unix_seconds if short is not None else None,
        short.remaining_bps if short is not None else None,
        details.short_minutes,
        anchor,
        ",".join("-" if value is None else str(value) for value in days) if anchor is not None else None,
        details.streak,
        details.best_streak,
        details.credits,
        details.vouchers,
        plan if plan is not None else details.plan,
        details.messages,
        quarter.series if quarter is not None else None,
        quarter.quarter if quarter is not None else None,
        quarter.tokens if quarter is not None else None,
    ]
    values.append(int((now - details.observed_at) * 1000) if any(value is not None for value in values) else None)
    return ["-" if value is None else str(value) for value in values]


# details: Immutable cached account projection owned by the existing limits reader.
# now: Current monotonic time, compared only with the original rate-limit receipt.
def voucher_values(details: AccountDetails | None, now: float) -> list[str]:
    if (details is None or details.voucher_observed_at is None or details.voucher_series is None
            or not 0 <= now - details.voucher_observed_at < FRESH_SECONDS
            or (details.vouchers is None and details.voucher_expiries is None)):
        return ["-"] * len(VOUCHER_FIELDS)
    expiries = details.voucher_expiries
    if expiries is None:
        expiry_value = "-"
    elif expiries:
        expiry_value = ",".join(str(expiry) for expiry in expiries)
    else:
        expiry_value = "none"
    return [details.voucher_series, "-" if details.vouchers is None else str(details.vouchers),
            expiry_value, str(int((now - details.voucher_observed_at) * 1000))]


# fields: Parsed offer fields.
# address: Source IPv4 address observed by the receiving socket.
# request_id: Exact request identity generated for this discovery pass.
# Raises ValueError when a required field is missing, unexpected, or malformed.
def offer_from_fields(fields: dict[str, str], address: str, request_id: str) -> Offer:
    expected = {"request", "device", "session", "salt", "tag"}
    if set(fields) != expected or fields.get("request") != request_id:
        raise ValueError("CCP offer fields do not match the active request")
    for name in expected:
        if HEX_PATTERNS[name].fullmatch(fields[name]) is None:
            raise ValueError(f"CCP offer field {name!r} is malformed")
    return Offer(
        address=address,
        request_id=fields["request"],
        device_id=fields["device"],
        session_id=fields["session"],
        salt=fields["salt"],
        tag=fields["tag"],
        received_at=time.time(),
    )


# pairs: Persisted JSON object members before dictionary conversion can hide duplicates.
# Raises ValueError when a stored object contains an ambiguous repeated field.
def unique_state_object(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for name, value in pairs:
        if name in result:
            raise ValueError(f"CCP state contains duplicate field {name!r}")
        result[name] = value
    return result


class StateStore:
    # self: Loads or creates the current Windows user's CCP identity and separate candidates.
    # Raises RuntimeError for corrupt, partial, inaccessible, or unprotectable state.
    def __init__(self) -> None:
        self._path = runtime_directory() / "state.json"
        self._pending_path = self._path.with_name("pending-pairings.json")
        self._lock = threading.Lock()
        self.pc_id = ""
        self.records: dict[str, PairingRecord] = {}
        self.pending_records: dict[str, PairingRecord] = {}
        self._load()
        self._load_pending()

    # self: Reads one exact versioned document or creates a genuinely absent identity.
    # Raises RuntimeError for invalid types, versions, identities, records, or filesystem failures.
    def _load(self) -> None:
        try:
            saved_text = self._path.read_text(encoding="utf-8")
        except FileNotFoundError:
            try:
                self._pending_path.stat()
            except FileNotFoundError:
                pass
            except OSError as error:
                raise RuntimeError(f"CCP pending-state presence check failed: {error}") from error
            else:
                raise RuntimeError("CCP active identity is missing while candidate state exists; explicit repair is required")
            # Only a missing file grants first-use identity creation. A read
            # error must leave an existing identity and its keys untouched.
            print("CCP state absent: first use; persist a new PC identity", file=sys.stderr, flush=True)
            self.pc_id = secrets.token_hex(16)
            self._save_locked()
            return
        except (OSError, UnicodeError) as error:
            raise RuntimeError(f"CCP state read failed: {error}") from error
        try:
            document = json.loads(saved_text, object_pairs_hook=unique_state_object)
        except ValueError as error:
            raise RuntimeError(f"CCP state read failed: {error}") from error
        if not isinstance(document, dict) or set(document) != {"version", "pc_id", "records"}:
            raise RuntimeError("CCP state fields are missing or unexpected")
        if type(document["version"]) is not int or document["version"] != 1:
            raise RuntimeError("CCP state version is invalid or unsupported")
        pc_id = document.get("pc_id")
        records = document.get("records")
        if not isinstance(pc_id, str) or HEX_PATTERNS["pc"].fullmatch(pc_id) is None:
            raise RuntimeError("CCP state contains an invalid PC identity")
        if not isinstance(records, list):
            raise RuntimeError("CCP state records are not a list")
        loaded: dict[str, PairingRecord] = {}
        for item in records:
            expected_fields = {"device_id", "protected_link_key", "paired_at"}
            if not isinstance(item, dict) or set(item) != expected_fields:
                raise RuntimeError("CCP state contains a malformed pairing record")
            device_id = item["device_id"]
            protected_link_key = item["protected_link_key"]
            paired_at = item["paired_at"]
            # A UTC epoch must be finite and representable through year 9999;
            # the same range check rejects NaN/infinity without substitution.
            if (
                not isinstance(device_id, str)
                or not isinstance(protected_link_key, str)
                or not isinstance(paired_at, (int, float))
                or isinstance(paired_at, bool)
                or not 0 < paired_at <= 253402300799
            ):
                raise RuntimeError("CCP state contains invalid pairing record values")
            record = PairingRecord(device_id, protected_link_key, float(paired_at))
            if HEX_PATTERNS["device"].fullmatch(record.device_id) is None:
                raise RuntimeError("CCP state contains an invalid device identity")
            if record.device_id in loaded or not record.protected_link_key:
                raise RuntimeError("CCP state contains a duplicate or incomplete pairing record")
            unprotect_secret(record.protected_link_key)
            loaded[record.device_id] = record
        self.pc_id = pc_id
        self.records = loaded

    # self: Existing PC identity owner; pending records never replace the active state file.
    # Raises RuntimeError for corrupt, mismatched, unreadable or unprotectable candidate state.
    def _load_pending(self) -> None:
        try:
            raw = self._pending_path.read_text(encoding="utf-8")
        except FileNotFoundError:
            print("CCP pending store absent: persist an empty first-use candidate set", file=sys.stderr, flush=True)
            self._save_pending_locked()
            return
        except (OSError, UnicodeError) as error:
            raise RuntimeError(f"CCP pending state read failed: {error}") from error
        try:
            document = json.loads(raw, object_pairs_hook=unique_state_object)
        except ValueError as error:
            raise RuntimeError(f"CCP pending state decode failed: {error}") from error
        if (not isinstance(document, dict) or set(document) != {"version", "pc_id", "records"} or
                type(document["version"]) is not int or document["version"] != 1 or
                document["pc_id"] != self.pc_id or not isinstance(document["records"], list)):
            raise RuntimeError("CCP pending state identity/version/fields are invalid")
        loaded: dict[str, PairingRecord] = {}
        for item in document["records"]:
            if not isinstance(item, dict) or set(item) != {"device_id", "protected_link_key", "paired_at"}:
                raise RuntimeError("CCP pending pairing record is malformed")
            device, protected, paired_at = item["device_id"], item["protected_link_key"], item["paired_at"]
            if (not isinstance(device, str) or HEX_PATTERNS["device"].fullmatch(device) is None or device in loaded or
                    not isinstance(protected, str) or not protected or type(paired_at) not in (int, float) or
                    not 0 < paired_at <= 253402300799):
                raise RuntimeError("CCP pending pairing values are invalid")
            if len(unprotect_secret(protected)) != 32:
                raise RuntimeError("CCP pending key length is invalid")
            loaded[device] = PairingRecord(device, protected, float(paired_at))
        self.pending_records = loaded

    # self: Sole current-user owner of active and candidate relationship files.
    # path: One of the two private state documents.
    # records: Complete current identity map, already validated and DPAPI protected.
    # Raises RuntimeError for directory, write, flush, permission or atomic-replacement failure.
    def _write_records_locked(self, path: Path, records: dict[str, PairingRecord]) -> None:
        document = {
            "version": 1,
            "pc_id": self.pc_id,
            "records": [
                {
                    "device_id": record.device_id,
                    "protected_link_key": record.protected_link_key,
                    "paired_at": record.paired_at,
                }
                for record in sorted(records.values(), key=lambda value: value.device_id)
            ],
        }
        try:
            path.parent.mkdir(parents=True, exist_ok=True)
            temporary = path.with_suffix(".tmp")
            with temporary.open("w", encoding="utf-8") as output:
                output.write(json.dumps(document, indent=2) + "\n")
                output.flush()
                os.fsync(output.fileno())
            os.chmod(temporary, 0o600)
            os.replace(temporary, path)
        except OSError as error:
            raise RuntimeError(f"CCP state write failed: {error}") from error

    # self: Locked active-state owner; its versioned schema remains unchanged.
    # Raises RuntimeError for the original persistence failure.
    def _save_locked(self) -> None:
        self._write_records_locked(self._path, self.records)

    # self: Locked candidate-state owner; active associations remain untouched.
    # Raises RuntimeError for the original persistence failure.
    def _save_pending_locked(self) -> None:
        self._write_records_locked(self._pending_path, self.pending_records)

    # self: PC state owner checking an explicit new commissioning request before PAIR is sent.
    # device_id: Exact cryptographically selected offer identity.
    # replace_pending: Explicit permission to supersede an unresolved candidate, never inferred from a timeout.
    # Raises ValueError if an unresolved candidate would be discarded implicitly.
    def admit_pairing(self, device_id: str, replace_pending: bool) -> None:
        if type(replace_pending) is not bool:
            raise ValueError("replace_pending must be a boolean")
        with self._lock:
            if device_id in self.pending_records and not replace_pending:
                raise ValueError("CCP has an unresolved pairing candidate; resume Cody or explicitly replace that candidate with a new visible code")

    # self: Candidate owner; the previous active key remains available to Cancel recovery.
    # device_id: Exact offer identity selected by the visible display code.
    # link_key: Candidate key protected before persistence.
    # address: Socket-observed address for non-secret status.
    # replace_pending: Explicitly admitted replacement of an unresolved candidate.
    # Raises ValueError or RuntimeError without silently replacing an ambiguous candidate.
    def stage_pairing(self, device_id: str, link_key: bytes, address: str, replace_pending: bool = False) -> None:
        self.admit_pairing(device_id, replace_pending)
        protected = protect_secret(link_key, f"CCP candidate key for Cody {device_id}")
        with self._lock:
            previous = self.pending_records.get(device_id)
            if previous is not None and not replace_pending:
                raise ValueError("CCP candidate changed before persistence")
            self.pending_records[device_id] = PairingRecord(device_id, protected, time.time(), last_address=address)
            try:
                self._save_pending_locked()
            except RuntimeError:
                if previous is None:
                    self.pending_records.pop(device_id, None)
                else:
                    self.pending_records[device_id] = previous
                raise

    # self: Locked active/candidate owner exposing keys only to the authenticated responder.
    # device_id: Socket-provided identity, accepted only if already retained.
    # Raises RuntimeError for DPAPI failure; neither secret is returned through public status.
    def retained_keys(self, device_id: str) -> RetainedKeys:
        with self._lock:
            active, pending = self.records.get(device_id), self.pending_records.get(device_id)
            return RetainedKeys(unprotect_secret(active.protected_link_key) if active else None,
                                unprotect_secret(pending.protected_link_key) if pending else None)

    # self: Two-file transaction owner; new-key ACTIVE/COMMITTED proves candidate commit.
    # device_id: Exact authenticated device identity.
    # key: Device-confirmed key, either the new candidate or the previous active association.
    # expected_pending: Candidate present when the challenge/exchange began; rejects stale confirmations.
    # Raises ValueError for stale proofs, or RuntimeError for persistence failures.
    def confirm_device_choice(self, device_id: str, key: bytes, expected_pending: bytes | None) -> None:
        with self._lock:
            pending = self.pending_records.get(device_id)
            active = self.records.get(device_id)
            active_key = unprotect_secret(active.protected_link_key) if active else None
            if pending is None:
                if active_key is None or not hmac.compare_digest(active_key, key):
                    raise ValueError("CCP commit has no matching retained association")
                return
            pending_key = unprotect_secret(pending.protected_link_key)
            if expected_pending is None or not hmac.compare_digest(expected_pending, pending_key):
                raise ValueError("CCP commit belongs to a superseded candidate")
            if hmac.compare_digest(pending_key, key):
                self.records[device_id] = pending
                try:
                    self._save_locked()
                except RuntimeError:
                    if active is None:
                        self.records.pop(device_id, None)
                    else:
                        self.records[device_id] = active
                    raise
            elif active_key is None or not hmac.compare_digest(active_key, key):
                raise ValueError("CCP commit key differs from both retained associations")
            else:
                # The previous key keeps working after Cancel, but its recorded
                # FIND/COMMITTED messages could be replayed. They cannot authorize
                # destruction of a newer candidate; only explicit replacement can.
                return
            # A reset between active save and pending removal is recoverable:
            # both files name the same proven key, and a later COMMITTED retries cleanup.
            self.pending_records.pop(device_id)
            try:
                self._save_pending_locked()
            except RuntimeError:
                self.pending_records[device_id] = pending
                raise
            print("CCP device-confirmed pairing transaction completed", file=sys.stderr, flush=True)

    # device_id: Stable device identity confirmed by the pairing response.
    # link_key: Newly derived link key, protected before any state replacement.
    # address: Source IPv4 address of the confirmed device.
    # Raises RuntimeError when protection or atomic persistence fails.
    def remember_pairing(self, device_id: str, link_key: bytes, address: str) -> None:
        protected = protect_secret(link_key, f"CCP link key for Cody {device_id}")
        with self._lock:
            previous = self.records.get(device_id)
            # Persistence and ACTIVE confirm commissioning, not renewable
            # presence. Only an authenticated FIND/READY exchange marks seen.
            record = PairingRecord(device_id, protected, time.time(), last_address=address)
            self.records[device_id] = record
            try:
                self._save_locked()
            except RuntimeError:
                if previous is None:
                    self.records.pop(device_id, None)
                else:
                    self.records[device_id] = previous
                raise

    # device_id: Stable device identity requested by an authenticated FIND packet.
    # Returns None when this PC has no retained relationship with that device.
    # Raises RuntimeError when Windows cannot unprotect the stored key.
    def link_key(self, device_id: str) -> bytes | None:
        with self._lock:
            record = self.records.get(device_id)
            if record is None:
                return None
            return unprotect_secret(record.protected_link_key)

    # device_id: Socket-observed ID with an already active retained association.
    # Raises RuntimeError for credential owner readback failure.
    def state_active_key(self, device_id: str) -> tuple[bytes, str] | None:
        with self._lock:
            record = self.records.get(device_id)
            if record is None:
                return None
            stamp = record.protected_link_key
            return unprotect_secret(stamp), stamp

    # device_id: Active retained device whose transient session may still be valid.
    # stamp: Opaque identity of the protected key used by that session.
    def state_active_matches(self, device_id: str, stamp: str) -> bool:
        with self._lock:
            record = self.records.get(device_id)
            return record is not None and hmac.compare_digest(record.protected_link_key, stamp)

    # device_id: Active peer that just committed bootstrap or answered a fresh probe.
    # address: Exact observed endpoint address.
    # stamp: Protected-key identity from that peer's authenticated state session.
    def mark_state_seen(self, device_id: str, address: str, stamp: str) -> None:
        with self._lock:
            record = self.records.get(device_id)
            if record is None or not hmac.compare_digest(record.protected_link_key, stamp):
                return
            record.last_seen_at = time.time()
            record.last_seen_monotonic = time.monotonic()
            record.last_address = address

    # device_id: Active peer that owns the original state session.
    # stamp: Exact protected-key identity used by the session.
    # listener: Existing exclusive CCP UDP socket.
    # payload: Encoded and signed state packet.
    # endpoint: Socket-observed endpoint bound during authentication.
    # Raises ValueError for a revoked association or OSError on send failure.
    def send_bound_state(self, device_id: str, stamp: str, listener: socket.socket,
                         payload: bytes, endpoint: tuple[str, int]) -> int:
        # Key rotation and retirement serialize with the last send under the
        # old association. No metadata leaves after a revocation is admitted.
        with self._lock:
            record = self.records.get(device_id)
            if record is None or not hmac.compare_digest(record.protected_link_key, stamp):
                raise ValueError("CCP state active association changed")
            return listener.sendto(payload, endpoint)

    # self: Current active/candidate owner retaining presence observations in memory only.
    # device_id: Stable identity that produced a verified liveness request.
    # address: Current source IPv4 address, used for status only and never as identity.
    def mark_seen(self, device_id: str, address: str) -> None:
        with self._lock:
            for record in (self.records.get(device_id), self.pending_records.get(device_id)):
                if record is None:
                    continue
                record.last_seen_at = time.time()
                record.last_seen_monotonic = time.monotonic()
                record.last_address = address

    # self: State owner returning a bounded non-secret copy for MCP results.
    def public_status(self) -> list[dict[str, Any]]:
        with self._lock:
            # Wall time is retained for display; clock corrections cannot
            # extend or prematurely expire the authenticated liveness lease.
            now = time.monotonic()
            observed = {**self.records, **self.pending_records}
            return [
                {
                    "device_id": record.device_id,
                    "paired_at": record.paired_at,
                    "last_seen_at": record.last_seen_at,
                    "last_address": record.last_address or None,
                    "source": observation_source(record.last_address),
                    "pairing_pending": record.device_id in self.pending_records,
                    "retained_pairing": record.device_id in self.records,
                    "connected": (
                        record.last_seen_monotonic is not None
                        and 0 <= now - record.last_seen_monotonic <= LIVENESS_TIMEOUT_SECONDS
                    ),
                }
                for record in sorted(observed.values(), key=lambda value: value.device_id)
            ]


# No parameters: acquires the one lifetime UDP listener before any identity read/write.
# Raises OSError when exclusive ownership of UDP port 42118 cannot be acquired.
def open_companion_listener() -> socket.socket:
    listener = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        # One PC identity has one liveness owner on both supported platforms.
        configure_exclusive_socket(listener)
        listener.bind(("", PLUGIN_PORT))
        listener.settimeout(0.05)
    except BaseException:
        try:
            listener.close()
        except OSError as cleanup_error:
            print(f"CCP listener cleanup failed: {cleanup_error}", file=sys.stderr, flush=True)
        raise
    return listener


class CompanionResponder:
    # self: Sole UDP responder with a bounded transient commit-challenge cache.
    # state: Persistent PC/device relationships shared with pairing tool calls.
    # listener: Exclusively bound socket transferred by the service after state loads.
    # activity: Volatile user-prompt context owned by this broker.
    # requests: Separate volatile request owner; an activity snapshot cannot answer or replace a question.
    # subscriptions: Public subscription catalog owned by the exclusive runtime broker.
    def __init__(self, state: StateStore, listener: socket.socket, activity: ActivityStore,
                 requests: interactions.InteractionStore | None = None,
                 subscriptions: SubscriptionCatalog | None = None) -> None:
        self._state = state
        self._activity = activity
        self._requests = requests if requests is not None else interactions.InteractionStore()
        self._stop = threading.Event()
        self._socket = listener
        self._receive_error: OSError | None = None
        self._admission = DatagramAdmission()
        self._rejections = RejectionReporter()
        activity.state_registry.attach_questions(self._requests)
        self._state_wire = state_wire.StateResponder(
            state.pc_id, state.state_active_key, state.state_active_matches,
            self._send_state_packet, activity.state_registry, state.mark_state_seen, self._requests,
        )
        self._commit_challenges: dict[tuple[str, str, int], CommitChallenge] = {}
        self._event_peers: dict[str, EventPeer] = {}
        self._projection_peers: dict[str, ProjectionFlight] = {}
        self._projection_lock = threading.Lock()
        self._event_lock = threading.Lock()
        self.app_presence = AppPresence()
        self._account_usage = AccountUsageReader()
        self._subscriptions = subscriptions
        self._app_peers: dict[str, EventPeer] = {}
        self._app_sequence = 0
        self._last_app_presence: tuple[str, str] | None = None
        self.app_presence_error: Exception | None = None
        self._resets = reset.ResetRequests()
        self._debug_peers: dict[str, EventPeer] = {}
        self._debug_requests: dict[str, dict[str, Any]] = {}
        self._debug_used_nonce: dict[str, str] = {}
        self.clock = clock.ClockRequests(self, sys.modules[__name__])
        self.names = preferred_name.NameRequests(self, sys.modules[__name__])
        self.animations = animation.AnimationRequests(self, sys.modules[__name__])
        self._thread = threading.Thread(target=self._run, name="CCP-responder", daemon=True)
        self.audio = voice_input.VoiceInputServer(self)

    # No parameters: starts exactly one background authenticated liveness responder.
    def start(self) -> None:
        self._thread.start()
        self.audio.start()

    # No parameters: requests shutdown and closes the owned socket after the worker exits.
    # Raises RuntimeError if the worker still owns the socket after the shutdown deadline.
    # Raises OSError if socket closure fails.
    def close(self) -> None:
        try:
            self.audio.close()
        finally:
            try:
                self._account_usage.close()
            finally:
                # Optional metadata failures must still retire the socket owner.
                self._stop.set()
                self._thread.join(timeout=1.0)
                if self._thread.is_alive():
                    raise RuntimeError("CCP responder did not stop before the shutdown deadline")
                self._socket.close()

    # No parameters: requires the lifetime listener to remain alive for every tool operation.
    # Raises the original receive OSError or RuntimeError for an unexpectedly stopped worker.
    def require_running(self) -> None:
        if self._receive_error is not None:
            raise self._receive_error
        if not self._thread.is_alive():
            raise RuntimeError("CCP responder is not running")

    # self: Sole responder preserving log failures in its structured failure state.
    # operation: Static non-secret receive operation.
    # reason: Bounded diagnostic cause; never credentials or incoming packet contents.
    # Records original log I/O failures for require_running instead of losing the worker's cause.
    def _report_rejection(self, operation: str, reason: str) -> None:
        try:
            self._rejections.reject(operation, reason)
        except OSError as error:
            self._receive_error = error
            self._stop.set()

    # payload: Signed state UDP datagram.
    # endpoint: Observed endpoint bound by the state handshake.
    # device_id: Stable peer identity from the authenticated state session.
    # stamp: Protected active-key identity for the session.
    # Raises ValueError or OSError for key retirement or UDP failure.
    def _send_state_packet(self, payload: bytes, endpoint: tuple[str, int],
                           device_id: str, stamp: str) -> int:
        return self._state.send_bound_state(device_id, stamp, self._socket, payload, endpoint)

    # self: Sole socket worker serving state transfers and ancillary CCP commands.
    def _run(self) -> None:
        while not self._stop.is_set():
            try:
                self._state_wire.tick(time.monotonic())
                self._flush_deferred_events()
                self._retry_projections(time.monotonic())
            except (OSError, RuntimeError, ValueError) as error:
                self._report_rejection("state transfer", str(error))
            try:
                payload, source = self._socket.recvfrom(state_wire.MAX_PACKET + 1)
            except socket.timeout:
                continue
            except OSError as error:
                # Winsock reports truncated oversized UDP datagrams as WSAEMSGSIZE.
                if getattr(error, "winerror", None) == 10040:
                    self._report_rejection("UDP ingress", "datagram exceeds its receive bound")
                    continue
                if not self._stop.is_set():
                    self._receive_error = error
                    print(f"CCP UDP receive failed: {error}", file=sys.stderr, flush=True)
                return
            try:
                liveness = (len(payload) <= MAX_DATAGRAM_BYTES
                            and payload.startswith((b"CCP1|FIND|", b"CCP1|COMMITTED|")))
                if not self._admission.admit(source[0], liveness_port=source[1] if liveness else None):
                    self._report_rejection("UDP ingress", "packet budget exhausted "
                                           f"liveness_drops={self._admission.liveness_drops} "
                                           f"other_drops={self._admission.other_drops} "
                                           f"liveness_reserved={self._admission.liveness_reserved}")
                    continue
                self._handle_datagram(payload, source)
            except (OSError, RuntimeError, ValueError) as error:
                self._report_rejection("presence message", str(error))

    # self: Authenticated responder; retained candidate keys are never promoted from FIND alone.
    # payload: Candidate CCP state or ancillary datagram.
    # source: Observed UDP source address and port.
    # Raises ValueError, RuntimeError, or OSError for rejected identity, proof, state, or send failures.
    def _handle_datagram(self, payload: bytes, source: tuple[str, int]) -> None:
        if payload.startswith((state_wire.BOOTSTRAP_MAGIC, state_wire.STATE_MAGIC)):
            self._state_wire.handle(payload, source)
            return
        kind, fields = parse_datagram(payload)
        if kind == "COMMITTED":
            self._accept_committed(fields, source)
            return
        if kind == "REPLY":
            self._accept_reply(fields, source)
            return
        if kind == "PROJACK":
            self._accept_projection_receipt(fields, source)
            return
        if kind == "EVENTACK":
            self._accept_event_ack(fields, source)
            return
        if kind in {"RESETACK", "FACTORYRESETACK"}:
            operation = reset.ResetOperation.RESTART if kind == "RESETACK" else reset.ResetOperation.FACTORY_RESET
            self._accept_reset_ack(fields, source, operation)
            return
        if kind == "DEBUGACK":
            self._accept_debug_ack(fields, source)
            return
        if kind == "DEBUGCAP":
            self._accept_debug_capability(fields, source)
            return
        if kind == "ANIMCAP":
            self.animations.accept_capability(fields, source)
            return
        if kind == "ANIMACK":
            self.animations.accept_ack(fields, source)
            return
        if kind == "CLOCKCAP":
            self.clock.accept_capability(fields, source)
            return
        if kind == "CLOCKACK":
            self.clock.accept_ack(fields, source)
            return
        if kind == "TIMEREQ":
            self.clock.accept_time_request(fields, source)
            return
        if kind == "NAMECAP":
            self.names.accept_capability(fields, source)
            return
        if kind == "NAMEACK":
            self.names.accept_ack(fields, source)
            return
        if kind == "APPCAP":
            self._accept_app_capability(fields, source)
            return
        if kind == "CHATCAP":
            self._accept_chat_page(fields, source)
            return
        if kind == "INBOXCAP":
            self._accept_inbox_capability(fields, source)
            return
        if kind == "PCALERTCAP":
            self._accept_pc_alert_capability(fields, source)
            return
        if kind in {"ALLOWANCECAP", "ALLOWANCECAP2", "ALLOWANCECAP3"}:
            self._accept_allowance_capability(fields, source, version=kind[-1] if kind != "ALLOWANCECAP" else "1")
            return
        if kind == "VOUCHERCAP":
            self._accept_allowance_capability(fields, source, version="4")
            return
        if kind != "FIND":
            return
        field_names = set(fields)
        presence_fields = {"device", "pc", "nonce", "proof"}
        activity_fields = presence_fields | {"activity"}
        event_fields = activity_fields | {"events", "current", "state", "event_select"}
        speech_fields = event_fields | {"speech", "speech_ack"}
        with_profile = field_names == speech_fields | {"profile"}
        if with_profile and (fields["profile"] not in {"1", "2"} or observation_source(source[0]) != "LAN"):
            raise ValueError("Unsupported CCP device profile")
        with_speech = with_profile or field_names == speech_fields
        with_events = with_speech or field_names == event_fields
        with_activity = with_events or field_names == activity_fields
        if not with_activity and field_names != presence_fields:
            raise ValueError("CCP FIND has unexpected or missing fields")
        if with_activity and fields["activity"] != "5":
            raise ValueError("Unsupported CCP activity capability; update the peer to activity=5")
        if with_events:
            if with_speech and fields["speech"] not in {"0", "1"}:
                raise ValueError("CCP speech capability is invalid")
            if with_speech and (not re.fullmatch(r"(?:-|[0-9a-f]{32}:(?:0|[1-9][0-9]?))", fields["speech_ack"]) or
                                fields["speech"] == "0" and fields["speech_ack"] != "-"):
                raise ValueError("CCP speech acknowledgement is invalid")
            if fields["events"] != "3":
                raise ValueError("Unsupported CCP events capability")
            if (interactions.IDENTITY.fullmatch(fields["current"]) is None
                    or fields["state"] not in interactions.DEVICE_STATES | {"parked"}
                    or (fields["current"] == "0" * 32) != (fields["state"] == "none")):
                raise ValueError("CCP FIND question observation is incoherent")
            if (interactions.IDENTITY.fullmatch(fields["event_select"]) is None or
                    (fields["event_select"] != "0" * 32 and fields["state"] not in {"none", "pending"})):
                raise ValueError("CCP FIND pending-question selection is incoherent")
        for name in ("device", "pc", "nonce", "proof"):
            if HEX_PATTERNS[name].fullmatch(fields[name]) is None:
                raise ValueError(f"CCP FIND field {name!r} is malformed")
        if fields["pc"] != self._state.pc_id:
            return
        retained = self._state.retained_keys(fields["device"])
        if retained.active is None and retained.pending is None:
            return
        link_key = None
        for candidate in (retained.pending, retained.active):
            if candidate is None:
                continue
            domain = "find"
            if with_activity:
                domain = ("find-events-activity-speech-v1" if with_speech else
                          "find-events-activity-v6" if with_events else "find-activity-v5")
            values = [fields["device"], fields["pc"], fields["nonce"]]
            if with_events:
                values.extend((fields["current"], fields["state"], fields["event_select"]))
                if with_speech:
                    values.extend((fields["speech"], fields["speech_ack"]))
            if with_profile:
                domain = "find-profile-v" + fields["profile"]
                values.append(fields["profile"])
            expected = make_proof(candidate, domain, *values)
            if hmac.compare_digest(expected, fields["proof"]):
                link_key = candidate
                break
        if link_key is None:
            raise ValueError("CCP FIND proof does not match the retained identity")
        # FIND is a request for a fresh endpoint-bound challenge, not proof of current presence.
        now = time.monotonic()
        self._commit_challenges = {identity: value for identity, value in self._commit_challenges.items()
                                   if 0 <= now - value.observed_at <= CHALLENGE_TIMEOUT_SECONDS}
        identity = (fields["device"], source[0], source[1])
        challenge = self._commit_challenges.get(identity)
        if challenge is None or challenge.nonce != fields["nonce"] or challenge.find_fields != fields:
            if len(self._commit_challenges) >= 128 and identity not in self._commit_challenges:
                raise ValueError("CCP endpoint challenge registry is full")
            challenge = CommitChallenge(fields["nonce"], link_key, retained.pending, source, now,
                                        secrets.token_hex(16), dict(fields))
            self._commit_challenges[identity] = challenge
        names = ("device", "pc", "nonce", "challenge", "address", "port")
        values = [fields["device"], fields["pc"], fields["nonce"], challenge.challenge,
                  source[0], str(source[1])]
        response = encode_datagram("READY", list(zip(names, values))
                                   + [("proof", make_proof(link_key, "ready-v2", *values))])
        self._socket.sendto(response, source)

    # self: Sole responder exposing current data only after fresh endpoint proof of possession.
    # challenge: One consumed READY challenge containing the verified original FIND capabilities.
    # Raises OSError, RuntimeError or ValueError for projection, queue or send failures.
    def _send_confirmed_projection(self, challenge: CommitChallenge) -> None:
        fields = challenge.find_fields
        source = challenge.source
        link_key = challenge.key
        retained = self._state.retained_keys(fields["device"])
        with_events = "events" in fields
        with_activity = "activity" in fields
        now = time.monotonic()
        self._state.mark_seen(fields["device"], source[0])
        if with_activity:
            activity, technical = self._activity.snapshot_bundle()
            # Current activity=5 always publishes the complete title/description contract.
            # The paired TECH packet comes from the same locked source projection.
            activity_fields = [
                ("device", fields["device"]),
                ("pc", fields["pc"]),
                ("nonce", fields["nonce"]),
                ("chat", activity["chat"]),
                ("revision", activity["revision"]),
                ("phase", activity["phase"]),
                ("project", activity["project"] or "-"),
                ("description", activity["description"] or "-"),
                ("branch", activity["branch"] or "-"),
                ("title", activity["title"]),
                ("titlestate", activity["titlestate"]),
                ("titleage", activity["titleage"]),
            ]
            activity_values = [value for _, value in activity_fields]
            activity_proof = make_proof(link_key, "activity-v3", *activity_values)
            activity_payload = encode_datagram("ACTIVITY", activity_fields + [("proof", activity_proof)])

            technical_fields = {
                "device": fields["device"],
                "pc": fields["pc"],
                "nonce": fields["nonce"],
                **technical,
            }
            technical_values = [technical_fields[name] for name in TECHNICAL_FIELDS]
            technical_proof = make_proof(link_key, "technical-v2", *technical_values)
            technical_payload = encode_datagram(
                "TECH", list(zip(TECHNICAL_FIELDS, technical_values)) + [("proof", technical_proof)]
            )
            parts = {}
            for part, payload, tag in (("activity", activity_payload, activity_proof),
                                       ("tech", technical_payload, technical_proof)):
                receipt = make_proof(link_key, "projection-ack-v1", fields["device"], fields["pc"],
                                     fields["nonce"], part, tag)
                parts[part] = ProjectionPacket(payload, receipt)
            self._start_projection(challenge, activity["chat"], activity["revision"], parts)
        else:
            # A current handshake without activity withdraws delivery permission for the old poll.
            with self._projection_lock:
                self._projection_peers.pop(fields["device"], None)
        if with_events and retained.active is not None and hmac.compare_digest(link_key, retained.active):
            # The old active link remains usable during commissioning. A candidate
            # receives interactions only after COMMITTED proves durable promotion.
            association = hashlib.sha256(link_key).hexdigest()
            if fields["state"] == "parked":
                self._requests.park_presentation(fields["device"], association, fields["current"])
                fields = {**fields, "current": interactions.ZERO_TICKET, "state": "none"}
            profile = challenge.profile
            supports_alert = profile is not None and profile["companion"] == "1"
            defer = profile is None and self._requests.should_defer_pc_alert(fields["device"], association,
                fields["current"], fields["state"], fields["event_select"])
            with self._event_lock:
                self._event_peers = {identity: peer for identity, peer in self._event_peers.items()
                                     if 0 <= now - peer.observed_at <= LIVENESS_TIMEOUT_SECONDS}
                if len(self._event_peers) >= 128 and fields["device"] not in self._event_peers:
                    raise ValueError("CCP authenticated event peer cache is full")
                previous = self._event_peers.get(fields["device"])
                recent = ()
                if (previous is not None and previous.source == source
                        and hmac.compare_digest(previous.key, link_key)):
                    recent = previous.rotate_audio_nonce(fields["nonce"], now)
                self._event_peers[fields["device"]] = EventPeer(fields["nonce"], link_key, source, now, recent,
                    fields.get("speech") == "1", dict(fields), pc_alert_capable=supports_alert, event_due=now + PC_ALERT_CAPABILITY_WAIT_SECONDS if defer else 0.0)
                self._debug_peers = {identity: peer for identity, peer in self._debug_peers.items()
                                     if 0 <= now - peer.observed_at <= LIVENESS_TIMEOUT_SECONDS}
            for version, capability in challenge.counter_requests:
                self._accept_allowance_capability(capability, source, version=version)
            if fields.get("speech") != "1":
                self._requests.clear_reply_speech(fields["device"], association)
            elif fields.get("speech_ack", "-") != "-":
                reply_id, segment = fields["speech_ack"].split(":", 1)
                self._requests.acknowledge_reply_speech(fields["device"], association, reply_id, int(segment))
            if profile is not None:
                self._apply_confirmed_profile(fields["device"], profile)
            elif not defer:
                self._send_event_projection(fields["device"], supports_pc_alert=False)
            request = self._resets.claim(fields["device"], hashlib.sha256(link_key).hexdigest(),
                                         fields["nonce"], source)
            if request is not None:
                # This request is already marked sent: even a socket error has
                # an ambiguous outcome and must never cause an automatic retry.
                kind, _, domain, _ = reset.COMMANDS[request.operation]
                values = [fields["device"], fields["pc"], fields["nonce"], request.request_id, reset.CONFIRMATION_CODE]
                try:
                    payload = encode_datagram(kind, list(zip(("device", "pc", "nonce", "id", "code"), values))
                                              + [("proof", make_proof(link_key, domain, *values))])
                    self._socket.sendto(payload, source)
                except (OSError, ValueError, RuntimeError) as error:
                    self._resets.fail_send(request.request_id, error)
                    raise

    # challenge: Endpoint authenticated for this heartbeat.
    # chat: Identity projected by both immutable payloads, including the empty sentinel.
    # revision: Activity revision from the same locked observation as TECH.
    # parts: Signed datagrams in ACTIVITY then TECH order, each with its expected device receipt.
    # A failed initial send is recorded per packet and leaves its retry scheduled.
    def _start_projection(self, challenge: CommitChallenge, chat: str, revision: str,
                          parts: dict[str, ProjectionPacket]) -> None:
        device = challenge.find_fields["device"]
        now = time.monotonic()
        with self._projection_lock:
            previous = self._projection_peers.get(device)
            same_peer = (previous is not None and previous.source == challenge.source
                         and hmac.compare_digest(previous.key, challenge.key)
                         and 0 <= now - previous.created < LIVENESS_TIMEOUT_SECONDS)
            if same_peer and previous.nonce == challenge.nonce:
                return
            capable = challenge.projection_capable or bool(same_peer and previous.capable)
            self._projection_peers[device] = ProjectionFlight(challenge.nonce, challenge.key, challenge.source,
                now, capable, challenge.counter_capable, chat, revision, parts)
            for packet in parts.values():
                packet.retry_at = now + PROJECTION_RETRY_SECONDS
                self._send_initial_projection(packet, challenge.source)

    # packet: Immutable publication registered in the retry window.
    # endpoint: Confirmed UDP peer for this heartbeat.
    # A failed first send consumes an attempt. Other parts and EventPeer setup remain independent.
    def _send_initial_projection(self, packet: ProjectionPacket, endpoint: tuple[str, int]) -> None:
        packet.attempts += 1
        try:
            self._socket.sendto(packet.payload, endpoint)
        except OSError as error:
            self._report_rejection("initial projection send", str(error))

    # fields: Signed device receipt for one exact published packet or its opt-in capability.
    # source: Must match the current authenticated UDP endpoint including port.
    # Raises ValueError on stale, retired, malformed or unauthenticated receipts.
    def _accept_projection_receipt(self, fields: dict[str, str], source: tuple[str, int]) -> None:
        if (set(fields) != {"device", "pc", "nonce", "part", "proof"} or fields["pc"] != self._state.pc_id
                or any(HEX_PATTERNS[name].fullmatch(fields[name]) is None
                       for name in ("device", "pc", "nonce", "proof"))
                or fields["part"] not in {"ready", "ready2", "activity", "tech"} | COUNTER_PARTS):
            raise ValueError("CCP projection receipt fields are invalid")
        device, part = fields["device"], fields["part"]
        now = time.monotonic()
        # UDP may reorder the optional capability ahead of COMMITTED. Retain the hint on the challenge
        # only; it cannot authorize any outbound projection or an applied receipt before confirmation.
        identity = (device, source[0], source[1])
        challenge = self._commit_challenges.get(identity)
        readiness = part in {"ready", "ready2"}
        if (readiness and challenge is not None and challenge.nonce == fields["nonce"]
                and 0 <= now - challenge.observed_at <= CHALLENGE_TIMEOUT_SECONDS):
            expected = make_proof(challenge.key, "projection-ack-v1", device, fields["pc"],
                                  fields["nonce"], part, "-")
            if not hmac.compare_digest(expected, fields["proof"]):
                raise ValueError("CCP projection capability authentication failed")
            self._commit_challenges[identity] = replace(challenge, projection_capable=True,
                counter_capable=challenge.counter_capable or part == "ready2")
            return
        with self._projection_lock:
            peer = self._projection_peers.get(device)
            if (peer is None or source != peer.source or peer.nonce != fields["nonce"]
                    or not 0 <= now - peer.created < LIVENESS_TIMEOUT_SECONDS):
                raise ValueError("CCP projection receipt has no current delivery")
            if readiness:
                expected = make_proof(peer.key, "projection-ack-v1", device, fields["pc"], peer.nonce, part, "-")
            else:
                packet = peer.parts.get(part)
                if packet is None or not packet.attempts:
                    raise ValueError("CCP projection receipt precedes its publication")
                expected = packet.expected_receipt
            if not hmac.compare_digest(expected, fields["proof"]):
                raise ValueError("CCP projection receipt authentication failed")
            active = self._state.retained_keys(device).active
            if active is None or not hmac.compare_digest(active, peer.key):
                raise ValueError("CCP projection receipt association was retired")
            peer.capable = True
            if part == "ready2" or part in COUNTER_PARTS:
                peer.counter_capable = True
            if not readiness:
                packet.applied = True

    # now: Monotonic socket-worker time; a fresh handshake supersedes the previous pair.
    # Raises OSError on an ambiguous UDP failure after charging the attempt.
    def _retry_projections(self, now: float) -> None:
        with self._projection_lock:
            for device, peer in list(self._projection_peers.items()):
                if not 0 <= now - peer.created < LIVENESS_TIMEOUT_SECONDS:
                    del self._projection_peers[device]
                    continue
                if not peer.capable:
                    continue
                due = [packet for name, packet in peer.parts.items()
                       if not packet.applied and packet.attempts < MAX_PROJECTION_SENDS and now >= packet.retry_at
                       and (name not in COUNTER_PARTS or peer.counter_capable)]
                if not due:
                    continue
                active = self._state.state_active_key(device)
                if active is None or not hmac.compare_digest(active[0], peer.key):
                    del self._projection_peers[device]
                    continue
                for packet in due:
                    packet.retry_at = now + PROJECTION_RETRY_SECONDS
                    packet.attempts += 1
                    self._send_state_packet(packet.payload, peer.source, device, active[1])

    # device: Retained identity whose latest heartbeat is being reported.
    # Returns snapshot-owner acknowledgement only. A receipt cannot prove display scanout.
    def projection_delivery(self, device: str) -> dict[str, Any]:
        with self._projection_lock:
            peer = self._projection_peers.get(device)
            if peer is None or not 0 <= time.monotonic() - peer.created < LIVENESS_TIMEOUT_SECONDS:
                return {"status": "unavailable"}
            return {"status": "supported" if peer.capable else "unconfirmed",
                    "chat": peer.chat, "revision": peer.revision,
                    "parts": {name: {"applied": part.applied, "attempts": part.attempts}
                              for name, part in peer.parts.items()}}

    # device_id: Confirmed recipient of exactly one EVENT for the current nonce.
    # supports_pc_alert: This exact nonce has authenticated the v6 capability.
    # Returns the ACK status and raises the original authentication, queue or transport failure.
    def _send_event_projection(self, device_id: str, supports_pc_alert: bool) -> str:
        with self._event_lock:
            peer = self._event_peers.get(device_id)
        if peer is None or peer.find_fields is None:
            raise ValueError("EVENT peer is unavailable")
        if peer.event_sent:
            if not peer.pc_alert_status:
                raise ValueError("EVENT publication failed for this heartbeat")
            return peer.pc_alert_status
        active = self._state.retained_keys(device_id).active
        if (active is None or not hmac.compare_digest(active, peer.key) or
                not 0 <= time.monotonic() - peer.observed_at <= LIVENESS_TIMEOUT_SECONDS):
            raise ValueError("EVENT peer is stale or its association changed")
        fields = peer.find_fields
        association = hashlib.sha256(active).hexdigest()
        request_id, state, ttl, data = self._requests.snapshot(device_id, association, fields["current"],
            fields["state"], fields["event_select"], supports_pc_alert=supports_pc_alert)
        if fields.get("profile") == "2" and data.startswith("0408"):
            preview = self._requests.reply_preview(device_id, association, request_id)
            if preview is not None:
                try:
                    data = seal_reply_preview(data, preview, active, device_id, request_id)
                except (ImportError, ValueError) as error:
                    self._report_rejection("encrypted reply preview", type(error).__name__)
        sent_speech_index = None
        if peer.speech_enabled:
            reply = self._requests.reply_speech(device_id, association, request_id)
            if reply:
                try:
                    text, index, total = reply
                    data = seal_reply_event(data, text, active, device_id, request_id, index, total)
                    sent_speech_index = index
                except (ImportError, ValueError) as error:
                    print(f"CCP encrypted reply speech unavailable: {type(error).__name__}", file=sys.stderr, flush=True)
        values = [device_id, fields["pc"], peer.nonce, request_id, state, ttl, data]
        proof = make_proof(active, "event", *values)
        packet = encode_datagram("EVENT", list(zip(("device", "pc", "nonce", "id", "state", "ttl", "data"), values))
                                 + [("proof", proof)])
        status = "sent" if data.startswith("06") else "none" if data == "-" and state == "none" else "ordinary"
        if sent_speech_index is not None:
            self._requests.mark_reply_speech_sent(device_id, association, request_id, sent_speech_index)
        try:
            self._socket.sendto(packet, peer.source)
        except OSError:
            # Do not replay an ambiguously admitted event during this nonce.
            with self._event_lock:
                if self._event_peers.get(device_id) == peer:
                    self._event_peers[device_id] = replace(peer, event_sent=True, event_due=0.0, pc_alert_status="")
            raise
        with self._event_lock:
            if self._event_peers.get(device_id) != peer:
                raise ValueError("EVENT peer changed during publication")
            self._event_peers[device_id] = replace(peer, event_sent=True, event_due=0.0, pc_alert_status=status)
        return status

    # self: Socket owner dispatching timed fallback for peers that do not advertise v6.
    # Raises the original queue, authentication or socket failure for visible logging.
    def _flush_deferred_events(self) -> None:
        now = time.monotonic()
        with self._event_lock:
            due = [identity for identity, peer in self._event_peers.items()
                   if not peer.event_sent and peer.event_due and now >= peer.event_due]
        for identity in due:
            try:
                self._send_event_projection(identity, supports_pc_alert=False)
            except (OSError, RuntimeError, ValueError) as error:
                with self._event_lock:
                    peer = self._event_peers.get(identity)
                    if peer is not None and not peer.event_sent:
                        self._event_peers[identity] = replace(peer, event_sent=True, event_due=0.0, pc_alert_status="")
                self._report_rejection("deferred EVENT", str(error))

    # self: Responder admitting an explicit capability without changing FIND or chat ownership.
    # fields: Exact signed APPCAP envelope emitted after the current COMMITTED exchange.
    # source: Socket-observed endpoint, required to match the current active authenticated peer.
    # Raises ValueError, OSError or RuntimeError for malformed, stale, forged or failed capability delivery.
    def _accept_app_capability(self, fields: dict[str, str], source: tuple[str, int]) -> None:
        if set(fields) != {"device", "pc", "nonce", "app", "proof"} or fields["app"] != "1":
            raise ValueError("App presence capability fields malformed")
        for name in ("device", "pc", "nonce", "proof"):
            if HEX_PATTERNS[name].fullmatch(fields[name]) is None:
                raise ValueError("App presence capability identity/proof malformed")
        with self._event_lock:
            peer = self._event_peers.get(fields["device"])
            active = self._state.retained_keys(fields["device"]).active
            now = time.monotonic()
            if (peer is None or active is None or source != peer.source or fields["nonce"] != peer.nonce
                    or fields["pc"] != self._state.pc_id or not hmac.compare_digest(active, peer.key)
                    or not 0 <= now - peer.observed_at <= LIVENESS_TIMEOUT_SECONDS
                    or not hmac.compare_digest(make_proof(peer.key, "app-cap-v1", fields["device"],
                        fields["pc"], fields["nonce"], "1"), fields["proof"])):
                raise ValueError("App presence capability authentication failed")
            self._register_app_locked(fields["device"], peer)

    # device and peer: Capable, authenticated recipient. Caller owns _event_lock.
    # A failed initial send records the publication error for the existing retry path.
    def _register_app_locked(self, device: str, peer: EventPeer) -> None:
        now = time.monotonic()
        self._app_peers = {identity: candidate for identity, candidate in self._app_peers.items()
                           if identity in self._event_peers and
                           0 <= now - candidate.observed_at <= LIVENESS_TIMEOUT_SECONDS}
        if len(self._app_peers) >= 128 and device not in self._app_peers:
            raise ValueError("App presence capability registry is full")
        self._app_peers[device] = peer
        try:
            self._send_app_presence_locked(device, peer)
        except (OSError, RuntimeError, ValueError) as error:
            self.app_presence_error = error
            raise

    # self: UDP owner serving the bounded Events view for one retained association.
    # fields: Signed request for an offset and an optional ready-reply dismissal.
    # source: Socket-observed endpoint of the current authenticated FIND.
    # Raises ValueError for invalid input or authentication, or the original send error.
    def _accept_inbox_capability(self, fields: dict[str, str], source: tuple[str, int]) -> None:
        names = ("device", "pc", "nonce", "offset", "dismiss")
        if (set(fields) != {*names, "proof"}
                or not re.fullmatch(r"(?:0|[1-9][0-9]{0,2})", fields["offset"])
                or int(fields["offset"]) >= interactions.MAX_TICKETS
                or not interactions.IDENTITY.fullmatch(fields["dismiss"])):
            raise ValueError("CCP inbox capability fields malformed")
        peer = self._display_request_peer(fields, source, names, "inbox-cap-v1")
        self._publish_inbox(fields["device"], peer, fields["offset"], fields["dismiss"])

    # fields: Structurally validated request including heartbeat identity and proof.
    # source: Endpoint that actually sent the request.
    # names, domain: Ordered HMAC fields and purpose of this display request.
    # Raises ValueError if the active key, association, endpoint or heartbeat does not match.
    def _display_request_peer(self, fields: dict[str, str], source: tuple[str, int],
                              names: tuple[str, ...], domain: str) -> EventPeer:
        for name in ("device", "pc", "nonce", "proof"):
            if HEX_PATTERNS[name].fullmatch(fields[name]) is None:
                raise ValueError("Malformed display request identity")
        with self._event_lock:
            peer = self._event_peers.get(fields["device"])
        active = self._state.retained_keys(fields["device"]).active
        values = [fields[name] for name in names]
        if (peer is None or active is None or fields["pc"] != self._state.pc_id
                or source != peer.source or fields["nonce"] != peer.nonce
                or not 0 <= time.monotonic() - peer.observed_at <= LIVENESS_TIMEOUT_SECONDS
                or not hmac.compare_digest(active, peer.key)
                or not hmac.compare_digest(make_proof(active, domain, *values), fields["proof"])):
            raise ValueError("CCP display request authentication failed")
        return peer

    # fields: One bounded page request correlated by the device's sequence and stable row anchor.
    # source: Socket-observed requester. A retry obtains a current, independently authenticated page.
    # Raises ValueError for malformed, unauthenticated or contradictory selection.
    def _accept_chat_page(self, fields: dict[str, str], source: tuple[str, int]) -> None:
        names = ("device", "pc", "nonce", "seq", "view", "chat", "offset", "anchor")
        zero = "0000000000000000"
        if (set(fields) != {*names, "proof"} or fields["view"] not in ("chats", "events")
                or any(not re.fullmatch(r"[0-9a-f]{16}", fields[name]) for name in ("seq", "chat", "anchor"))
                or fields["seq"] == zero or not re.fullmatch(r"0|[1-9][0-9]{0,4}", fields["offset"])):
            raise ValueError("CCP chat page fields malformed")
        offset = int(fields["offset"])
        directory = fields["view"] == "chats"
        if (offset > 65535 or directory != (fields["chat"] == zero)
                or (directory and (offset or fields["anchor"] != zero))
                or (fields["anchor"] != zero and offset > 1)):
            raise ValueError("CCP chat page selection malformed")
        peer = self._display_request_peer(fields, source, names, "chat-cap-v1")
        recipient = (fields["device"], hashlib.sha256(peer.key).hexdigest())
        page = self._activity.compact_chat_page(self._state.pc_id, recipient, fields["view"],
                                                fields["chat"], offset, fields["anchor"])
        values = [fields[name] for name in names] + [page]
        payload = encode_datagram("CHATPAGE", list(zip((*names, "data"), values))
                                  + [("proof", make_proof(peer.key, "chat-page-v1", *values))])
        self._socket.sendto(payload, source)

    # device and peer: Confirmed inbox reader and its current authenticated endpoint.
    # offset and dismiss: Validated page index and ticket to dismiss (zero for no dismissal).
    # A send failure can be retried by the device on its next authenticated request.
    def _publish_inbox(self, device: str, peer: EventPeer, offset: str, dismiss: str) -> None:
        data = self._requests.inbox_page(device, hashlib.sha256(peer.key).hexdigest(),
                                         int(offset), dismiss, peer.pc_alert_capable)
        response_names = ("device", "pc", "nonce", "requested", "dismiss", "data")
        response_values = [device, self._state.pc_id, peer.nonce, offset, dismiss, data]
        payload = encode_datagram("INBOX", list(zip(response_names, response_values))
                                  + [("proof", make_proof(peer.key, "inbox-v1", *response_values))])
        self._socket.sendto(payload, peer.source)

    # self: Responder owning the current endpoint and active association.
    # fields: Capability bound to this heartbeat's nonce and fixed version.
    # source: Socket endpoint of the confirmed FIND/COMMITTED exchange.
    # Raises ValueError for stale, malformed or unauthenticated capability advertisements.
    def _accept_pc_alert_capability(self, fields: dict[str, str], source: tuple[str, int]) -> None:
        names = ("device", "pc", "nonce", "cap")
        if set(fields) != {*names, "proof"} or fields["cap"] != "1":
            raise ValueError("PC alert capability fields are malformed")
        for name in ("device", "pc", "nonce", "proof"):
            if HEX_PATTERNS[name].fullmatch(fields[name]) is None:
                raise ValueError("PC alert capability identity is malformed")
        with self._event_lock:
            peer = self._event_peers.get(fields["device"])
            active = self._state.retained_keys(fields["device"]).active
            if (peer is None or active is None or peer.find_fields is None or
                    fields["pc"] != self._state.pc_id or source != peer.source or
                    fields["nonce"] != peer.nonce or not 0 <= time.monotonic() - peer.observed_at <= LIVENESS_TIMEOUT_SECONDS or
                    not hmac.compare_digest(active, peer.key) or
                    not hmac.compare_digest(make_proof(active, "pc-alert-cap-v1", *(fields[name] for name in names)), fields["proof"])):
                raise ValueError("PC alert capability authentication failed")
            duplicate = peer.pc_alert_capable
        if duplicate:
            status = peer.pc_alert_status
        else:
            status = self._send_event_projection(fields["device"], supports_pc_alert=True)
            with self._event_lock:
                current = self._event_peers.get(fields["device"])
                if (current is None or current.nonce != peer.nonce or current.source != peer.source or
                        not hmac.compare_digest(current.key, peer.key)):
                    raise ValueError("PC alert capability peer changed during publication")
                peer = replace(current, pc_alert_capable=True)
                self._event_peers[fields["device"]] = peer
        values = [fields["device"], fields["pc"], fields["nonce"], status]
        proof = make_proof(active, "pc-alert-ack-v1", *values)
        self._socket.sendto(encode_datagram("PCALERTACK", list(zip(("device", "pc", "nonce", "status"), values))
                                            + [("proof", proof)]), source)

    # device: Identity from the authenticated account capability.
    # peer: Current physical endpoint and active key under the event lock.
    # packets: Independently acknowledged counter datagrams from one source read.
    # Raises ValueError if the authenticated peer changed. A UDP error leaves the packet eligible for retry.
    def _send_counter_packets(self, device: str, peer: EventPeer, packets: dict[str, bytes]) -> None:
        with self._projection_lock:
            flight = self._projection_peers.get(device)
            if flight is None or flight.nonce != peer.nonce or flight.source != peer.source or flight.key != peer.key:
                raise ValueError("Counter capability has no matching confirmed projection")
            first_sends = []
            for part, payload in packets.items():
                if part not in flight.parts:
                    # A repeated capability must never replace the packet whose receipt is outstanding.
                    tag = payload.rsplit(b"|proof=", 1)[1].decode("ascii")
                    receipt = make_proof(peer.key, "projection-ack-v1", device, self._state.pc_id, peer.nonce, part, tag)
                    flight.parts[part] = ProjectionPacket(payload, receipt)
                    first_sends.append(flight.parts[part])
            for packet in first_sends:
                packet.retry_at = time.monotonic() + PROJECTION_RETRY_SECONDS
                self._send_initial_projection(packet, peer.source)

    # self: Existing responder supplying account metadata to authenticated physical Cody devices.
    # fields: Exact signed capability envelope, possibly reordered ahead of COMMITTED for this heartbeat.
    # source: Observed UDP endpoint, required to match the active authenticated peer.
    # version: Negotiated envelope version selected by the datagram kind.
    # Raises ValueError for rejected identity or proof, or RuntimeError/OSError for optional delivery failure.
    def _accept_allowance_capability(self, fields: dict[str, str], source: tuple[str, int],
                                     *, version: str = "1") -> None:
        if set(fields) != {"device", "pc", "nonce", "allowance", "proof"} or fields["allowance"] != version:
            raise ValueError("Weekly allowance capability fields malformed")
        if observation_source(source[0]) != "LAN":
            raise ValueError("Weekly allowance capability requires a physical device")
        for name in ("device", "pc", "nonce", "proof"):
            if HEX_PATTERNS[name].fullmatch(fields[name]) is None:
                raise ValueError("Weekly allowance capability identity or proof malformed")
        now = time.monotonic()
        device = fields["device"]
        identity = (device, source[0], source[1])
        challenge = self._commit_challenges.get(identity)
        if (challenge is not None and challenge.nonce == fields["nonce"] and "events" in challenge.find_fields
                and fields["pc"] == self._state.pc_id and 0 <= now - challenge.observed_at <= CHALLENGE_TIMEOUT_SECONDS):
            expected = make_proof(challenge.key, "allowance-cap-v1", device, fields["pc"], fields["nonce"], version)
            if not hmac.compare_digest(expected, fields["proof"]):
                raise ValueError("Weekly allowance capability authentication failed")
            # Store only verified intent on the bounded challenge. No reads or sends before COMMITTED.
            for admitted, _ in challenge.counter_requests:
                if admitted == version:
                    return
                if admitted != "4" and version != "4":
                    raise ValueError("A heartbeat cannot change its allowance schema")
            self._commit_challenges[identity] = replace(challenge,
                counter_requests=(*challenge.counter_requests, (version, dict(fields))))
            return
        with self._event_lock:
            peer = self._event_peers.get(device)
            active = self._state.retained_keys(device).active
            if (peer is None or active is None or source != peer.source or fields["nonce"] != peer.nonce
                    or fields["pc"] != self._state.pc_id or not hmac.compare_digest(active, peer.key)
                    or not 0 <= now - peer.observed_at <= LIVENESS_TIMEOUT_SECONDS
                    or not hmac.compare_digest(make_proof(peer.key, "allowance-cap-v1", device,
                        fields["pc"], fields["nonce"], version), fields["proof"])):
                raise ValueError("Weekly allowance capability authentication failed")
            self._publish_counters(device, peer, version)

    # device and peer: Authenticated LAN recipient, also checked against its projection flight.
    # version: Validated allowance schema (1 to 3) or the voucher subscription (4).
    # A failed initial send is tracked by the projection retry scheduler.
    def _publish_counters(self, device: str, peer: EventPeer, version: str) -> None:
        with self._projection_lock:
            flight = self._projection_peers.get(device)
            if flight is None or flight.nonce != peer.nonce:
                raise ValueError("Counter capability has no matching confirmed projection")
            if ("vouchers" if version == "4" else "allowance") in flight.parts:
                return
        if version == "4":
            details = None
            if self.app_presence.snapshot().state == AppState.OPEN:
                details = self._account_usage.voucher_details()
            else:
                self._account_usage.invalidate()
            values = [device, self._state.pc_id, peer.nonce]
            values.extend(voucher_values(details, time.monotonic()))
            payload = encode_datagram("VOUCHERS", list(zip(
                ("device", "pc", "nonce", *VOUCHER_FIELDS), values))
                + [("proof", make_proof(peer.key, "vouchers-v1", *values))])
            self._send_counter_packets(device, peer, {"vouchers": payload})
            return

        account = AccountObservation()
        if self.app_presence.snapshot().state == AppState.OPEN:
            # A refresh runs off the liveness socket. The next authenticated
            # heartbeat can receive the completed observation.
            account = self._account_usage.request()
        else:
            self._account_usage.invalidate()
        now = time.monotonic()
        identity = [device, self._state.pc_id, peer.nonce]
        values = identity.copy()
        weekly = account.weekly
        if weekly is None:
            values.extend(("-", "-", "-"))
        else:
            values.extend((str(weekly.reset_unix_seconds), str(weekly.remaining_bps),
                           str(int((now - weekly.observed_at) * 1000))))
        payload = encode_datagram("ALLOWANCE", list(zip(
            ("device", "pc", "nonce", "reset", "remaining", "age"), values))
            + [("proof", make_proof(peer.key, "allowance-v1", *values))])
        packets = {"allowance": payload}
        subscription = version == "3"
        names = ("device", "pc", "nonce", *ACCOUNT_DETAILS_FIELDS)
        plan_fields = ("-", "-", "-")
        wire_plan = None
        if subscription and account.details is not None and self._subscriptions is not None:
            native_plan = account.details.raw_plan or account.details.plan
            if native_plan is not None:
                try:
                    self._subscriptions.start_refresh()
                except (OSError, RuntimeError, ValueError) as error:
                    print(f"CCP subscription catalog refresh failed: {error}", file=sys.stderr, flush=True)
                plan_fields = self._subscriptions.projection(native_plan)
                if plan_fields[0] != "-" and account.details.plan is None:
                    wire_plan = "other"
        values = identity + account_details_values(account.details, now, extended_days=version != "1",
                                                   plan=wire_plan)
        if subscription:
            names += SUBSCRIPTION_FIELDS
            values.extend(plan_fields)
        kind, domain = ("ACCOUNT2", "account-v2") if subscription else ("ACCOUNT", "account-v1")
        payload = encode_datagram(kind, list(zip(names, values))
                                  + [("proof", make_proof(peer.key, domain, *values))])
        packets[kind.lower()] = payload
        self._send_counter_packets(device, peer, packets)

    # part: Static diagnostic label for one optional publication or capability.
    # operation: Existing bounded sender or registration method for that part.
    # args: Already authenticated profile arguments required by the operation.
    def _profile_operation(self, part: str, operation: Callable[..., Any], *args: Any) -> None:
        try:
            operation(*args)
        except (OSError, RuntimeError, ValueError) as error:
            self._report_rejection(f"profile {part}", str(error))

    # device: Current confirmed physical peer. Only the socket worker rotates its nonce.
    # profile: Capabilities and inbox cursor authenticated with this consumed challenge.
    # Preserve device receive order; each failed publication gets another opportunity on the next heartbeat.
    def _apply_confirmed_profile(self, device: str, profile: dict[str, str]) -> None:
        companion = profile["companion"] == "1"
        self._profile_operation("event", self._send_event_projection, device, companion)
        with self._event_lock:
            peer = self._event_peers[device]
            if companion and self._debug_used_nonce.get(device) != peer.nonce:
                self._debug_peers[device] = peer
            self._profile_operation("app", self._register_app_locked, device, peer)
        if companion:
            self._profile_operation("animation", self.animations.register_confirmed, device, peer)
        if profile["clock"] != "0":
            self._profile_operation("clock", self.clock.register_confirmed, device, peer)
        if profile["name"] == "1":
            self._profile_operation("name", self.names.register_confirmed, device, peer)
        self._profile_operation("inbox", self._publish_inbox, device, peer, profile["offset"], profile["dismiss"])
        self._profile_operation("allowance", self._publish_counters, device, peer, "3")
        self._profile_operation("vouchers", self._publish_counters, device, peer, "4")

    # self: Responder holding _event_lock; callers already admitted this active capable peer.
    # device_id: Retained device identity from the authenticated challenge.
    # peer: Current nonce, key and socket endpoint; never supplied by a hook.
    # Raises OSError, RuntimeError or ValueError for failed bounded encoding or delivery.
    def _send_app_presence_locked(self, device_id: str, peer: EventPeer) -> None:
        observation = self.app_presence.snapshot()
        if self._app_sequence >= 0xffffffffffffffff:
            raise RuntimeError("CCP app presence sequence exhausted")
        self._app_sequence += 1
        values = [device_id, self._state.pc_id, peer.nonce, f"{self._app_sequence:016x}",
                  observation.state.value, observation.reason,
                  "-" if observation.age_ms is None else str(observation.age_ms)]
        payload = encode_datagram("APPSTATE", list(zip(
            ("device", "pc", "nonce", "sequence", "state", "reason", "age"), values))
            + [("proof", make_proof(peer.key, "app-state-v1", *values))])
        self._socket.sendto(payload, peer.source)

    # self: Existing control-loop/lease callback; no timer, process scan or chat inference.
    # Optional delivery failure remains structured and logged; the next owner pass retries.
    def publish_app_presence(self) -> None:
        try:
            with self._event_lock:
                observation = self.app_presence.snapshot()
                if observation.state != AppState.OPEN:
                    self._account_usage.invalidate()
                identity = (observation.state.value, observation.reason)
                if identity == self._last_app_presence and self.app_presence_error is None:
                    return
                now = time.monotonic()
                for device_id, peer in self._app_peers.items():
                    active = self._state.retained_keys(device_id).active
                    current = self._event_peers.get(device_id)
                    if (active is not None and hmac.compare_digest(active, peer.key)
                            and current is not None and current.nonce == peer.nonce
                            and current.source == peer.source
                            and 0 <= now - peer.observed_at <= LIVENESS_TIMEOUT_SECONDS):
                        self._send_app_presence_locked(device_id, peer)
                self._last_app_presence = identity
                self.app_presence_error = None
        except (OSError, RuntimeError, ValueError) as error:
            # Presence is optional metadata: an unavailable send must not kill
            # existing questions, pairing or other MCP clients. Retain its cause.
            self.app_presence_error = error
            self._report_rejection("app presence publication", str(error))

    # Returns the shared account reader's source-aged sample only for a genuine open Codex transport.
    # No parameters. A pending first refresh yields an empty account observation.
    def current_account_observation(self) -> AccountObservation | None:
        if self.app_presence.snapshot().state != AppState.OPEN:
            return None
        return self._account_usage.request()

    # self: Current owner providing structured source evidence and optional send failure.
    def app_presence_status(self) -> dict[str, Any]:
        observation = self.app_presence.snapshot()
        return {"state": observation.state.value, "reason": observation.reason,
                "source": "mcp_transport", "source_age_ms": observation.age_ms,
                "publication_error": str(self.app_presence_error) if self.app_presence_error else None}

    # self: Responder keeping an optional capability separate from the unchanged FIND protocol.
    # fields: Exact signed DEBUGCAP envelope emitted only by Debug firmware after READY.
    # source: Must match the current active authenticated event peer.
    # Raises ValueError for malformed, stale or forged capability advertisements.
    def _accept_debug_capability(self, fields: dict[str, str], source: tuple[str, int]) -> None:
        if set(fields) != {"device", "pc", "nonce", "debug", "proof"} or fields["debug"] != "1":
            raise ValueError("Debug capability fields malformed")
        for name in ("device", "pc", "nonce", "proof"):
            if HEX_PATTERNS[name].fullmatch(fields[name]) is None:
                raise ValueError("Debug capability identity/proof malformed")
        with self._event_lock:
            peer = self._event_peers.get(fields["device"])
            active = self._state.retained_keys(fields["device"]).active
            if (peer is None or active is None or source != peer.source or fields["nonce"] != peer.nonce
                    or fields["pc"] != self._state.pc_id or not hmac.compare_digest(active, peer.key)
                    or not 0 <= time.monotonic() - peer.observed_at <= LIVENESS_TIMEOUT_SECONDS
                    or not hmac.compare_digest(make_proof(peer.key, "debug-cap", fields["device"],
                        fields["pc"], fields["nonce"], "1"), fields["proof"])):
                raise ValueError("Debug capability authentication failed")
            if self._debug_used_nonce.get(fields["device"]) != fields["nonce"]:
                self._debug_peers[fields["device"]] = peer

    # self: Authenticated responder receiving transient diagnostic requests from MCP.
    # device_id: Explicit retained target with a recent authenticated screen capability in either build mode.
    # mode: character diagnostics or normal; no arbitrary route/command is accepted.
    # scroll: Reserved protocol field, required to be exactly zero.
    # include_simulator: Explicit authorization to target loopback, never inferred.
    # Raises ValueError or OSError for invalid arguments, missing capability or send failure.
    def debug_screen(self, device_id: str, mode: str, scroll: int, include_simulator: bool) -> dict[str, Any]:
        if not isinstance(device_id, str) or HEX_PATTERNS["device"].fullmatch(device_id) is None:
            raise ValueError("Debug requires an explicit device_id")
        if not isinstance(mode, str) or mode not in {"character", "normal"}:
            raise ValueError("Diagnostic mode must be character or normal")
        if type(scroll) is not int or scroll != 0:
            raise ValueError("Diagnostic scroll must be zero")
        if type(include_simulator) is not bool:
            raise ValueError("include_simulator must be a boolean")
        with self._event_lock:
            peer = self._debug_peers.get(device_id)
            current = self._event_peers.get(device_id)
            if (peer is None or current is None or peer.nonce != current.nonce
                    or not 0 <= time.monotonic() - peer.observed_at <= LIVENESS_TIMEOUT_SECONDS):
                raise ValueError("No recent authenticated diagnostic-screen capability; keep the paired Cody connected and awake")
            source_kind = observation_source(peer.source[0])
            if source_kind == "SIMULATED" and not include_simulator:
                raise ValueError("SIMULATED debug requires explicit include_simulator=true")
            active = self._state.retained_keys(device_id).active
            if active is None or not hmac.compare_digest(active, peer.key):
                raise ValueError("Debug peer belongs to a retired association")
            now = time.monotonic()
            self._debug_requests = {identity: request for identity, request in self._debug_requests.items()
                                    if request["deadline"] > now}
            if device_id in self._debug_requests or len(self._debug_requests) >= 16:
                raise ValueError("Debug request already pending or registry full")
            request = {"id": secrets.token_hex(16), "mode": mode, "scroll": str(scroll),
                       "peer": peer, "deadline": now + 4.0, "event": threading.Event(), "result": None}
            self._debug_requests[device_id] = request
            self._debug_used_nonce[device_id] = peer.nonce
            self._debug_used_nonce = {identity: nonce for identity, nonce in self._debug_used_nonce.items()
                                      if identity == device_id or identity in self._event_peers}
            self._debug_peers.pop(device_id) # A new DEBUGCAP is required before another command.
        values = [device_id, self._state.pc_id, peer.nonce, request["id"], mode, str(scroll)]
        packet = encode_datagram("DEBUG", list(zip(("device", "pc", "nonce", "id", "mode", "scroll"), values))
                                 + [("proof", make_proof(peer.key, "debug", *values))])
        try:
            self._socket.sendto(packet, peer.source)
            request["event"].wait(4.0)
        finally:
            with self._event_lock:
                if self._debug_requests.get(device_id) is request:
                    self._debug_requests.pop(device_id)
        result = request["result"]
        return {"device_id": device_id, "request_id": request["id"], "source": source_kind,
                "mode": mode, "scroll": scroll, "pixels_verified": False,
                **(result if result is not None else {"status": "unknown"})}

    # self: UDP owner authenticating ACK against the exact outstanding private lease.
    # fields: Complete bounded DEBUGACK fields with status and real numeric error.
    # source: Must match the authenticated Debug peer's endpoint.
    # Raises ValueError for malformed, expired, duplicate or forged acknowledgements.
    def _accept_debug_ack(self, fields: dict[str, str], source: tuple[str, int]) -> None:
        names = ("device", "pc", "nonce", "id", "mode", "scroll", "status", "error", "count")
        if set(fields) != {*names, "proof"}:
            raise ValueError("Debug ACK fields are malformed")
        for name in ("device", "pc", "nonce", "proof"):
            if HEX_PATTERNS[name].fullmatch(fields[name]) is None:
                raise ValueError("Debug ACK identity/proof malformed")
        if (re.fullmatch(r"[0-9a-f]{32}", fields["id"]) is None
                or fields["status"] not in {"applied", "rejected"}
                or re.fullmatch(r"-?[0-9]{1,10}", fields["error"]) is None
                or not -(2 ** 31) <= int(fields["error"]) < 2 ** 31
                or re.fullmatch(r"[0-9]{1,3}", fields["count"]) is None
                or not 0 <= int(fields["count"]) <= 255
                or (fields["status"] == "applied") != (int(fields["error"]) == 0)):
            raise ValueError("Debug ACK result malformed")
        with self._event_lock:
            request = self._debug_requests.get(fields["device"])
            if (request is None or request["deadline"] <= time.monotonic() or request["result"] is not None
                    or fields["id"] != request["id"] or fields["mode"] != request["mode"]
                    or fields["scroll"] != request["scroll"] or fields["pc"] != self._state.pc_id):
                raise ValueError("Debug ACK has no matching live request")
            peer = request["peer"]
            active = self._state.retained_keys(fields["device"]).active
            if (source != peer.source or fields["nonce"] != peer.nonce or active is None
                    or not hmac.compare_digest(active, peer.key)
                    or not hmac.compare_digest(make_proof(peer.key, "debug-ack", *(fields[name] for name in names)), fields["proof"])):
                raise ValueError("Debug ACK authentication failed")
            request["result"] = {"status": fields["status"], "error": int(fields["error"]),
                                  "channel_count": int(fields["count"])}
            request["event"].set()

    # self: UDP owner validating a terminal observation against its active event peer.
    # fields: Exact nonce-bound EVENTACK identities and actual terminal device state.
    # source: Must match the authenticated event-capable FIND address and port.
    # Raises ValueError or RuntimeError for schema, freshness, proof, association or lifecycle errors.
    def _accept_event_ack(self, fields: dict[str, str], source: tuple[str, int]) -> None:
        names = ("device", "pc", "nonce", "id", "state")
        if set(fields) != {*names, "proof"}:
            raise ValueError("CCP EVENTACK fields are malformed")
        for name in ("device", "pc", "nonce", "proof"):
            if HEX_PATTERNS[name].fullmatch(fields[name]) is None:
                raise ValueError(f"CCP EVENTACK field {name!r} is malformed")
        if interactions.IDENTITY.fullmatch(fields["id"]) is None:
            raise ValueError("CCP EVENTACK request identity is malformed")
        with self._event_lock:
            peer = self._event_peers.get(fields["device"])
        if (fields["pc"] != self._state.pc_id or peer is None or source != peer.source
                or fields["nonce"] != peer.nonce
                or not 0 <= time.monotonic() - peer.observed_at <= LIVENESS_TIMEOUT_SECONDS):
            raise ValueError("CCP EVENTACK does not match a recent authenticated FIND")
        active = self._state.retained_keys(fields["device"]).active
        if active is None or not hmac.compare_digest(active, peer.key):
            raise ValueError("CCP EVENTACK belongs to a retired association")
        if not hmac.compare_digest(make_proof(active, "event-ack", *(fields[name] for name in names)), fields["proof"]):
            raise ValueError("CCP EVENTACK authentication failed")
        association = hashlib.sha256(active).hexdigest()
        if fields["state"] == "dismissed":
            self._requests.acknowledge_notice(fields["device"], fields["id"], association)
        else:
            self._requests.acknowledge_terminal(fields["device"], fields["id"], fields["state"], association)

    # self: Responder sharing only non-secret current extension capability with MCP.
    # device_id: Retained target whose last FIND must advertise events with an active key.
    def supports_events(self, device_id: str) -> bool:
        with self._event_lock:
            peer = self._event_peers.get(device_id)
            return peer is not None and 0 <= time.monotonic() - peer.observed_at <= LIVENESS_TIMEOUT_SECONDS

    # device_id: Exact retained recipient whose current authenticated heartbeat is inspected.
    # Returns confirmed only for a fresh capability from the active pairing; otherwise unknown.
    def pc_alert_capability(self, device_id: str) -> str:
        with self._event_lock:
            peer = self._event_peers.get(device_id)
            if (peer is None or not peer.pc_alert_capable or
                    not 0 <= time.monotonic() - peer.observed_at <= LIVENESS_TIMEOUT_SECONDS):
                return "unknown"
            key = peer.key
        active = self._state.retained_keys(device_id).active
        return "confirmed" if active is not None and hmac.compare_digest(active, key) else "unknown"

    # device_id: Exact paired recipient whose confirmed FIND carries the speech opt-in.
    # Returns true only for a fresh, active, non-simulated authenticated association.
    def supports_reply_speech(self, device_id: str) -> bool:
        with self._event_lock:
            peer = self._event_peers.get(device_id)
            if (peer is None or not peer.speech_enabled or
                    not 0 <= time.monotonic() - peer.observed_at <= LIVENESS_TIMEOUT_SECONDS or
                    observation_source(peer.source[0]) != "LAN"):
                return False
            key = peer.key
        active = self._state.retained_keys(device_id).active
        return active is not None and hmac.compare_digest(active, key)

    # self: Responder admitting a device restart only after an authenticated current-peer acknowledgement.
    # fields: Exact RESETACK fields, without any caller-supplied return address.
    # source: Observed UDP address and port of the paired Cody.
    # operation: Distinct restart or factory-reset acknowledgement domain; never interchangeable.
    # Raises ValueError or RuntimeError for malformed, stale, forged or unrelated acknowledgements.
    def _accept_reset_ack(self, fields: dict[str, str], source: tuple[str, int], operation: reset.ResetOperation) -> None:
        if set(fields) != {"device", "pc", "nonce", "id", "status", "proof"} or fields.get("status") != "accepted":
            raise ValueError("CCP RESETACK fields are malformed")
        for name in ("device", "pc", "nonce", "proof"):
            if HEX_PATTERNS[name].fullmatch(fields[name]) is None:
                raise ValueError(f"CCP RESETACK field {name!r} is malformed")
        if reset.IDENTITY.fullmatch(fields["id"]) is None:
            raise ValueError("CCP RESETACK request identity is invalid")
        with self._event_lock:
            peer = self._event_peers.get(fields["device"])
        if (fields["pc"] != self._state.pc_id or peer is None or source != peer.source
                or fields["nonce"] != peer.nonce
                or not 0 <= time.monotonic() - peer.observed_at <= LIVENESS_TIMEOUT_SECONDS):
            raise ValueError("CCP RESETACK does not match the current authenticated peer")
        active = self._state.retained_keys(fields["device"]).active
        if active is None or not hmac.compare_digest(active, peer.key):
            raise ValueError("CCP RESETACK belongs to a retired association")
        values = [fields[name] for name in ("device", "pc", "nonce", "id", "status")]
        if not hmac.compare_digest(make_proof(active, reset.COMMANDS[operation][3], *values), fields["proof"]):
            raise ValueError("CCP RESETACK authentication failed")
        self._resets.acknowledge(fields["id"], fields["device"], hashlib.sha256(active).hexdigest(), fields["nonce"], source, operation)

    # self: Sole socket worker; a UDP receipt never substitutes for the MCP recipient acknowledgement.
    # fields: Complete REPLY fields, bound to the newest authenticated event-capable FIND.
    # source: Must match that FIND's observed address and port.
    # Raises ValueError, RuntimeError or OSError for invalid/replayed/untrusted replies or send failure.
    def _accept_reply(self, fields: dict[str, str], source: tuple[str, int]) -> None:
        if set(fields) != {"device", "pc", "nonce", "id", "choice", "proof"}:
            raise ValueError("CCP REPLY fields are malformed")
        for name in ("device", "pc", "nonce", "proof"):
            if HEX_PATTERNS[name].fullmatch(fields[name]) is None:
                raise ValueError(f"CCP REPLY field {name!r} is malformed")
        if interactions.IDENTITY.fullmatch(fields["id"]) is None or interactions.CHOICE_ID.fullmatch(fields["choice"]) is None:
            raise ValueError("CCP REPLY ticket or choice identity is invalid")
        with self._event_lock:
            peer = self._event_peers.get(fields["device"])
        if (fields["pc"] != self._state.pc_id or peer is None or source != peer.source
                or fields["nonce"] != peer.nonce
                or not 0 <= time.monotonic() - peer.observed_at <= LIVENESS_TIMEOUT_SECONDS):
            raise ValueError("CCP REPLY does not match a recent authenticated event FIND")
        active = self._state.retained_keys(fields["device"]).active
        if active is None or not hmac.compare_digest(active, peer.key):
            raise ValueError("CCP REPLY belongs to a retired association")
        values = [fields[name] for name in ("device", "pc", "nonce", "id", "choice")]
        if not hmac.compare_digest(make_proof(peer.key, "reply", *values), fields["proof"]):
            raise ValueError("CCP REPLY authentication failed")
        status = self._requests.answer(fields["device"], fields["id"], fields["choice"], hashlib.sha256(active).hexdigest())
        if status in {"expired", "cancelled", "conflict", "unknown"}:
            print(f"CCP reply rejected for device {fields['device']}: {status}", file=sys.stderr, flush=True)
        proof = make_proof(peer.key, "reply-ack", *values, status)
        payload = encode_datagram("REPLYACK", list(zip(("device", "pc", "nonce", "id", "choice"), values))
                                 + [("status", status), ("proof", proof)])
        self._socket.sendto(payload, source)

    # self: Responder consuming fresh broker challenges before exposing current state.
    # fields: Exact signed endpoint-bound acknowledgement after durable active commit.
    # source: Must equal the original FIND source, including its UDP port.
    # Raises ValueError for replay, endpoint or proof failure; RuntimeError for persistence failure.
    def _accept_committed(self, fields: dict[str, str], source: tuple[str, int]) -> None:
        names = ("device", "pc", "nonce", "challenge", "address", "port")
        extended = "profile" in fields
        if extended:
            names += ("profile", "companion", "clock", "name", "offset", "dismiss")
        if set(fields) != {*names, "proof"}:
            raise ValueError("CCP COMMITTED has unexpected or missing fields")
        for name in ("device", "pc", "nonce", "challenge", "proof"):
            if HEX_PATTERNS[name].fullmatch(fields[name]) is None:
                raise ValueError(f"CCP COMMITTED field {name!r} is malformed")
        identity = (fields["device"], source[0], source[1])
        challenge = self._commit_challenges.get(identity)
        if (fields["pc"] != self._state.pc_id or challenge is None
                or fields["nonce"] != challenge.nonce or fields["challenge"] != challenge.challenge
                or fields["address"] != source[0] or fields["port"] != str(source[1])
                or not 0 <= time.monotonic() - challenge.observed_at <= CHALLENGE_TIMEOUT_SECONDS):
            raise ValueError("CCP COMMITTED does not match a fresh endpoint challenge")
        if fields.get("profile") != challenge.find_fields.get("profile"):
            raise ValueError("CCP COMMITTED must match the negotiated FIND profile")
        if extended and (fields["companion"] not in {"0", "1"}
                or fields["clock"] not in {"0", "1", "2"} or fields["name"] not in {"0", "1"}
                or not re.fullmatch(r"(?:0|[1-9][0-9]{0,2})", fields["offset"])
                or int(fields["offset"]) >= interactions.MAX_TICKETS
                or not interactions.IDENTITY.fullmatch(fields["dismiss"])):
            raise ValueError("CCP COMMITTED profile fields are invalid")
        domain = "committed-profile-v" + fields["profile"] if extended else "committed-v2"
        expected = make_proof(challenge.key, domain, *(fields[name] for name in names))
        if not hmac.compare_digest(expected, fields["proof"]):
            raise ValueError("CCP COMMITTED proof is invalid")
        # Consume before persistence or outgoing effects; a failure waits for the next fresh FIND.
        del self._commit_challenges[identity]
        self._state.confirm_device_choice(fields["device"], challenge.key, challenge.pending_key)
        self._admission.confirm_endpoint(source)
        if extended:
            challenge = replace(challenge, profile=fields, projection_capable=True, counter_capable=True)
        self._send_confirmed_projection(challenge)


class CcpService:
    # self: Loads protected state and starts the local authenticated responder.
    # pricing: Optional portable catalog owned and started by the exclusive runtime broker.
    # subscriptions: Optional public subscription catalog owned by the same broker.
    # registry_storage: Optional durable registry supplied by the exclusive production broker.
    # question_storage: Separate authenticated checkpoint for semantic questions and attempts.
    # notification_storage: Separate authenticated checkpoint for unread informational metadata.
    # Raises RuntimeError or OSError when state or the fixed UDP listener is unavailable.
    def __init__(self, pricing: PriceCache | None = None,
                 subscriptions: SubscriptionCatalog | None = None,
                 registry_storage: RegistryStorage | None = None,
                 question_storage: RegistryStorage | None = None,
                 notification_storage: RegistryStorage | None = None) -> None:
        # Acquire ownership first: a second process must fail without creating,
        # reading or overwriting the first process's PC identity and records.
        listener = open_companion_listener()
        try:
            self.state = StateStore()
            registry = None
            if registry_storage is not None:
                registry = StateRegistry(registry_storage, self.state.pc_id,
                                         archive_reader=NativeChatTitleReader().read_archive_states)
            self.activity = ActivityStore(pricing, state_registry=registry)
            self.interactions = interactions.InteractionStore(storage=question_storage, owner_id=self.state.pc_id,
                                                             notification_storage=notification_storage)
            self.notifications_error: str | None = None
            self._hook_lock = threading.Lock()
            self._reply_stop = threading.Event()
            self._reply_jobs: queue.Queue = queue.Queue(maxsize=8)
            self.responder = CompanionResponder(self.state, listener, self.activity, self.interactions, subscriptions)
            self.responder.start()
            self._reply_thread = threading.Thread(target=self._reply_worker, name="CCP-reply-speech", daemon=True)
            self._reply_thread.start()
        except BaseException:
            try:
                listener.close()
            except OSError as cleanup_error:
                print(f"CCP startup cleanup failed: {cleanup_error}", file=sys.stderr, flush=True)
            raise
        self._offers: dict[tuple[str, str], Offer] = {}
        self._offers_lock = threading.Lock()
        self._pairing_lock = threading.Lock()

    # self: Live service admitting an explicit tool request without manufacturing chat identity.
    # arguments: Strict question/notification arguments validated at the MCP boundary.
    # question: Fixed tool purpose; native approvals cannot be requested by an MCP caller.
    # Raises ValueError for an unsupported/unobserved target, implicit simulator use or invalid content.
    def enqueue_interaction(self, arguments: dict[str, Any], question: bool) -> dict[str, Any]:
        device_id = arguments.get("device_id")
        if not isinstance(device_id, str) or HEX_PATTERNS["device"].fullmatch(device_id) is None:
            raise ValueError("device_id must identify the intended retained Cody")
        include_simulator = arguments.get("include_simulator", False)
        if type(include_simulator) is not bool:
            raise ValueError("include_simulator must be a boolean")
        target = next((item for item in self.state.public_status() if item["device_id"] == device_id), None)
        if target is None or not target["retained_pairing"]:
            raise ValueError("The requested Cody has no confirmed retained pairing")
        if target["source"] == "UNOBSERVED" or not self.responder.supports_events(device_id):
            raise ValueError("Cody has not recently advertised the authenticated events extension; wake or update it")
        if target["source"] == "SIMULATED" and not include_simulator:
            raise ValueError("A SIMULATED interaction requires explicit include_simulator=true")
        payload = interactions.payload_from_arguments(arguments, question)
        active = self.state.retained_keys(device_id).active
        if active is None:
            raise ValueError("The requested Cody active association changed before enqueue")
        return self.interactions.enqueue(device_id, payload, target["source"], arguments.get("ttl_seconds", 180),
                                         hashlib.sha256(active).hexdigest())

    # self: Service requesting one explicitly selected restart or factory reset; ACK proves admission only.
    # arguments: Exact MCP arguments; code comes from explicit current-message user intent, never a default.
    # operation: Explicit tool purpose; a restart can never escalate to erasing settings.
    # Raises ValueError for absent confirmation, an unobserved/unpaired target or implicit simulator use.
    def reset_device(self, arguments: dict[str, Any], operation: reset.ResetOperation) -> dict[str, Any]:
        reset.validate_confirmation(arguments.get("confirmation_code"))
        device_id = arguments.get("device_id")
        if not isinstance(device_id, str) or HEX_PATTERNS["device"].fullmatch(device_id) is None:
            raise ValueError("device_id must identify the paired Cody intended for this reset operation")
        include_simulator = arguments.get("include_simulator", False)
        if type(include_simulator) is not bool:
            raise ValueError("include_simulator must be a boolean")
        target = next((item for item in self.state.public_status() if item["device_id"] == device_id), None)
        if target is None or not target["retained_pairing"] or target["source"] == "UNOBSERVED":
            raise ValueError("Device reset requires an observed, confirmed retained pairing")
        if target.get("pairing_pending"):
            raise ValueError("Complete or explicitly cancel the pending pairing before requesting a reset operation")
        if target["source"] == "SIMULATED" and not include_simulator:
            raise ValueError("A SIMULATED reset operation requires explicit include_simulator=true")
        if not self.responder.supports_events(device_id):
            raise ValueError("Device reset requires a recent authenticated CCP 0.6 peer; wake or update Cody")
        active = self.state.retained_keys(device_id).active
        if active is None:
            raise ValueError("The active pairing changed before reset admission")
        identity = self.responder._resets.enqueue(device_id, target["source"], hashlib.sha256(active).hexdigest(),
                                                 arguments["confirmation_code"], operation)
        return self.responder._resets.wait(identity)

    # self: Service with a single ordered hook-to-notice ownership boundary.
    # event: Allowlisted metadata from the authenticated hook endpoint.
    # Raises ValueError for a malformed, stale or uncorrelated native hook.
    def observe_hook(self, event: dict[str, Any]) -> dict[str, Any]:
        with self._hook_lock:
            observation = self.activity.observe(event)
            if observation.question_request_id:
                # This identity came from the result of the same native
                # invocation. A followed chat or a caller label cannot bind it.
                self.activity.state_registry.associate_question(
                    observation.question_request_id, observation.session_id, observation.turn_id)
                observation = self.activity.refresh_notice_title(observation)
                project = observation.project
                if len(project) > 24:
                    project = project[:21] + "..."
                self.interactions.set_question_origin(observation.question_request_id, observation.title or "", project)
            if observation.state_only:
                return {}
            result: dict[str, Any] = {}
            try:
                notice_sent = self.notify_hook_notice(observation)
                if observation.event == "UserPromptSubmit":
                    self.activity.refresh_notice_title(observation)
                    result["physical_question_routing"] = bool(self.physical_event_targets())
                if notice_sent:
                    self.notifications_error = None
            except (OSError, RuntimeError, ValueError) as error:
                # The real optional delivery error remains observable. Hook
                # acceptance never grants permission or invents a user answer.
                self.notifications_error = str(error)
                result["notification_error"] = self.notifications_error
                print(f"CCP hook notice failed: {error}", file=sys.stderr, flush=True)
            return result

    # self: Service projecting only recently authenticated retained physical peers.
    # Raises OSError or RuntimeError if protected pairing state cannot be read.
    def physical_event_targets(self) -> list[str]:
        return [target["device_id"] for target in self.state.public_status()
                if target["retained_pairing"] and target["source"] == "LAN"
                and not target.get("pairing_pending", False)
                and self.responder.supports_events(target["device_id"])]

    # self: Service accepting notices only from the canonical hook observation.
    # observation: Immutable accepted event; contains no prompt, response or tool arguments.
    # Hook notices reuse the exact originating title acquisition owner without changing chat focus.
    # Raises ValueError for a lost association or full bounded notification queue.
    def notify_hook_notice(self, observation: HookObservation) -> bool:
        if (observation.event in {"UserPromptSubmit", "Interrupt", "SessionEnd"}
                or observation.event == "Stop" and observation.reply_ready):
            # Other chats keep their unread replies.
            self.interactions.retire_native(observation.session_id)
        elif observation.resumed_after_stop:
            # The new native work supersedes only this session's provisional reply.
            self.interactions.retire_native(observation.session_id, interactions.EventKind.REPLY_READY)
        if (observation.event in {"PreToolUse", "PostToolUse"}
                and observation.phase not in {Phase.PAUSED, Phase.INTERRUPTED}):
            # Native hook activity has resumed. Retire only this chat's advisory
            # approval ticket; questions and other chats retain their ownership.
            self.interactions.retire_native(observation.session_id, interactions.EventKind.APPROVAL_ON_PC)
        approval = (observation.event == "PermissionRequest" and observation.followed
                    and observation.phase == Phase.PAUSED)
        reply_ready = observation.event == "Stop" and observation.reply_ready
        if not approval and not reply_ready:
            if observation.event == "PermissionRequest":
                self.trace_approval_notice(observation, "suppressed", "background_chat")
            return False
        targets = self.physical_event_targets()
        if not targets:
            if approval:
                self.trace_approval_notice(observation, "unavailable", "no_authenticated_physical_target")
            return False
        if approval:
            targets = self.activity.unnotified_approval_targets(observation, targets)
            if not targets:
                self.trace_approval_notice(observation, "suppressed", "turn_already_notified_or_origin_changed")
                return False
        observation = self.activity.refresh_notice_title(observation)
        approval_is_current = approval and observation.followed
        reply_is_current = reply_ready and observation.reply_ready
        if not approval_is_current and not reply_is_current:
            return False
        if reply_is_current and any(self.responder.supports_reply_speech(device) for device in targets):
            try:
                self._reply_jobs.put_nowait((observation, tuple(targets)))
                return True
            except queue.Full:
                print("CCP reply speech unavailable: bounded source queue full", file=sys.stderr, flush=True)
                return self._publish_hook_notice(observation, targets, "", True)
        return self._publish_hook_notice(observation, targets, "")

    # observation: Exact validated native hook identity, rechecked after source I/O.
    # targets: Physical recipients captured at admission and still currently present.
    # reply: Complete final-answer text, or empty when unavailable; never logged.
    # speech_unavailable: Explicit source failure for recipients still opted in.
    # Returns whether at least one notice was enqueued; raises real queue/association errors.
    def _publish_hook_notice(self, observation: HookObservation, targets: list[str], reply: str,
                             speech_unavailable: bool = False) -> bool:
        approval = observation.event == "PermissionRequest" and observation.followed
        # Context is a compact project label. A real chat title is kept complete
        # in the body when available; opaque native IDs never become UI text.
        project = observation.project
        if len(project) > 24:
            project = project[:21] + "..."
        context = project
        kind = interactions.EventKind.APPROVAL_ON_PC if approval else interactions.EventKind.REPLY_READY
        title = "Approval needed" if approval else "Chat waiting"
        fallback_body = "Open Codex to read the reply"
        if approval:
            fallback_body = "Chat title unavailable"
        body = observation.title or fallback_body
        if not approval and len(body) > 63:
            body = fallback_body
        preview = observation.reply_preview if not approval else None
        if not approval and reply and (preview is None or not preview.answer):
            # The optional speech worker has already verified this exact session, turn and final answer.
            answer, truncated = display_excerpt(reply)
            if answer:
                preview = (replace(preview, answer=answer, answer_truncated=truncated) if preview
                           else interactions.ReplyPreview("", answer, answer_truncated=truncated))
        for device_id in targets:
            active = self.state.retained_keys(device_id).active
            if active is None:
                raise ValueError("Hook notice target lost its active association")
            speech_enabled = not approval and self.responder.supports_reply_speech(device_id)
            payload = interactions.EventPayload(kind, context, title, body,
                origin_title=observation.title or "",
                status="Voice unavailable; open Codex" if speech_unavailable and speech_enabled else "")
            self.interactions.enqueue(device_id, payload, "LAN",
                                      association_id=hashlib.sha256(active).hexdigest(),
                                      native_session=observation.session_id,
                                      reply_speech=reply if speech_enabled else "",
                                      reply_preview=preview)
            if approval:
                self.activity.mark_approval_notice_sent(observation, device_id)
                self.trace_approval_notice(observation, "queued", "first_notice_for_recipient_in_turn")
        return bool(targets)

    # No parameters: read the exact completed Codex turn off the hook/UDP workers.
    # Failure leaves a normal ReplyReady notice and never logs response content.
    def _reply_worker(self) -> None:
        while not self._reply_stop.is_set():
            try:
                observation, initial_targets = self._reply_jobs.get(timeout=0.2)
            except queue.Empty:
                continue
            reply = ""
            unavailable = False
            try:
                if any(self.responder.supports_reply_speech(device) for device in initial_targets):
                    from cryptography.hazmat.primitives.ciphers.aead import AESGCM  # noqa: F401
                    reply = self.responder.audio.read_final_reply(observation.session_id, observation.turn_id,
                                                                  self._reply_stop)
                    interactions.split_reply_speech(reply)  # Reject, never truncate, an oversized final response.
            except Exception as error:
                unavailable = True
                reply = ""
                print(f"CCP reply speech source unavailable: {type(error).__name__}", file=sys.stderr, flush=True)
            try:
                with self._hook_lock:
                    refreshed = self.activity.refresh_notice_title(observation) if not self._reply_stop.is_set() else None
                    if refreshed is not None and refreshed.reply_ready:
                        current = set(self.physical_event_targets())
                        targets = [device for device in initial_targets if device in current]
                        if targets:
                            self._publish_hook_notice(refreshed, targets, reply, unavailable)
            except (OSError, RuntimeError, ValueError) as error:
                print(f"CCP reply notification failed: {type(error).__name__}", file=sys.stderr, flush=True)
            finally:
                reply = ""
                self._reply_jobs.task_done()

    # self: Service recording bounded diagnostic facts without commands or chat text.
    # observation: Genuine accepted permission event with opaque native identities.
    # state: Actual notice admission outcome, independent of native authorization.
    # reason: Fixed diagnostic reason selected by the delivery owner.
    def trace_approval_notice(self, observation: HookObservation, state: str, reason: str) -> None:
        chat = hashlib.sha256(observation.session_id.encode("ascii")).hexdigest()[:12]
        turn = hashlib.sha256(observation.turn_id.encode("ascii")).hexdigest()[:12]
        print(f"CCP approval notice: state={state} reason={reason} chat={chat} turn={turn}",
              file=sys.stderr, flush=True)

    # No parameters: stops the background UDP listener.
    # Raises RuntimeError or OSError when responder shutdown or socket closure fails.
    def close(self) -> None:
        self._reply_stop.set()
        self._reply_thread.join(timeout=3)
        if self._reply_thread.is_alive():
            raise RuntimeError("Codex reply speech worker did not retire")
        self.responder.close()

    # self: Service replacing its current, non-secret discovery cache.
    # timeout_ms: Bounded LAN collection window requested by the MCP caller.
    # include_simulator: Explicitly admit the separately labelled loopback simulator.
    # Raises ValueError or OSError for invalid bounds, exhausted budgets or socket failures.
    def discover(self, timeout_ms: int, include_simulator: bool = False) -> list[Offer]:
        if timeout_ms < 250 or timeout_ms > 3000:
            raise ValueError("timeout_ms must be between 250 and 3000")
        if type(include_simulator) is not bool:
            raise ValueError("include_simulator must be a boolean")
        request_id = secrets.token_hex(8)
        query = encode_datagram("DISCOVER", [("request", request_id)])
        found: dict[tuple[str, str], Offer] = {}
        source_offers: dict[str, int] = {}
        received_packets = 0
        # A rejected discovery must not leave older offers looking like its successful result.
        with self._offers_lock:
            self._offers = {}
        deadline = time.monotonic() + timeout_ms / 1000.0
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as transport:
            transport.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
            transport.bind(("", 0))
            transport.settimeout(0.1)
            transport.sendto(query, ("255.255.255.255", DEVICE_PORT))
            if include_simulator:
                transport.sendto(query, ("127.0.0.1", DEVICE_PORT))
            while time.monotonic() < deadline:
                try:
                    payload, source = transport.recvfrom(MAX_DATAGRAM_BYTES + 1)
                except socket.timeout:
                    continue
                received_packets += 1
                if received_packets > MAX_DISCOVERY_PACKETS:
                    raise ValueError("CCP discovery packet budget exhausted; discovery result discarded")
                if observation_source(source[0]) == "SIMULATED" and not include_simulator:
                    continue
                try:
                    kind, fields = parse_datagram(payload)
                    if kind != "OFFER":
                        continue
                    offer = offer_from_fields(fields, source[0], request_id)
                except ValueError:
                    continue
                identity = (offer.device_id, offer.session_id)
                existing = found.get(identity)
                if existing is not None:
                    if (existing.address != offer.address or existing.salt != offer.salt
                            or existing.tag != offer.tag):
                        raise ValueError("CCP discovery identity is ambiguous; discovery result discarded")
                    continue
                if (len(found) >= MAX_DISCOVERY_OFFERS
                        or source_offers.get(offer.address, 0) >= MAX_DISCOVERY_OFFERS_PER_SOURCE):
                    raise ValueError("CCP discovery offer budget exhausted; discovery result discarded")
                found[identity] = offer
                source_offers[offer.address] = source_offers.get(offer.address, 0) + 1
        with self._offers_lock:
            self._offers = found
        return sorted(found.values(), key=lambda value: (value.device_id, value.address))

    # self: Pairing owner bounding candidate verification before persistence.
    # code: Six-character value supplied from the selected physical or explicitly simulated display.
    # offers: Bounded offers from one discovery window.
    # Returns every cryptographically matching offer and its derived verifier.
    # Raises ValueError for oversized input or expired local verification budget.
    def _matching_offers(self, code: str, offers: list[Offer]) -> list[tuple[Offer, bytes]]:
        if len(offers) > MAX_DISCOVERY_OFFERS:
            raise ValueError("CCP pairing offer budget exceeded")
        deadline = time.monotonic() + PAIRING_VERIFICATION_SECONDS
        matches: list[tuple[Offer, bytes]] = []
        for offer in offers:
            if time.monotonic() >= deadline:
                raise ValueError("CCP pairing verification budget exhausted; no association staged")
            verifier = derive_verifier(code, offer.salt)
            if time.monotonic() >= deadline:
                raise ValueError("CCP pairing verification budget exhausted; no association staged")
            expected = make_proof(
                verifier,
                "offer",
                offer.request_id,
                offer.device_id,
                offer.session_id,
                offer.salt,
            )
            if hmac.compare_digest(expected, offer.tag):
                matches.append((offer, verifier))
        return matches

    # self: Service serializing commissioning operations against one candidate per device.
    # code: Six-character value read from the selected physical or explicitly simulated display.
    # replace_pending: Explicit permission to supersede an unresolved PC candidate with this fresh code.
    # Raises ValueError, RuntimeError, TimeoutError, or OSError for invalid, ambiguous, rejected, or failed pairing.
    def pair(self, code: str, replace_pending: bool = False) -> dict[str, Any]:
        if type(replace_pending) is not bool:
            raise ValueError("replace_pending must be a boolean")
        with self._pairing_lock:
            return self._pair_locked(code, replace_pending)

    # self: Service with exclusive commissioning ownership for this request.
    # code: Explicit display code used to select one cryptographically matching offer.
    # replace_pending: Permission to supersede an unresolved candidate; never inferred from timeout.
    # Raises ValueError, RuntimeError, TimeoutError or OSError for discovery, protocol or storage failures.
    def _pair_locked(self, code: str, replace_pending: bool) -> dict[str, Any]:
        normalized = code.strip().upper()
        if CODE_PATTERN.fullmatch(normalized) is None:
            raise ValueError("The Cody code must contain six characters from A-H, J-N, P-Z, or 2-9")
        with self._offers_lock:
            offers = list(self._offers.values())
        used_cached_offers = bool(offers)
        if not offers:
            offers = self.discover(1200)
        matches = self._matching_offers(normalized, offers)
        if not matches and used_cached_offers:
            # A display-code retry rotates the device session. Refresh once so
            # an older MCP discovery result cannot hide the current offer.
            include_simulator = any(observation_source(value.address) == "SIMULATED" for value in offers)
            matches = self._matching_offers(normalized, self.discover(1200, include_simulator))
        if not matches:
            raise ValueError("No current Cody offer matches the displayed code")
        if len(matches) != 1:
            raise RuntimeError("The displayed code matches more than one Cody offer; restart pairing")
        offer, verifier = matches[0]
        self.state.admit_pairing(offer.device_id, replace_pending)
        nonce = secrets.token_hex(16)
        port = str(PLUGIN_PORT)
        proof = make_proof(
            verifier,
            "pair",
            offer.device_id,
            offer.session_id,
            self.state.pc_id,
            port,
            nonce,
        )
        request = encode_datagram(
            "PAIR",
            [
                ("device", offer.device_id),
                ("session", offer.session_id),
                ("pc", self.state.pc_id),
                ("port", port),
                ("nonce", nonce),
                ("proof", proof),
            ],
        )
        link_key = hmac.new(
            verifier,
            canonical_text(
                "link", offer.device_id, offer.session_id, self.state.pc_id, nonce
            ),
            hashlib.sha256,
        ).digest()
        # Persist before PAIR: losing every PAIRED reply must still leave the
        # key available for authenticated rediscovery of Cody's candidate.
        self.state.stage_pairing(offer.device_id, link_key, offer.address, replace_pending)
        self._exchange_pairing_request(offer, request, nonce, link_key)
        confirmed_at = self._exchange_confirmation(offer, nonce, link_key)
        self.state.confirm_device_choice(offer.device_id, link_key, link_key)
        return {
            "paired": True,
            "device_id": offer.device_id,
            "address": offer.address,
            "session_id": offer.session_id,
            "confirmed_at": confirmed_at,
            "source": observation_source(offer.address),
        }

    # offer: Exact cached offer selected by the user's code.
    # request: Bounded PAIR datagram containing no clear-text code.
    # nonce: Pairing nonce that binds the confirmation.
    # link_key: Derived key used to authenticate the confirmation.
    # Raises TimeoutError, ValueError, or OSError when no valid confirmation arrives.
    def _exchange_pairing_request(
        self, offer: Offer, request: bytes, nonce: str, link_key: bytes
    ) -> float:
        deadline = time.monotonic() + 3.0
        next_send = 0.0
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as transport:
            transport.bind(("", 0))
            transport.settimeout(0.15)
            while time.monotonic() < deadline:
                if time.monotonic() >= next_send:
                    transport.sendto(request, (offer.address, DEVICE_PORT))
                    next_send = time.monotonic() + 0.5
                try:
                    payload, source = transport.recvfrom(MAX_DATAGRAM_BYTES + 1)
                except socket.timeout:
                    continue
                if source[0] != offer.address:
                    continue
                try:
                    kind, fields = parse_datagram(payload)
                except ValueError:
                    continue
                expected_fields = {"device", "session", "pc", "nonce", "proof"}
                if kind != "PAIRED" or set(fields) != expected_fields:
                    continue
                if (
                    fields["device"] != offer.device_id
                    or fields["session"] != offer.session_id
                    or fields["pc"] != self.state.pc_id
                    or fields["nonce"] != nonce
                ):
                    continue
                expected = make_proof(
                    link_key,
                    "paired",
                    offer.device_id,
                    offer.session_id,
                    self.state.pc_id,
                    nonce,
                )
                if not hmac.compare_digest(expected, fields["proof"]):
                    raise ValueError("Cody returned an invalid pairing confirmation proof")
                return time.time()
        raise TimeoutError("Cody did not confirm pairing before the bounded timeout")

    # offer: Exact offer whose device-side persistence was authenticated.
    # nonce: Pairing nonce shared by PAIR, PAIRED, CONFIRM, and ACTIVE.
    # link_key: Persisted key used to authenticate the final two-way commit.
    # Raises TimeoutError, ValueError, or OSError when Cody cannot activate the persisted link.
    def _exchange_confirmation(self, offer: Offer, nonce: str, link_key: bytes) -> float:
        proof = make_proof(
            link_key,
            "confirm",
            offer.device_id,
            offer.session_id,
            self.state.pc_id,
            nonce,
        )
        request = encode_datagram(
            "CONFIRM",
            [
                ("device", offer.device_id),
                ("session", offer.session_id),
                ("pc", self.state.pc_id),
                ("nonce", nonce),
                ("proof", proof),
            ],
        )
        deadline = time.monotonic() + 3.0
        next_send = 0.0
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as transport:
            transport.bind(("", 0))
            transport.settimeout(0.15)
            while time.monotonic() < deadline:
                if time.monotonic() >= next_send:
                    transport.sendto(request, (offer.address, DEVICE_PORT))
                    next_send = time.monotonic() + 0.5
                try:
                    payload, source = transport.recvfrom(MAX_DATAGRAM_BYTES + 1)
                except socket.timeout:
                    continue
                if source[0] != offer.address:
                    continue
                try:
                    kind, fields = parse_datagram(payload)
                except ValueError:
                    continue
                expected_fields = {"device", "session", "pc", "nonce", "proof"}
                if kind != "ACTIVE" or set(fields) != expected_fields:
                    continue
                if (
                    fields["device"] != offer.device_id
                    or fields["session"] != offer.session_id
                    or fields["pc"] != self.state.pc_id
                    or fields["nonce"] != nonce
                ):
                    continue
                expected = make_proof(
                    link_key,
                    "active",
                    offer.device_id,
                    offer.session_id,
                    self.state.pc_id,
                    nonce,
                )
                if not hmac.compare_digest(expected, fields["proof"]):
                    raise ValueError("Cody returned an invalid activation proof")
                return time.time()
        raise TimeoutError("Cody did not activate the persisted pairing before timeout")


# offers: Current unique offers returned by one discovery request.
def public_offers(offers: list[Offer]) -> list[dict[str, Any]]:
    return [
        {
            "device_id": offer.device_id,
            "address": offer.address,
            "session_id": offer.session_id,
            "received_at": offer.received_at,
            "source": observation_source(offer.address),
        }
        for offer in offers
    ]


# payload: Structured data visible to Codex.
# summary: Concise non-secret description for the conversational result.
# is_error: Whether the tool completed with an operation error.
def tool_result(payload: dict[str, Any], summary: str, is_error: bool = False) -> dict[str, Any]:
    return {
        "content": [{"type": "text", "text": summary}],
        "structuredContent": payload,
        "isError": is_error,
    }


# service: Live CCP service used by all tool handlers in this MCP process.
# name: MCP tool name selected by Codex.
# arguments: Validated-at-boundary JSON object supplied by Codex.
# Raises ValueError for unknown tools or invalid argument types.
# Raises OSError or RuntimeError for responder, network or persistence failures.
def call_tool(service: CcpService, name: str, arguments: dict[str, Any]) -> dict[str, Any]:
    service.responder.require_running()
    if name == "ccp_audio_status":
        if arguments:
            raise ValueError("Audio status takes no arguments")
        return tool_result(service.responder.audio.status(), "Actual PC audio transport and native admission state.")
    if name == "ccp_discover_devices":
        if set(arguments) - {"timeout_ms", "include_simulator"}:
            raise ValueError("Discovery arguments contain unexpected fields")
        timeout_ms = arguments.get("timeout_ms", 1200)
        if not isinstance(timeout_ms, int) or isinstance(timeout_ms, bool):
            raise ValueError("timeout_ms must be an integer")
        include_simulator = arguments.get("include_simulator", False)
        if type(include_simulator) is not bool:
            raise ValueError("include_simulator must be a boolean")
        offers = public_offers(service.discover(timeout_ms, include_simulator))
        simulated_count = sum(item["source"] == "SIMULATED" for item in offers)
        return tool_result(
            {"devices": offers, "count": len(offers)},
            f"Discovered {len(offers)} Cody pairing offer(s); {simulated_count} SIMULATED on loopback.",
        )
    if name == "ccp_pair_device":
        if "code" not in arguments or set(arguments) - {"code", "replace_pending"}:
            raise ValueError("Pairing requires code and accepts only optional replace_pending")
        code = arguments.get("code")
        if not isinstance(code, str):
            raise ValueError("code must be a string")
        replace_pending = arguments.get("replace_pending", False)
        if type(replace_pending) is not bool:
            raise ValueError("replace_pending must be a boolean")
        paired = service.pair(code, replace_pending)
        return tool_result(
            paired,
            f"{paired['source']} Cody {paired['device_id']} confirmed pairing with this CCP instance.",
        )
    if name == "ccp_connection_status":
        if arguments:
            raise ValueError("Connection status does not accept arguments")
        devices = service.state.public_status()
        activity, technical = service.activity.snapshot_bundle()
        return tool_result(
            {"pc_id": service.state.pc_id, "devices": devices, "count": len(devices),
             "follow_mode": "latest_user_prompt",
             "notifications_error": service.notifications_error,
             "app_presence": service.responder.app_presence_status(),
             "clock_setup": service.responder.clock.setup_status(),
             "projection_delivery": {item["device_id"]: service.responder.projection_delivery(item["device_id"])
                                     for item in devices},
             "activity": {item["device_id"]: activity for item in devices},
             "technical": {item["device_id"]: technical for item in devices}},
            f"CCP retains {len(devices)} Cody pairing record(s).",
        )
    if name == "ccp_read_state":
        view = state_tools.read_state(service.activity.state_registry, service.state.pc_id, arguments)
        return tool_result(view, "Local vNext broker state and evidence coverage.",
                           is_error=view["status"] != "available")
    if name == "ccp_list_sessions":
        if arguments:
            raise ValueError("Session listing does not accept arguments")
        sessions = service.activity.list_sessions()
        return tool_result({"sessions": sessions}, f"Observed {len(sessions)} chat(s) through Codex hooks.")
    if name == "ccp_report_progress":
        if set(arguments) != {"session_id", "turn_id", "description"}:
            raise ValueError("Progress requires exact session_id, turn_id and description fields")
        result = service.activity.report_progress(arguments["session_id"], arguments["turn_id"], arguments["description"])
        return tool_result(result, "Actual work description recorded for the observed chat and turn.")
    if name in {"ccp_read_clock", "ccp_configure_clock"}:
        result = service.responder.clock.request(arguments, name == "ccp_configure_clock")
        return tool_result(result, f"{result['source']} clock preferences {result['status']}.",
                           result["status"] != "applied")
    if name in {"ccp_read_name", "ccp_set_name"}:
        result = service.responder.names.request(arguments, name == "ccp_set_name")
        return tool_result(result, f"{result['source']} preferred name {result['status']}.", result["status"] != "applied")
    if name == "ccp_debug_screen":
        if set(arguments) - {"device_id", "mode", "scroll", "include_simulator"}:
            raise ValueError("Debug arguments contain unexpected fields")
        result = service.responder.debug_screen(arguments.get("device_id"), arguments.get("mode"),
                                                 arguments.get("scroll", 0), arguments.get("include_simulator", False))
        return tool_result(result, f"{result['source']} debug request {result['status']}; display pixels were not verified.",
                           result["status"] == "rejected")
    if name in {"ccp_reset_device", "ccp_factory_reset_device"}:
        if set(arguments) - {"device_id", "confirmation_code", "include_simulator"}:
            raise ValueError("Reset operation arguments contain unexpected fields")
        operation = reset.ResetOperation.RESTART if name == "ccp_reset_device" else reset.ResetOperation.FACTORY_RESET
        result = service.reset_device(arguments, operation)
        return tool_result(result, f"{result['source']} Cody {result['operation']} is {result['state']}; completion is not verified.",
                           is_error=not result["accepted"])
    if name in {"ccp_ask_question", "ccp_publish_notification"}:
        question = name == "ccp_ask_question"
        allowed = {"device_id", "context", "title", "body", "ttl_seconds", "include_simulator", "origin_title"}
        allowed |= {"choices"} if question else {"kind", "pr"}
        if set(arguments) - allowed:
            raise ValueError("Interaction arguments contain unexpected fields")
        result = service.enqueue_interaction(arguments, question)
        return tool_result(result, f"{result['source']} Cody request queued; no response has been selected.")
    if name == "ccp_poll_request":
        if set(arguments) - {"request_id", "capability", "wait_ms", "acknowledge_answer_id"}:
            raise ValueError("Request polling arguments contain unexpected fields")
        result = service.interactions.poll(arguments.get("request_id"), arguments.get("capability"),
            arguments.get("wait_ms", 0), arguments.get("acknowledge_answer_id"))
        return tool_result(result, f"{result['source']} Cody request is {result['state']}.")
    if name == "ccp_cancel_request":
        if set(arguments) != {"request_id", "capability"}:
            raise ValueError("Cancellation requires only request_id and capability")
        result = service.interactions.cancel(arguments["request_id"], arguments["capability"])
        return tool_result(result, f"{result['source']} Cody request is {result['state']}; no option was inferred.")
    raise ValueError(f"Unknown CCP tool: {name}")


# request: Decoded MCP JSON-RPC request.
# service: Live CCP tool implementation.
# Raises ValueError for missing or malformed methods and parameters.
def handle_request(request: dict[str, Any], service: CcpService) -> dict[str, Any] | None:
    method = request.get("method")
    request_id = request.get("id")
    if method == "notifications/initialized":
        return None
    if method == "initialize":
        params = request.get("params")
        if not isinstance(params, dict):
            raise ValueError("initialize params must be an object")
        protocol_version = params.get("protocolVersion", "2025-06-18")
        return {
            "jsonrpc": "2.0",
            "id": request_id,
            "result": {
                "protocolVersion": protocol_version,
                "capabilities": {"tools": {"listChanged": False}},
                "serverInfo": {
                    "name": "cody-codex-plugin",
                    "title": "CCP",
                    "version": SERVER_VERSION,
                },
                "instructions": (
                    "Discover before pairing. Pair only with the six-character code visible "
                    "on the physical Cody display, or on Cody Studio only when SIMULATED pairing "
                    "was explicitly requested and discovery used include_simulator=true. "
                    "Always identify SIMULATED results. replace_pending requires explicit permission "
                    "to discard an unresolved PC candidate and a new visible code. Never reveal cryptographic protocol fields. "
                    "Use ccp_read_state to inspect the vNext broker's source, chat, turn and tool-call records. "
                    "Treat restored evidence as historical until a new observation supports current state. "
                    "The separate followed-chat projection uses the latest genuine prompt. "
                    "Do not fabricate activity events or infer what Cody has displayed. "
                    "When trusted prompt context enables physical Cody question routing, use ccp_ask_question "
                    "for semantic choices unless the user prefers the PC. Preserve the original complete English "
                    "choices; use the PC when the content exceeds the tool bounds or needs free text. "
                    "Cody questions are separate from native permissions and chat focus; existing native "
                    "request_user_input prompts cannot be imported by this hook. "
                    "Keep the returned request capability private. Poll for a reply, then poll again "
                    "with its answer_id as acknowledge_answer_id before using that decision. "
                    "Only that acknowledgement confirms Reply sent. Cancelled, expired, offline or "
                    "pending states never select an answer. PR notifications are read-only."
                ),
            },
        }
    if method == "ping":
        return {"jsonrpc": "2.0", "id": request_id, "result": {}}
    if method == "tools/list":
        return {"jsonrpc": "2.0", "id": request_id, "result": {"tools": tool_catalog()}}
    if method == "tools/call":
        params = request.get("params")
        if not isinstance(params, dict) or not isinstance(params.get("name"), str):
            raise ValueError("tools/call params must include a tool name")
        arguments = params.get("arguments", {})
        if not isinstance(arguments, dict):
            raise ValueError("tools/call arguments must be an object")
        try:
            result = call_tool(service, params["name"], arguments)
        except (OSError, RuntimeError, TimeoutError, ValueError) as error:
            print(f"CCP tool operation failed: {error}", file=sys.stderr, flush=True)
            result = tool_result({"error": str(error)}, str(error), True)
        return {"jsonrpc": "2.0", "id": request_id, "result": result}
    if request_id is None:
        return None
    return {
        "jsonrpc": "2.0",
        "id": request_id,
        "error": {"code": -32601, "message": f"Method not found: {method}"},
    }


# No parameters: returns stable tool schemas and accurate safety annotations.
def tool_catalog() -> list[dict[str, Any]]:
    return [
        {
            "name": "ccp_discover_devices",
            "title": "Discover Cody devices",
            "description": "Find current Cody LAN pairing offers; include_simulator explicitly adds labelled loopback offers.",
            "inputSchema": {
                "type": "object",
                "properties": {
                    "timeout_ms": {
                        "type": "integer",
                        "minimum": 250,
                        "maximum": 3000,
                        "default": 1200,
                    },
                    "include_simulator": {
                        "type": "boolean",
                        "default": False,
                        "description": "Only enable for an explicitly requested Cody Studio simulator session.",
                    },
                },
                "additionalProperties": False,
            },
            "annotations": {
                "readOnlyHint": True,
                "destructiveHint": False,
                "openWorldHint": False,
            },
        },
        {
            "name": "ccp_pair_device",
            "title": "Pair Cody",
            "description": (
                "Pair the single current Cody offer matching the six-character code visible "
                "on the physical device or the explicitly requested SIMULATED Cody Studio. "
                "This changes the matched target and local plugin state."
            ),
            "inputSchema": {
                "type": "object",
                "properties": {
                    "code": {
                        "type": "string",
                        "pattern": "^[A-HJ-NP-Z2-9]{6}$",
                        "description": "Six-character code currently visible on Cody.",
                    },
                    "replace_pending": {
                        "type": "boolean",
                        "default": False,
                        "description": "Explicitly replace an unresolved PC candidate using this new visible code; never infer permission from timeout.",
                    },
                },
                "required": ["code"],
                "additionalProperties": False,
            },
            "annotations": {
                "readOnlyHint": False,
                "destructiveHint": False,
                "openWorldHint": False,
            },
        },
        {
            "name": "ccp_connection_status",
            "title": "Show Cody connection status",
            "description": "Read retained Cody identities and current authenticated liveness.",
            "inputSchema": {"type": "object", "properties": {}, "additionalProperties": False},
            "annotations": {
                "readOnlyHint": True,
                "destructiveHint": False,
                "openWorldHint": False,
            },
        },
    ] + activity_tool_catalog() + [state_tools.tool_definition()] + interactions.tool_catalog() + clock.tool_catalog() + preferred_name.tool_catalog() + [voice_input.tool_definition(), debug_tool_definition()] + [reset.tool_definition(operation) for operation in reset.ResetOperation]


# No parameters: exposes the same device diagnostic screen in both build modes.
def debug_tool_definition() -> dict[str, Any]:
    return {"name": "ccp_debug_screen", "title": "Cody diagnostics",
        "description": "Open device diagnostics with character, or restore normal, on a paired Cody with a fresh authenticated screen capability. Shows measured CPU, free RAM/PSRAM, FPS, IP and SD status in both Release and Debug. ACK confirms worker application only, never display pixels.",
        "inputSchema": {"type": "object", "additionalProperties": False,
            "properties": {"device_id": {"type": "string", "pattern": "^[0-9a-f]{12}$"},
                "mode": {"type": "string", "enum": ["character", "normal"]},
                "scroll": {"type": "integer", "minimum": 0, "maximum": 0, "default": 0},
                "include_simulator": {"type": "boolean", "default": False}},
            "required": ["device_id", "mode"]},
        "annotations": {"readOnlyHint": False, "destructiveHint": False, "idempotentHint": True, "openWorldHint": False}}


# No parameters: exposes observed context and descriptions without changing selected chat or hook phase.
def activity_tool_catalog() -> list[dict[str, Any]]:
    return [{"name": "ccp_list_sessions",
             "description": "List hook-observed chats and the automatically followed chat; no transcript contents.",
             "inputSchema": {"type": "object", "properties": {}, "additionalProperties": False},
             "annotations": {"readOnlyHint": True, "destructiveHint": False, "openWorldHint": False}},
            {"name": "ccp_report_progress", "title": "Describe current work on Cody",
             "description": "Report a short English ASCII description of actual current work, such as Adding sounds to Codex screens. Use the originating session_id and its current turn_id from ccp_list_sessions; never fabricate progress, commands, logs, percentages or estimates. This cannot select a chat or change its hook phase.",
             "inputSchema": {"type": "object", "additionalProperties": False,
                 "properties": {"session_id": {"type": "string", "pattern": "^[A-Za-z0-9_.:-]{1,128}$"},
                     "turn_id": {"type": "string", "pattern": "^[A-Za-z0-9_.:-]{1,128}$"},
                     "description": {"type": "string", "minLength": 1, "maxLength": 192, "pattern": "^[ -~]+$"}},
                 "required": ["session_id", "turn_id", "description"]},
             "annotations": {"readOnlyHint": False, "destructiveHint": False, "idempotentHint": True, "openWorldHint": False}}]


# response: JSON-RPC response written as exactly one stdout line.
def write_response(response: dict[str, Any]) -> None:
    sys.stdout.write(json.dumps(response, separators=(",", ":")) + "\n")
    sys.stdout.flush()


# No parameters: attaches this MCP transport to the single local background broker.
# Raises RuntimeError or OSError when the protected broker cannot be reached.
def run_stdio() -> int:
    from ccp_runtime import BrokerClient
    client = BrokerClient()
    normal_eof = False
    try:
        for line in sys.stdin:
            try:
                request = json.loads(line)
                if not isinstance(request, dict):
                    raise ValueError("MCP request must be a JSON object")
                response = client.request("mcp", request)
            except (json.JSONDecodeError, ValueError) as error:
                response = {
                    "jsonrpc": "2.0",
                    "id": None,
                    "error": {"code": -32700, "message": str(error)},
                }
            if response is not None:
                write_response(response)
        normal_eof = True
    finally:
        if normal_eof:
            client.close(normal=True)
        else:
            # Preserve the primary transport/processing exception if cleanup also fails.
            try:
                client.close(normal=False)
            except (OSError, RuntimeError, ValueError) as error:
                print(f"CCP abnormal transport release failed: {error}", file=sys.stderr, flush=True)
    return 0


# argv: Optional explicit command-line values used by packaging or diagnostics.
# Raises OSError, RuntimeError or ValueError when the requested runtime operation fails.
def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="CCP - Cody's Codex Plugin MCP server")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--stdio", action="store_true", help="run the MCP STDIO transport")
    mode.add_argument("--broker", action="store_true", help="own the local CCP runtime")
    mode.add_argument("--hook", action="store_true", help="ingest one trusted Codex hook from stdin")
    mode.add_argument("--control", metavar="OPERATION", help="run one bounded local companion control operation")
    arguments = parser.parse_args(argv)
    if arguments.stdio:
        return run_stdio()
    from ccp_runtime import run_broker, run_hook, run_control
    if arguments.control:
        return run_control(arguments.control)
    return run_broker() if arguments.broker else run_hook()


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, RuntimeError, ValueError) as error:
        print(f"CCP startup failed: {error}", file=sys.stderr, flush=True)
        raise SystemExit(1) from error
