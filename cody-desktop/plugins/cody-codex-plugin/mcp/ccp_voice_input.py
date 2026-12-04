"""Authenticated PCM receiver and explicit public Codex WAV queue delivery."""

from __future__ import annotations
from dataclasses import dataclass, field
import hashlib
import hmac
from pathlib import Path
import queue
import socket
import struct
import sys
import threading
import time
import wave

from ccp_windows import configure_exclusive_socket, runtime_directory
import ccp_audio_config as audio_config
import ccp_work_notes as work_notes
import ccp_voice_conversation as conversation
import ccp_voice_playback as playback
from ccp_voice_settings import VoiceSettings
from ccp_audio_queue import PublicAudioQueue, NativeInputRejected
from ccp_reply_source import CodexReplySource

HEADER = struct.Struct("!4s6s16s16sIBH")
PORT = 42119
MAX_PACKET = 1025
MAX_PCM = 16000 * 2 * 60
MAX_RECORDINGS = 64
MAX_ACTIVE = 4
WINDOW = 4
CHAT_DIGEST_BYTES = hashlib.sha256().digest_size
AUDIO_PEER_LEASE_SECONDS = 10.0
DESTINATION_REJECTED = 7
REJECTED_STATUSES = (5, DESTINATION_REJECTED)


class DestinationChanged(RuntimeError):
    """The frozen chat is no longer selected for dictation."""


@dataclass
class Recording:
    device: str
    session: bytes
    presence: bytes
    key: bytes
    source: tuple[str, int]
    thread_id: str
    queue_executable: str = ""
    expected: int = 0
    counter: int = 0
    touched: float = field(default_factory=time.monotonic)
    pcm: bytearray = field(default_factory=bytearray)
    status: int = 1
    error: str = ""
    finished: bool = False
    accepted: bool = False
    submitting: bool = False
    native_queue_id: str = ""
    artifact: str = ""
    purpose: str = "dictation"
    note_id: str = ""
    conversation: object | None = None
    playback: playback.VoicePlayback | None = None
    control_seq: int = 0
    control_request: tuple = ()
    control_reply: bytes = b""
    reply_streaming: bool = False
    received_bytes: int = 0
    created: float = field(default_factory=time.monotonic)

    # No parameters. Provider close signals its own worker without blocking the datagram receiver.
    def end_conversation(self):
        if self.conversation is not None:
            self.conversation.close()
            self.conversation = None


class VoiceInputServer:
    # self: Optional audio owner, separate from ordinary CCP metadata.
    # responder: Existing paired CCP owner; supplies fresh authenticated endpoint/key metadata.
    # Exceptions: Configuration failures remain explicit optional state for the readiness owner.
    def __init__(self, responder):
        self.responder = responder
        directory = runtime_directory()
        self.settings = VoiceSettings(directory)
        self.notes = work_notes.WorkNotesService(directory, lambda: self.settings.enabled('note'))
        self.settings_update = threading.Lock()
        self.socket = None
        self.error = ""
        self.rejections = 0
        self.ingress_tokens = 128.0
        self.ingress_at = time.monotonic()
        self.records: dict[tuple[str, bytes], Recording] = {}
        self.lock = threading.Lock()
        self.stop = threading.Event()
        self.jobs = queue.Queue(maxsize=MAX_ACTIVE)
        self.note_jobs = queue.Queue(maxsize=MAX_ACTIVE)
        self.note_writer = threading.Thread(target=self.save_notes, name="CCP-note-inbox", daemon=True)
        self.reply_reads = queue.Queue(maxsize=8)
        self.executable = ""
        self.queue_client = None
        self.queue_executable = ""
        self.configuration_source = "unconfigured"
        self.ready_thread = ""
        self.ready_at = 0.0
        self.native_error = "Native audio readiness has not been checked"
        self.next_probe = 0.0
        self.probed_thread = ""
        self.receiver = threading.Thread(target=self.receive, name="CCP-audio-receiver", daemon=True)
        self.delivery = threading.Thread(target=self.deliver, name="CCP-audio-delivery", daemon=True)

    # self: Optional audio owner; failures remain visible without replacing CCP presence.
    def start(self):
        # Previously saved notes can progress even when the LAN receiver is unavailable.
        try:
            self.notes.start()
            from cryptography.hazmat.primitives.ciphers.aead import AESGCM
            self.cipher = AESGCM
            self.socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            configure_exclusive_socket(self.socket)
            self.socket.bind(("0.0.0.0", PORT))
            self.socket.settimeout(0.2)
            self.note_writer.start()
            self.receiver.start()
            self.delivery.start()
        except (ImportError, OSError, RuntimeError) as error:
            self.error = str(error)
            self.stop.set()
            if self.receiver.ident is not None:
                self.receiver.join(timeout=1)
            if self.socket is not None:
                self.socket.close()
                self.socket = None
            print(f"CCP optional audio unavailable: {error}", file=sys.stderr, flush=True)

    # self: Stops only sockets and workers owned by this optional channel.
    # Raises RuntimeError if a worker cannot retire within its bounded socket deadline.
    def close(self):
        self.stop.set()
        try:
            if self.receiver.ident is not None:
                self.receiver.join(timeout=1)
            with self.lock:
                for recording in self.records.values():
                    recording.end_conversation()
            if self.note_writer.ident is not None:
                self.note_writer.join(timeout=10)
            if self.delivery.ident is not None:
                self.delivery.join(timeout=16)
            if any(worker.is_alive() for worker in (self.receiver, self.delivery, self.note_writer)):
                raise RuntimeError("CCP audio worker did not retire within its deadline")
        finally:
            if self.socket is not None:
                self.socket.close()
            self.notes.close()

    # self: Existing authenticated audio owner.
    # device: Exact paired identity from the bounded binary header.
    # source: Socket-observed source; a saved address is insufficient.
    # Raises ValueError when fresh authenticated CCP liveness is absent.
    def audio_peer(self, device: str, source: tuple[str, int]):
        with self.responder._event_lock:
            peer = self.responder._event_peers.get(device)
            if (peer is None or peer.source[0] != source[0]
                    or not 0 <= time.monotonic() - peer.observed_at <= AUDIO_PEER_LEASE_SECONDS):
                raise ValueError("Audio source lacks current authenticated CCP presence")
            return peer

    # self: Serialized audio acknowledgement owner.
    # recording: Exact authenticated input owner.
    # sequence: Last in-order packet identity; ACK counter has a separate nonce domain.
    # Raises OSError for the actual acknowledgement transport failure.
    def acknowledge(self, recording: Recording, sequence: int):
        self.send_reply(recording, 0, struct.pack("!IB", sequence, recording.status))

    # recording: Authenticated endpoint and session; caller owns the record lock.
    # flag: Zero for input acknowledgement, or the corresponding control operation.
    # body: Bounded plaintext; every distinct emission uses the next ACK nonce.
    # Raises ValueError or OSError for nonce exhaustion or socket failure.
    def send_reply(self, recording, flag, body):
        recording.counter += 1
        if recording.counter > 0xffffffff:
            raise ValueError("Audio acknowledgement nonce budget exhausted")
        header = HEADER.pack(b"CYA2", bytes.fromhex(recording.device), recording.session, recording.presence,
            recording.counter, flag, len(body))
        nonce = b"ACK1" + recording.counter.to_bytes(8, "big")
        sealed = self.cipher(recording.key).encrypt(nonce, body, header)
        self.socket.sendto(header + sealed, recording.source)

    # recording: Admitted session; its chat identity is frozen at START.
    # Raises RuntimeError when the optional provider or its configuration is unavailable.
    def open_conversation(self, recording):
        enabled = self.settings.enabled(recording.purpose)
        problem = conversation.readiness_error(recording.purpose, enabled)
        if problem:
            raise RuntimeError(problem)
        reply = playback.VoicePlayback()
        recording.playback = reply
        recording.conversation = conversation.VoiceConversation(
            recording.purpose,
            lambda name: playback.read_voice_tool(self.responder._activity, recording.thread_id, name),
            reply.emit, reply.fail, on_done=reply.finish, clear_playback=reply.clear,
            on_turn_done=reply.segment_end, enabled=enabled)

    # recording: Authenticated, endpoint-bound session with a separate control nonce domain.
    # sequence: Stop-and-wait control request identity.
    # flag: 5 pulls a playback block; 6 interrupts using the measured speaker frame count.
    # value: Requested output index or played frame count.
    # Raises ValueError for invalid replay, missing session or a skipped control sequence.
    def control(self, recording, sequence, flag, value):
        if recording.playback is None:
            raise ValueError("Playback is unavailable for this audio session")
        if sequence == recording.control_seq and (flag, value) == recording.control_request:
            self.send_reply(recording, flag, recording.control_reply)
            return
        if sequence != recording.control_seq + 1:
            raise ValueError("Audio control request is out of sequence")
        if flag == 5:
            kind, pcm = recording.playback.pull(value)
            if kind != playback.PENDING:
                recording.reply_streaming = kind == playback.PCM
            if kind in (playback.EOF, playback.FAILED):
                recording.finished = True
                recording.status = 4
                if kind == playback.FAILED:
                    recording.status, recording.error = 5, recording.playback.error
                recording.end_conversation()
        else:
            if recording.conversation is None:
                raise ValueError("Voice interruption requires an open session")
            recording.conversation.interrupt(value // 16)
            recording.reply_streaming = False
            kind, pcm = 0, b""
        body = struct.pack("!IB", sequence, kind) + pcm
        recording.control_seq, recording.control_request, recording.control_reply = sequence, (flag, value), body
        recording.touched = time.monotonic()
        self.send_reply(recording, flag, body)

    # self: Serialized receive owner with a bounded ingress budget.
    # packet: Bounded encrypted datagram; plaintext is never logged.
    # source: Exact socket endpoint; each utterance stays bound to that endpoint.
    # Raises original authentication, bounds, file or queue error.
    def accept(self, packet: bytes, source: tuple[str, int]):
        now = time.monotonic()
        self.ingress_tokens = min(128.0, self.ingress_tokens + max(0.0, now - self.ingress_at) * 128)
        self.ingress_at = now
        if self.ingress_tokens < 1:
            raise ValueError("Audio ingress budget exhausted before cryptographic work")
        self.ingress_tokens -= 1
        if not HEADER.size + 16 <= len(packet) <= MAX_PACKET:
            raise ValueError("Audio packet length is invalid")
        magic, device_bytes, session, presence, sequence, flag, size = HEADER.unpack(packet[:HEADER.size])
        if magic != b"CYA1" or flag not in (1, 2, 3, 4, 5, 6) or size > 960 or (flag == 2 and size % 2) or len(packet) != HEADER.size + size + 16:
            raise ValueError("Audio header is invalid")
        if ((flag == 1 and (sequence != 0 or size not in (0, CHAT_DIGEST_BYTES, CHAT_DIGEST_BYTES + 1)))
                or (flag != 1 and sequence == 0) or (flag in (3, 4) and size != 0)
                or (flag in (5, 6) and size != 4)):
            raise ValueError("Audio packet identity and payload kind disagree")
        device = device_bytes.hex()
        peer = self.audio_peer(device, source)
        key = hmac.new(peer.key, b"cody-audio-v1|" + session.hex().encode("ascii") + b"|" +
            presence.hex().encode("ascii"), hashlib.sha256).digest()
        domain = b"CTL1" if flag in (5, 6) else b"DAT1"
        plaintext = self.cipher(key).decrypt(domain + sequence.to_bytes(8, "big"), packet[HEADER.size:], packet[:HEADER.size])
        # Resolve any concurrent discovery rotation before taking the recording lock.
        current_peer = self.audio_peer(device, source) if flag == 1 else peer
        with self.lock:
            identity = (device, session)
            recording = self.records.get(identity)
            if recording is None:
                if sequence != 0 or flag != 1:
                    raise ValueError("Audio input requires an authenticated START")
                nonce = presence.hex()
                if not hmac.compare_digest(peer.key, current_peer.key) or not current_peer.admits_audio_nonce(
                        nonce, time.monotonic()):
                    raise ValueError("Audio START is not bound to fresh authenticated discovery")
                # Retain terminal identities for replay rejection; bounded slots never evict a live recording.
                self.records = {item: record for item, record in self.records.items()
                    if time.monotonic() - record.touched < 180}
                if len(self.records) >= MAX_RECORDINGS or sum((not item.finished or item.conversation is not None) and item.status not in REJECTED_STATUSES
                    for item in self.records.values()) >= MAX_ACTIVE:
                    raise ValueError("Audio receiver is full")
                thread_id = self.responder._activity.voice_destination()
                digest = hashlib.sha256(thread_id.encode("ascii")).digest() if thread_id else None
                # Legacy empty START and a stale title both fail before any PCM is admitted.
                is_note = plaintext == b"N" + bytes(CHAT_DIGEST_BYTES)
                mode = {b"Q": "ask", b"L": "live"}.get(plaintext[:1]) if len(plaintext) == CHAT_DIGEST_BYTES + 1 else None
                supplied_digest = plaintext[1:] if mode else plaintext
                matched = digest is not None and hmac.compare_digest(supplied_digest, digest)
                recording = Recording(device, session, presence, key, source,
                    thread_id if matched else "", self.executable)
                self.records[identity] = recording
                if is_note:
                    recording.purpose = "note"
                    if not self.notes.enabled():
                        recording.status, recording.error = 5, "Work notes are disabled on this PC"
                elif not matched:
                    recording.status, recording.error = DESTINATION_REJECTED, "No match for the displayed Codex chat"
                elif mode:
                    recording.purpose = mode
                    try:
                        self.open_conversation(recording)
                    except (ValueError, ImportError, RuntimeError, OSError) as error:
                        recording.status, recording.error = 5, str(error)
                elif not self.queue_ready_locked(thread_id, time.monotonic()):
                    recording.status, recording.error = 5, self.native_error or "Native audio readiness expired"
                if recording.status in REJECTED_STATUSES:
                    print(f"CCP audio START rejected: {recording.error}", file=sys.stderr, flush=True)
            if recording.source != source or not hmac.compare_digest(key, recording.key):
                raise ValueError("Audio input endpoint or retained key changed")
            if flag in (5, 6):
                self.control(recording, sequence, flag, int.from_bytes(plaintext, "big"))
                return
            if flag == 4 and size == 0:
                # Once native admission is in flight, cancellation cannot claim to undo it.
                if not recording.submitting and not recording.accepted:
                    recording.status, recording.error = 5, "Explicitly cancelled on Cody"
                    recording.pcm.clear()
                    if recording.playback is not None:
                        recording.playback.fail(recording.error)
                    recording.end_conversation()
                recording.expected = max(recording.expected, sequence + 1)
                self.acknowledge(recording, sequence)
                return
            if recording.status in REJECTED_STATUSES:
                # Rejected START has no accepted prefix; acknowledge the failure, never sequence -1.
                self.acknowledge(recording, sequence)
                return
            if sequence > recording.expected:
                # Cumulative ACK exposes the missing prefix; bounded device retries fill the gap.
                self.acknowledge(recording, recording.expected - 1)
                return
            if sequence < recording.expected and sequence < recording.expected - WINDOW:
                raise ValueError("Audio replay is outside the four-packet acknowledgement window")
            recording.touched = time.monotonic()
            if sequence == recording.expected and not recording.finished:
                if flag == 1 and sequence != 0:
                    raise ValueError("Audio START replay is invalid")
                if flag == 2:
                    limit = MAX_PCM * (5 if recording.purpose == "live" else 1)
                    if size == 0 or recording.received_bytes + size > limit:
                        recording.status, recording.error = 5, "Audio input exceeds its session bound"
                        recording.end_conversation()
                    else:
                        recording.received_bytes += size
                        if recording.purpose in ("dictation", "note"):
                            recording.pcm.extend(plaintext)
                        else:
                            try:
                                recording.conversation.feed_pcm_16k(plaintext)
                            except (ValueError, RuntimeError, OSError, queue.Full) as error:
                                recording.status, recording.error = 5, str(error)
                                recording.end_conversation()
                        if recording.status != 5:
                            recording.status = 2
                elif flag == 3:
                    if not recording.received_bytes:
                        recording.status, recording.error = 5, "Audio END has no complete PCM"
                        recording.end_conversation()
                    else:
                        recording.finished = True
                        recording.status = 3
                        if recording.purpose in ("ask", "live"):
                            try:
                                recording.conversation.finish_input()
                            except (RuntimeError, ValueError, OSError, queue.Full) as error:
                                recording.status, recording.error = 5, str(error)
                                recording.end_conversation()
                        else:
                            try:
                                destination_jobs = self.note_jobs if recording.purpose == "note" else self.jobs
                                destination_jobs.put_nowait(recording)
                            except queue.Full:
                                recording.status, recording.error = 5, "Audio delivery queue is full"
                recording.expected += 1
            self.acknowledge(recording, recording.expected - 1 if recording.expected else sequence)

    # self: Bounded receive/crypto worker independent of hooks and metadata.
    def receive(self):
        from cryptography.exceptions import InvalidTag
        next_report = 0.0
        while not self.stop.is_set():
            with self.lock:
                for recording in self.records.values():
                    if (recording.conversation is not None and
                            (time.monotonic() - recording.touched > 10 or time.monotonic() - recording.created > 360)):
                        recording.status, recording.error = 5, "Voice session expired"
                        recording.playback.fail(recording.error)
                        recording.end_conversation()
                    if (not recording.finished and recording.status not in REJECTED_STATUSES
                            and time.monotonic() - recording.touched > 10):
                        recording.status, recording.error = 5, "Audio capture stopped before END"
                        recording.pcm.clear()
            try:
                packet, source = self.socket.recvfrom(MAX_PACKET + 1)
                self.accept(packet, source)
            except socket.timeout:
                continue
            except (OSError, ValueError, InvalidTag, queue.Full) as error:
                self.rejections += 1
                self.error = str(error) or "Audio authentication failed"
                # Repeated invalid datagrams cannot make logging unbounded.
                if time.monotonic() >= next_report:
                    print(f"CCP audio receive rejected: {self.error}; rejected_packets={self.rejections}", file=sys.stderr, flush=True)
                    next_report = time.monotonic() + 5

    # self: Audio owner with the receiver lock already held.
    # thread_id: Current exact Codex chat, or empty when no destination is known.
    # now: Monotonic time sampled under the receiver lock.
    def queue_ready_locked(self, thread_id: str, now: float) -> bool:
        return bool(thread_id and self.ready_thread == thread_id and 0 <= now - self.ready_at <= 10)

    # self: Invalidates the readiness lease under the receiver lock before retiring its client.
    def revoke_readiness_locked(self):
        self.ready_thread = ""
        self.ready_at = 0.0
        self.next_probe = 0.0

    # self: Native readiness owner; bounded read-only probe stays off the UDP worker.
    # Exceptions: Probe failures become explicit unavailable state and are logged once per change.
    def refresh_readiness(self):
        thread_id = self.responder._activity.voice_destination()
        # The worker sees a genuine chat switch on its next tick, even within the periodic lease.
        if thread_id == self.probed_thread and time.monotonic() < self.next_probe:
            return
        self.probed_thread = thread_id
        error = ""
        configuration = audio_config.NativeAudioConfig(source="invalid")
        try:
            configuration = audio_config.load_config()
        except (OSError, ValueError) as failure:
            error = f"Codex audio configuration failed: {failure}"
        if error or configuration.executable != self.executable:
            # Revoke the old readiness before closing or probing a different executable.
            with self.lock:
                self.revoke_readiness_locked()
        try:
            if error:
                raise RuntimeError(error)
            if self.queue_client is not None and self.queue_executable != configuration.executable:
                self.close_queue()
            if not thread_id:
                raise RuntimeError("No genuine followed Codex chat")
            if not configuration.executable:
                raise RuntimeError("Codex audio queue is not configured; run codex-audio setup")
            if self.queue_client is None:
                self.queue_client = PublicAudioQueue(configuration.executable, self.stop)
                self.queue_executable = configuration.executable
            self.queue_client.probe(thread_id)
        except Exception as failure:
            error = str(failure)
            try:
                self.close_queue()
            except Exception as cleanup_error:
                error += f"; queue cleanup failed: {cleanup_error}"
        with self.lock:
            if error and error != self.native_error:
                print(f"CCP native audio unavailable: {error}", file=sys.stderr, flush=True)
            self.native_error = error
            self.executable = configuration.executable
            self.configuration_source = configuration.source
            self.ready_thread = thread_id if not error else ""
            self.ready_at = time.monotonic() if not error else 0.0
            self.next_probe = time.monotonic() + 5

    # self: Sole queue-client owner, including shutdown after cancellation or failure.
    # Raises original cleanup errors; never terminates the Desktop process.
    def close_queue(self):
        with self.lock:
            self.revoke_readiness_locked()
        if self.queue_client is not None:
            self.queue_client.close()
            self.queue_client = None
            self.queue_executable = ""

    # thread_id: Exact native chat identity from a genuine Stop hook.
    # turn_id: Exact turn from that same hook.
    # cancel_event: Broker-owned cancellation; never stops the pre-existing queue client.
    # Returns the final text only from the already-running queue owner's client.
    # Raises RuntimeError or TimeoutError when that client or its bounded worker is unavailable.
    def read_final_reply(self, thread_id: str, turn_id: str, cancel_event: threading.Event) -> str:
        if not self.delivery.is_alive() or self.stop.is_set():
            raise RuntimeError("Codex reply source is unavailable; configure the existing audio queue")
        job = {"thread": thread_id, "turn": turn_id, "done": threading.Event(),
               "cancelled": threading.Event(), "reply": "", "error": None}
        try:
            self.reply_reads.put_nowait(job)
        except queue.Full as error:
            raise RuntimeError("Codex reply source queue is full") from error
        deadline = time.monotonic() + 45
        while not job["done"].wait(timeout=0.2):
            if cancel_event.is_set() or self.stop.is_set() or time.monotonic() >= deadline:
                job["cancelled"].set()
                raise TimeoutError("Codex reply source did not complete")
        if job["error"] is not None:
            raise RuntimeError("Codex reply source is unavailable or response is not eligible") from job["error"]
        return job["reply"]

    # No parameters: one bounded reply query is serviced by the queue client's sole owner.
    # The job is never sent to a newly launched process by the reply path.
    def process_reply_read(self) -> None:
        try:
            job = self.reply_reads.get_nowait()
        except queue.Empty:
            return
        try:
            if job["cancelled"].is_set():
                return
            if self.queue_client is None or self.native_error:
                raise RuntimeError("Codex public audio queue has no active App Server client")
            reply = CodexReplySource(self.queue_client, job["cancelled"]).final_answer(job["thread"], job["turn"])
            if not job["cancelled"].is_set():
                job["reply"] = reply
        except Exception as error:
            job["error"] = error
        finally:
            job["done"].set()
            self.reply_reads.task_done()

    # self: Delivery worker owns its queue process for its entire lifetime.
    # Exceptions: Cleanup failures remain visible in the optional audio state and log.
    def deliver(self):
        try:
            self.deliver_recordings()
        finally:
            try:
                self.close_queue()
            except Exception as error:
                with self.lock:
                    self.error = str(error)
                print(f"CCP audio queue cleanup failed: {error}", file=sys.stderr, flush=True)

    # No parameters. Persist notes on a separate worker so native Codex readiness
    # checks and queue calls cannot delay a receipt for the private inbox.
    # Exceptions: Storage failures become explicit session errors; no receipt is issued.
    def save_notes(self):
        while not self.stop.is_set() or self.receiver.is_alive() or not self.note_jobs.empty():
            try:
                recording = self.note_jobs.get(timeout=0.2)
            except queue.Empty:
                continue
            try:
                with self.lock:
                    if recording.status in REJECTED_STATUSES:
                        continue
                    recording.submitting = True
                    pcm = bytes(recording.pcm)
                receipt = self.notes.accept_pcm(recording.device, recording.session.hex(), pcm)
                with self.lock:
                    recording.note_id = receipt["note_id"]
                    if receipt["status"] == "discarded":
                        recording.status, recording.error = 5, "This note was already discarded"
                    else:
                        recording.status, recording.accepted = 4, True
            except Exception as error:
                with self.lock:
                    recording.status, recording.error = 5, str(error)
                print(f"CCP note persistence failed: {error}", file=sys.stderr, flush=True)
            finally:
                with self.lock:
                    recording.pcm.clear()
                self.note_jobs.task_done()

    # self: File/queue worker, independent of authenticated UDP reception.
    def deliver_recordings(self):
        while not self.stop.is_set():
            self.refresh_readiness()
            if self.stop.is_set():
                break
            self.process_reply_read()
            try:
                recording = self.jobs.get(timeout=0.2)
            except queue.Empty:
                continue
            try:
                with self.lock:
                    if recording.status == 5:
                        continue
                directory = runtime_directory() / "artifacts" / "voice"
                directory.mkdir(parents=True, exist_ok=True)
                # Reject new persistence at capacity; never delete another utterance silently.
                paths = list(directory.glob("*.wav"))
                if len(paths) >= 1024 or sum(path.stat().st_size for path in paths) + len(recording.pcm) + 44 > 64 * 1024 * 1024:
                    raise RuntimeError("Voice artifact storage is full; review and clear recordings on your PC")
                path = directory / (recording.device + "-" + recording.session.hex() + ".wav")
                with self.lock:
                    pcm = bytes(recording.pcm)
                with path.open("xb") as artifact:
                    with wave.open(artifact, "wb") as output:
                        output.setnchannels(1)
                        output.setsampwidth(2)
                        output.setframerate(16000)
                        output.writeframes(pcm)
                with self.lock:
                    recording.artifact = str(path)
                if self.responder._activity.voice_destination() != recording.thread_id:
                    raise DestinationChanged("The followed Codex chat changed during audio capture")
                # No parameters: cancellation and the frozen chat are checked at queue admission.
                # Raises RuntimeError without sending user input if either owner changed.
                def before_submit():
                    with self.lock:
                        if self.stop.is_set() or recording.status in REJECTED_STATUSES:
                            raise RuntimeError("Audio cancelled before native submission")
                        if self.responder._activity.voice_destination() != recording.thread_id:
                            raise DestinationChanged("The followed Codex chat changed before native submission")
                        recording.submitting = True

                if self.queue_client is None or self.native_error:
                    raise RuntimeError("Codex audio queue is unavailable; WAV retained on PC")
                if recording.queue_executable != self.queue_executable:
                    raise RuntimeError("Codex audio executable changed during recording; WAV retained on PC")
                recording.native_queue_id = self.queue_client.submit(
                    recording.thread_id, recording.session.hex(), path, before_submit)
                with self.lock:
                    recording.status, recording.accepted = 4, True
            except Exception as error:
                # Optional failure stays structured; unknown exceptions do not become delivery success.
                with self.lock:
                    if isinstance(error, DestinationChanged):
                        recording.status = DESTINATION_REJECTED
                    else:
                        recording.status = 6 if recording.submitting and not isinstance(error, NativeInputRejected) else 5
                    recording.error = str(error)
                    if not isinstance(error, DestinationChanged):
                        self.revoke_readiness_locked()
                        self.native_error = recording.error
                print(f"CCP audio queue delivery failed: {error}", file=sys.stderr, flush=True)
                # Selection changed, but the process can probe the new chat on the next tick.
                if not isinstance(error, DestinationChanged):
                    try:
                        self.close_queue()
                    except Exception as cleanup_error:
                        print(f"CCP audio queue cleanup failed: {cleanup_error}", file=sys.stderr, flush=True)
            finally:
                pcm = b""
                with self.lock:
                    recording.pcm.clear()
                self.jobs.task_done()

    # mode: Selected voice feature.
    # enabled: Explicit on/off preference from the PC panel.
    # Raises current settings and worker startup errors.
    def set_voice_mode(self, mode, enabled):
        with self.settings_update:
            if mode == "note":
                self.settings.set(mode, enabled)
                self.notes.start()
                return
            # Admit START and revoke active sessions under the same receiver lock.
            with self.lock:
                self.settings.set(mode, enabled)
                if not enabled:
                    for recording in self.records.values():
                        if recording.purpose != mode or recording.conversation is None:
                            continue
                        recording.end_conversation()
                        recording.status = 5
                        recording.error = "Voice mode disabled on this PC"
                        recording.reply_streaming = False
                        recording.playback.fail(recording.error)

    # self: Reports transport/native state without PCM, keys or transcript contents.
    def status(self) -> dict:
        with self.lock:
            thread_id = self.responder._activity.voice_destination()
            native_ready = self.queue_ready_locked(thread_id, time.monotonic())
            return {"available": self.socket is not None, "error": self.error or None,
                "rejected_packets": self.rejections,
                "native_executable_configured": bool(self.executable),
                "delivery_route": "public_audio_queue",
                "delivery_scope": "queue_admission_only",
                "transcription_available": False,
                "work_notes_enabled": self.notes.enabled(),
                "ask_unavailable_reason": conversation.readiness_error("ask", self.settings.enabled("ask")) or None,
                "live_unavailable_reason": conversation.readiness_error("live", self.settings.enabled("live")) or None,
                "native_configuration_source": self.configuration_source,
                "native_ready": native_ready,
                "native_error": self.native_error or None,
                "recordings": [{"device_id": item.device, "pc_received": item.finished,
                    "recording_id": item.session.hex(), "thread_id": item.thread_id,
                    "native_queue_id": item.native_queue_id or None, "artifact": item.artifact or None,
                    "unconfirmed": item.status == 6,
                    "purpose": item.purpose, "note_id": item.note_id or None,
                    "active": item.conversation is not None,
                    "connecting": item.conversation is not None and not item.conversation.ready.is_set(),
                    "reply_streaming": item.reply_streaming,
                    "codex_accepted": item.purpose == "dictation" and item.accepted, "error": item.error or None} for item in self.records.values()]}


# No parameters: read-only audio diagnostics; never selects a chat or starts a capture.
def tool_definition():
    return {"name": "ccp_audio_status", "description": "Read Cody WAV queue status; queue admission does not prove transcription or model understanding.",
        "inputSchema": {"type": "object", "properties": {}, "additionalProperties": False},
        "annotations": {"readOnlyHint": True, "destructiveHint": False, "openWorldHint": False}}
