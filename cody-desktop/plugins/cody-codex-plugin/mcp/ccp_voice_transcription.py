"""Transcribe one in-memory Cody question with the OpenAI Audio API."""

from __future__ import annotations

from contextlib import closing
import http.client
import io
import json
import re
import secrets
import select
import ssl
import time
import wave

from ccp_voice_providers import VoiceProtocolError

PCM_RATE = 16000
QUESTION_PCM_BYTES = 60 * PCM_RATE * 2
RESPONSE_BYTES = 256 * 1024
TRANSCRIPT_LIMIT = 24000
NETWORK_TIMEOUT_SECONDS = 20
CANCEL_POLL_SECONDS = 0.1


class TranscriptionReader(io.RawIOBase):
    # transport: Borrowed TLS transport. The request owns its lifetime after the HTTP response is detached.
    def __init__(self, transport):
        self.transport = transport

    # No parameters. The HTTP parser accepts a buffered read-only stream.
    def readable(self):
        return True

    # buffer: Writable destination from the HTTP parser.
    # Exceptions: Socket errors, deadline and cancellation propagate without consuming a partial HTTP frame.
    def readinto(self, buffer):
        return self.transport.transfer(lambda: self.transport.wire.recv_into(buffer))


class TranscriptionSocket:
    # wire: Worker-owned nonblocking TLS socket.
    # stopped: Cancellation event read before each socket operation.
    def __init__(self, wire, stopped):
        self.wire = wire
        self.stopped = stopped

    # operation: One nonblocking TLS handshake, receive or send.
    # deadline: Optional monotonic deadline shared by all partial writes of one request buffer.
    # Exceptions: Preserves socket errors, timeout or cancellation.
    def transfer(self, operation, deadline=None):
        if deadline is None:
            deadline = time.monotonic() + NETWORK_TIMEOUT_SECONDS
        while not self.stopped.is_set():
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError("Cody transcription I/O timed out")
            try:
                return operation()
            except ssl.SSLWantReadError:
                readers, writers = [self.wire], []
            except ssl.SSLWantWriteError:
                readers, writers = [], [self.wire]
            select.select(readers, writers, [], min(remaining, CANCEL_POLL_SECONDS))
        raise InterruptedError("Cody stopped transcription")

    # data: Encoded request headers or body. Partial writes advance only accepted bytes.
    # Exceptions: Preserves original transport, timeout and cancellation errors.
    def sendall(self, data):
        pending = memoryview(data)
        deadline = time.monotonic() + NETWORK_TIMEOUT_SECONDS
        while pending:
            sent = self.transfer(lambda: self.wire.send(pending), deadline)
            if sent == 0:
                raise ConnectionError("Cody transcription socket closed during upload")
            pending = pending[sent:]

    # mode: HTTPResponse requests a binary reader over the borrowed transport.
    # Exceptions: ValueError for an unsupported stream mode.
    def makefile(self, mode):
        if mode != "rb":
            raise ValueError("Cody transcription only supports binary HTTP reads")
        return io.BufferedReader(TranscriptionReader(self))

    # No parameters. HTTPConnection may detach on Connection: close before the body is consumed.
    # The transcription worker closes the owned TLS socket after the response.
    def close(self):
        pass


class TranscriptionConnection(http.client.HTTPConnection):
    # stopped: Cancellation event observed by the worker throughout the HTTPS exchange.
    def __init__(self, stopped):
        super().__init__("api.openai.com", port=443, timeout=NETWORK_TIMEOUT_SECONDS)
        self.stopped = stopped
        self.wire = None

    # No parameters. TCP dialing is time-bounded by HTTPConnection; TLS and HTTP check cancellation.
    # Exceptions: DNS/TCP/TLS errors and cancellation propagate to the worker.
    def connect(self):
        if self.stopped.is_set():
            raise InterruptedError("Cody stopped transcription")
        context = ssl.create_default_context()
        context.set_alpn_protocols(["http/1.1"])
        super().connect()
        self.sock.setblocking(False)
        self.wire = context.wrap_socket(self.sock, server_hostname=self.host, do_handshake_on_connect=False)
        self.sock = TranscriptionSocket(self.wire, self.stopped)
        self.sock.transfer(self.wire.do_handshake)

    # No parameters. Close the wire after any detached HTTP response is closed.
    # Exceptions: Socket close failures retain their original cause.
    def close_wire(self):
        try:
            self.close()
        finally:
            if self.wire is not None:
                self.wire.close()
                self.wire = None


# pcm: One completed 16 kHz mono PCM16LE recording. Audio and text stay in memory.
# key: Existing OPENAI_API_KEY value. Never included in diagnostics.
# stopped: Worker cancellation event. A committed HTTPS request may still finish at the provider.
# Exceptions: VoiceProtocolError for malformed audio, transport errors and rejected responses.
def transcribe_question(pcm: bytes, key: str, stopped) -> str:
    if len(pcm) < PCM_RATE * 2 // 10:
        raise VoiceProtocolError("The spoken question must contain at least 100 ms of audio")
    if len(pcm) > QUESTION_PCM_BYTES or len(pcm) % 2:
        raise VoiceProtocolError("The spoken question exceeds the audio limit or has incomplete samples")

    audio = io.BytesIO()
    with wave.open(audio, "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(PCM_RATE)
        wav.writeframes(pcm)
    boundary = "cody-" + secrets.token_hex(24)
    prefix = (
        f'--{boundary}\r\nContent-Disposition: form-data; name="model"\r\n\r\ngpt-transcribe\r\n'
        f'--{boundary}\r\nContent-Disposition: form-data; name="file"; filename="question.wav"\r\n'
        'Content-Type: audio/wav\r\n\r\n'
    ).encode("ascii")
    body = prefix + audio.getvalue() + f"\r\n--{boundary}--\r\n".encode("ascii")
    if stopped.is_set():
        return ""
    connection = TranscriptionConnection(stopped)
    try:
        connection.connect()
        if stopped.is_set():
            return ""
        connection.request("POST", "/v1/audio/transcriptions", body=body, headers={
            "Authorization": "Bearer " + key,
            "Content-Type": "multipart/form-data; boundary=" + boundary,
        })
        # The response can retain the reader after HTTPConnection detaches it.
        with closing(connection.getresponse()) as response:
            raw = response.read(RESPONSE_BYTES + 1)
        if stopped.is_set():
            return ""
        if len(raw) > RESPONSE_BYTES:
            raise VoiceProtocolError("Transcription response exceeds the supported size")
        if not 200 <= response.status < 300:
            reason = f"Transcription provider returned HTTP {response.status}"
            try:
                code = json.loads(raw).get("error", {}).get("code")
                if isinstance(code, str) and re.fullmatch(r"[A-Za-z0-9_.-]{1,80}", code):
                    reason += f" ({code})"
            except (ValueError, AttributeError, UnicodeError):
                pass
            raise VoiceProtocolError(reason)
        try:
            result = json.loads(raw).get("text")
        except (ValueError, AttributeError, UnicodeError):
            raise VoiceProtocolError("The transcription provider returned invalid JSON") from None
        if (not isinstance(result, str) or not result.strip() or len(result) > TRANSCRIPT_LIMIT
                or any(ord(character) < 32 and character not in "\r\n\t" for character in result)):
            raise VoiceProtocolError("The transcription provider returned no usable speech")
        return result.strip()
    except (OSError, http.client.HTTPException) as error:
        if stopped.is_set():
            return ""
        raise VoiceProtocolError(f"Transcription connection failed ({type(error).__name__})") from None
    finally:
        connection.close_wire()
