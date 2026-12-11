"""Explicit Studio microphone fixture using the firmware and the Cody audio gateway on loopback."""

import ctypes as C
import hashlib
import heapq
import hmac
import math
import json
import os
from pathlib import Path
import struct
import subprocess
import sysconfig
import secrets
import socket
import sys
import threading
import time
from contextlib import ExitStack
from types import SimpleNamespace

from cody_native_runtime import ROOT
from cody_native_snapshot import checked

from cody_external_peer import external_peer_root
sys.path.insert(0, str(external_peer_root() / "mcp"))
from ccp_server import EventPeer
from ccp_voice_input import HEADER, MAX_PCM, VoiceInputServer
from ccp_voice_playback import VoicePlayback
from ccp_windows import broker_python

DEVICE_ID = "020000000001"
LOOPBACK = "127.0.0.1"
BYTE = C.POINTER(C.c_ubyte)
Crypto = C.CFUNCTYPE(C.c_int, C.c_uint32, BYTE, BYTE, BYTE, C.c_size_t, C.c_size_t, BYTE, C.c_size_t)
Datagram = C.CFUNCTYPE(C.c_int, C.c_uint32, BYTE, C.c_size_t)
BLOCK = C.c_int16 * 320
TONE = BLOCK(*(round(7200 * math.sin(2 * math.pi * 600 * i / 16000)) for i in range(320)))
SILENCE = BLOCK()


# No parameters. Reuse the selected Cody Python's packages only when its ABI matches Studio.
# Exceptions: A missing or incompatible explicit dependency remains visible to the operator.
def load_cipher():
    try:
        from cryptography.hazmat.primitives.ciphers.aead import AESGCM
        return AESGCM
    except ModuleNotFoundError as error:
        if error.name != "cryptography":
            raise
    interpreter = Path(broker_python())
    if interpreter == Path(sys.executable):
        raise RuntimeError("Synthetic voice needs cryptography in Studio or the selected Cody Python")
    if os.name == "nt" and interpreter.name.lower() == "python.exe":
        windowless = interpreter.with_name("pythonw.exe")
        if windowless.is_file():
            interpreter = windowless
    # -S avoids site hooks. Before Python 3.14 it also bypasses venv prefix
    # discovery, so select the venv installation scheme explicitly when present.
    probe = (
        "import json,struct,sys,sysconfig;from pathlib import Path;"
        "p=Path(sys.executable).parent.parent;"
        "v={'base':str(p),'platbase':str(p)} if (p/'pyvenv.cfg').is_file() else {};"
        "print(json.dumps([sys.implementation.cache_tag,sysconfig.get_platform(),struct.calcsize('P'),"
        "sysconfig.get_path('platlib',vars=v)]))"
    )
    result = subprocess.run([str(interpreter), "-I", "-S", "-c", probe], capture_output=True,
                            check=True, text=True, timeout=5,
                            creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0)
    tag, platform, width, package_root = json.loads(result.stdout)
    if (tag, platform, width) != (sys.implementation.cache_tag, sysconfig.get_platform(), struct.calcsize("P")):
        raise RuntimeError("Studio and the selected Cody Python need matching interpreter ABIs")
    if not Path(package_root).is_absolute() or not Path(package_root).is_dir():
        raise RuntimeError("Selected Cody Python has no usable package directory")
    # append() exposes installed modules without running .pth files in Studio.
    if package_root not in sys.path:
        sys.path.append(package_root)
    from cryptography.hazmat.primitives.ciphers.aead import AESGCM
    return AESGCM


class EchoConversation:
    """Local deterministic provider. Ask echoes the recording and Live echoes each synthetic phrase."""

    # mode: Either ask or live as admitted by the real gateway.
    # playback: Production per-session device playback queue.
    # Exceptions: None.
    def __init__(self, mode, playback):
        self.mode = mode
        self.playback = playback
        self.phrase = bytearray()
        self.ready = threading.Event()
        self.ready.set()
        self.interrupted = threading.Event()

    # pcm: Authenticated microphone bytes in device order.
    # Exceptions: RuntimeError if bounds or output admission fail.
    def feed_pcm_16k(self, pcm):
        if self.mode == "ask" or any(pcm):
            if len(self.phrase) + len(pcm) > MAX_PCM:
                raise RuntimeError("Synthetic microphone phrase exceeded one minute")
            self.phrase.extend(pcm)
        elif self.phrase:
            self.playback.emit(self.phrase)
            self.phrase.clear()
            self.playback.segment_end()

    # No parameters. Live discards queued output on Finish; Ask publishes its completed recording.
    # Exceptions: Playback queue errors propagate.
    def finish_input(self):
        if self.mode == "live":
            self.playback.clear()
        elif self.phrase:
            self.playback.emit(self.phrase)
        self.phrase.clear()
        self.playback.finish()

    # played_ms: Source frames already retired on Cody, converted to milliseconds by the gateway.
    # Exceptions: None.
    def interrupt(self, played_ms):
        self.interrupted.set()
        self.playback.clear()
        self.phrase.clear()

    # input_sample: Firmware microphone sample at the start of the new utterance.
    # Exceptions: None. The echo provider has no in-flight model generation.
    def interrupt_live(self, input_sample):
        self.interrupt(0)

    # No parameters. Release uncommitted fixture input.
    # Exceptions: None.
    def close(self):
        self.phrase.clear()


class EchoGateway(VoiceInputServer):
    # recording: Authenticated session admitted by the production UDP decoder.
    # Exceptions: None.
    def open_conversation(self, recording):
        recording.playback = VoicePlayback()
        recording.conversation = EchoConversation(recording.purpose, recording.playback)
        self.latest = recording.conversation


class NativeVoiceFixture:
    """Own one optional native voice binding, its callback lifetimes and two private UDP sockets."""

    gateway_type = EchoGateway

    # device: Bootstrapped native runtime with a real-time host clock.
    # delay_ms: Deterministic base delay for gateway replies, in milliseconds.
    # jitter_ms: Maximum variation in simulated downlink delays.
    # drop_audio: Drop exactly one data-bearing playback reply to exercise retransmission.
    # Exceptions: Setup or ABI failures propagate after local resources are released.
    def __init__(self, device, *, delay_ms=40, jitter_ms=6, drop_audio=False):
        if device.deterministic_clock or not 0 <= jitter_ms <= delay_ms <= 250:
            raise ValueError("Voice simulation requires a running clock and 0..250 ms network delay")
        self.api = device.api
        self.delay = delay_ms / 1000
        self.jitter = jitter_ms / 1000
        self.drop_audio = drop_audio
        self.dropped_audio = 0
        self.replies = 0
        self.delayed = []
        self.error = None
        self.stop = threading.Event()
        self.enabled = False
        self.resources = ExitStack()
        try:
            self.host = self.resources.enter_context(socket.socket(socket.AF_INET, socket.SOCK_DGRAM))
            self.client = self.resources.enter_context(socket.socket(socket.AF_INET, socket.SOCK_DGRAM))
            for endpoint in (self.host, self.client):
                endpoint.bind((LOOPBACK, 0))
                endpoint.setblocking(False)
            self.client_address = self.client.getsockname()
            self.client.connect(self.host.getsockname())
            self.key, self.presence = secrets.token_bytes(32), secrets.token_hex(16)
            self.responder = SimpleNamespace(_event_lock=threading.Lock(), _event_peers={})
            self.receiver = self.gateway_type(self.responder)
            self.receiver.socket, self.receiver.cipher = self.host, load_cipher()
            self._refresh_peer()
            self.crypto_callback = Crypto(self._crypto)
            self.datagram_callback = Datagram(self._datagram)
            self.api.cody_host_voice_enable.argtypes = [BYTE, C.c_char_p, Crypto, Datagram]
            self.api.cody_host_voice_step.argtypes = [C.POINTER(C.c_int16), C.c_size_t, C.c_uint32]
            self.api.cody_host_voice_state.argtypes = [C.POINTER(C.c_uint32), C.POINTER(C.c_uint32)]
            self.api.cody_host_voice_action.argtypes = [C.c_uint32]
            self.api.cody_host_voice_disable.argtypes = []
            key_buffer = (C.c_ubyte * len(self.key)).from_buffer_copy(self.key)
            checked("enable synthetic voice", self.api.cody_host_voice_enable(
                key_buffer, self.presence.encode("ascii"), self.crypto_callback, self.datagram_callback))
            self.enabled = True
            self.worker = threading.Thread(target=self._run, name="Cody-Studio-voice", daemon=True)
            self.worker.start()
        except BaseException:
            if self.enabled:
                self.api.cody_host_voice_disable()
            self.resources.close()
            raise

    # No parameters. Publish liveness only for this isolated simulated peer.
    # Exceptions: None.
    def _refresh_peer(self):
        self.responder._event_peers[DEVICE_ID] = EventPeer(self.presence, self.key, self.client_address, time.monotonic())

    # op: Native HMAC, AES-GCM encrypt or AES-GCM decrypt opcode.
    # key: Borrowed 32-byte secret.
    # nonce: Borrowed AEAD nonce; unused for HMAC.
    # packet: Contiguous authenticated header and data.
    # aad_size: Number of authenticated header bytes.
    # input_size: Bytes following the header.
    # output: Native output buffer.
    # capacity: Exact output capacity.
    # Exceptions: Callback failures return -1 and are reported by the fixture.
    def _crypto(self, op, key, nonce, packet, aad_size, input_size, output, capacity):
        try:
            data = C.string_at(packet, aad_size + input_size)
            secret = C.string_at(key, 32)
            if op == 0:
                result = hmac.digest(secret, data, hashlib.sha256)
            elif op in (1, 2):
                cipher = self.receiver.cipher(secret)
                operation = cipher.encrypt if op == 1 else cipher.decrypt
                result = operation(C.string_at(nonce, 12), data[aad_size:], data[:aad_size])
            else:
                raise ValueError("Unknown synthetic crypto operation")
            if len(result) > capacity:
                raise ValueError("Native crypto result exceeds capacity")
            C.memmove(output, result, len(result))
            return len(result)
        except Exception as error:
            self.error = error
            return -1

    # op: Firmware socket send or receive.
    # data: Borrowed native datagram buffer.
    # size: Sent payload size or receive capacity.
    # Exceptions: Captured inside the callback and surfaced to the host.
    def _datagram(self, op, data, size):
        try:
            if op == 0:
                return self.client.send(C.string_at(data, size))
            if op != 1:
                raise ValueError("Unknown synthetic socket operation")
            if not self.delayed or self.delayed[0][0] > time.monotonic():
                return -2
            _, _, packet = heapq.heappop(self.delayed)
            if len(packet) > size:
                raise ValueError("Native datagram result exceeds capacity")
            C.memmove(data, packet, len(packet))
            return len(packet)
        except BlockingIOError:
            return -2
        except Exception as error:
            self.error = error
            return -1

    # No parameters. Deliver only private peer traffic. The connected client filters its source.
    # Exceptions: Unexpected endpoints, malformed data or backlog overflow fail the simulation.
    def _pump(self):
        for _ in range(64):
            try:
                packet, peer = self.host.recvfrom(2048)
            except BlockingIOError:
                break
            if peer != self.client_address:
                continue
            self.receiver.accept(packet, peer)
        for _ in range(64):
            try:
                packet = self.client.recv(2048)
            except BlockingIOError:
                break
            flag = HEADER.unpack_from(packet)[5]
            if self.drop_audio and not self.dropped_audio and flag == 5 and len(packet) > HEADER.size + 32:
                self.dropped_audio += 1
                continue
            if len(self.delayed) >= 256:
                raise RuntimeError("Simulated downlink queue overflow")
            self.replies += 1
            variation = (self.replies % 3 - 1) * self.jitter
            heapq.heappush(self.delayed, (time.monotonic() + self.delay + variation, self.replies, packet))

    # frame: Source frame index in the current acquisition.
    # Returns a borrowed 20 ms synthetic microphone block and its fixture VAD state.
    # Exceptions: None.
    def microphone(self, frame):
        speaking = frame % 150 < 45
        return (TONE if speaking else SILENCE), speaking

    # No parameters. The simulated microphone supplies 20 ms PCM blocks on a monotonic clock.
    # Exceptions: Retains the first firmware, crypto or transport failure for the owner.
    def _run(self):
        next_frame = 0.0
        next_presence = 0.0
        frame = 0
        try:
            while not self.stop.is_set():
                now = time.monotonic()
                if now >= next_presence:
                    self._refresh_peer()
                    next_presence = now + 1
                self._pump()
                phase, _ = self.state()
                block = None
                speaking = False
                if now >= next_frame:
                    block, speaking = self.microphone(frame) if phase == 1 else (SILENCE, False)
                    frame = frame + 1 if phase == 1 else 0
                    next_frame = max(next_frame + 0.020, now)
                result = self.api.cody_host_voice_step(block, 320 if block is not None else 0, speaking)
                if self.error is not None:
                    raise self.error
                checked("step synthetic voice", result)
                self.stop.wait(.005)
        except Exception as error:
            self.error = error
            self.stop.set()

    # No parameters. Return the firmware capture phase and actual reply-playing flag.
    # Exceptions: Reports native observation errors.
    def state(self):
        phase, playing = C.c_uint32(), C.c_uint32()
        checked("synthetic voice state", self.api.cody_host_voice_state(C.byref(phase), C.byref(playing)))
        return phase.value, bool(playing.value)

    # action: Explicit fixture input routed through the firmware voice API.
    # Exceptions: Preserves firmware admission failures.
    def action(self, action):
        checked("synthetic voice action", self.api.cody_host_voice_action(action))

    # No parameters. Native callbacks remain referenced until their worker has retired.
    # Exceptions: Raises if the worker cannot stop or the native adapter rejects release.
    def close(self):
        if not self.enabled:
            return
        self.stop.set()
        self.worker.join(timeout=3)
        if self.worker.is_alive():
            raise RuntimeError("Synthetic voice transport did not stop")
        try:
            checked("disable synthetic voice", self.api.cody_host_voice_disable())
            self.enabled = False
            self.receiver.close()
        finally:
            self.resources.close()
