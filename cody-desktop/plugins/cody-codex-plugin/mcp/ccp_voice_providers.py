"""OpenAI wire protocols for recorded questions and real-time conversation."""

from __future__ import annotations

from collections import deque
import base64
import json
import struct
import time
import uuid

from ccp_voice_pcm import PcmRateConverter

STYLE = (
    "You are a conversational voice assistant speaking through Cody. Be helpful and concise. "
    "Reply in the caller's language unless they ask for a different one. Answer directly "
    "without delegating to an external tool. Be clear when information is uncertain and do not "
    "claim to have performed external actions."
)
OUTPUT_FRAME_BYTES = 640
QUIET_FRAMES = 6400
OUTPUT_GAP_SECONDS = 0.65


class VoiceProtocolError(RuntimeError):
    """A message safe to present to the device owner."""


# send: Worker-owned WebSocket text sender.
# event_type: The public provider event discriminator.
# fields: JSON-compatible event payload.
# Exceptions: Transport or serialization errors propagate to the session worker.
def send_event(send, event_type, **fields):
    send(json.dumps({"type": event_type, "event_id": uuid.uuid4().hex, **fields},
                    ensure_ascii=False, separators=(",", ":")))


# event: JSON envelope decoded within the transport message size limit.
# Exceptions: ValueError if base64 is malformed or samples are truncated.
def audio_bytes(event):
    pcm = base64.b64decode(event["delta"], validate=True)
    if len(pcm) % 2:
        raise ValueError("Incomplete provider PCM sample")
    return pcm


class AskProtocol:
    url = "wss://api.openai.com/v1/realtime?model=gpt-realtime-2.1-mini"

    # owner: Local playback and terminal callbacks.
    # transcript: Completed speech-to-text result, carried as an ordinary user message.
    # Exceptions: None.
    def __init__(self, owner, transcript):
        self.owner = owner
        self.transcript = transcript
        self.ready = False
        self.done = False
        self.item_id = ""
        self.content_index = 0
        self.sent_audio_bytes = 0
        self.output_rate = PcmRateConverter(24000, 16000)
        self.response_id = ""

    # send: Worker-owned WebSocket text sender.
    # Exceptions: Propagates transport errors.
    def start(self, send):
        send_event(send, "session.update", session={
            "type": "realtime", "instructions": STYLE, "output_modalities": ["audio"],
            "audio": {"output": {"format": {"type": "audio/pcm", "rate": 24000}, "voice": "marin"}},
        })

    # send: Worker-owned WebSocket text sender.
    # played_ms: PCM duration actually played by Cody for this response.
    # Exceptions: Transport errors propagate.
    def interrupt(self, send, played_ms):
        if self.response_id:
            send_event(send, "response.cancel", response_id=self.response_id)
        if self.item_id:
            send_event(send, "conversation.item.truncate", item_id=self.item_id,
                       content_index=self.content_index, audio_end_ms=min(played_ms, self.sent_audio_bytes // 48))
        self.done = True

    # send: Worker-owned WebSocket text sender.
    # event: Validated event envelope.
    # Exceptions: VoiceProtocolError for incomplete or empty spoken responses.
    def handle(self, send, event):
        kind = event["type"]
        if kind == "session.updated" and not self.ready:
            send_event(send, "conversation.item.create", item={
                "type": "message", "role": "user",
                "content": [{"type": "input_text", "text": self.transcript}],
            })
            self.transcript = ""
            send_event(send, "response.create", response={"tool_choice": "none", "output_modalities": ["audio"]})
            self.ready = True
        elif kind == "response.created":
            self.response_id = event["response"]["id"]
        elif kind == "response.output_audio.delta":
            pcm = audio_bytes(event)
            self.item_id = event["item_id"]
            self.content_index = event["content_index"]
            self.sent_audio_bytes += len(pcm)
            self.owner.play(self.output_rate.convert(pcm))
        elif kind == "response.done":
            self.response_id = ""
            if event["response"].get("status") != "completed":
                raise VoiceProtocolError("The voice provider did not complete the response")
            if not self.sent_audio_bytes:
                raise VoiceProtocolError("The voice provider returned no spoken answer")
            self.done = True


class LiveHistory:
    """Session-local transcript fragments, indexed by absolute microphone sample time."""

    # No parameters. Released with the single in-memory conversation worker.
    def __init__(self):
        self.fragments = deque()
        self.bytes = 0

    # role: Original speaker identity.
    # event: Public transcript delta and its provider session interval.
    # origin: First microphone sample of the connection that delivered the delta.
    # Exceptions: Malformed optional history is skipped without changing audio delivery.
    def append(self, role, event, origin):
        text = event.get("delta")
        start, end = event.get("start_ms"), event.get("end_ms")
        if not isinstance(text, str) or not text or type(start) is not int or type(end) is not int or not 0 <= start <= end:
            return
        size = len(text.encode("utf-8"))
        if size > 4096:
            return
        self.fragments.append((origin + 16 * start, origin + 16 * end, role, text, size))
        self.bytes += size
        while self.bytes > 4096 or len(self.fragments) > 64:
            self.bytes -= self.fragments.popleft()[-1]

    # cutoff: Absolute capture onset. Replayed caller speech must not also be seeded as text.
    # Exceptions: None. Keep original roles and delta whitespace, ordered by provider timestamps.
    def before(self, cutoff):
        kept = [fragment for fragment in self.fragments if fragment[1] <= cutoff]
        kept.sort(key=lambda fragment: fragment[0])
        self.fragments = deque(kept)
        self.bytes = sum(fragment[-1] for fragment in kept)
        messages = []
        for _, _, role, text, _ in kept:
            if messages and messages[-1]["role"] == role:
                messages[-1]["content"][0]["text"] += text
            else:
                part = "input_text" if role == "user" else "output_text"
                messages.append({"type": "message", "role": role, "content": [{"type": part, "text": text}]})
        return messages


class LiveProtocol:
    url = "wss://api.openai.com/v1/live/sessions"

    # owner: Conversation callbacks which check the generation under the playback lock.
    # generation: Unique identity for this WebSocket.
    # origin: First replayed microphone sample, measured from the initial device START.
    # history: Bounded transcript shared only between sockets of this one conversation.
    # Exceptions: None.
    def __init__(self, owner, generation, origin, history):
        self.owner = owner
        self.generation = generation
        self.origin = origin
        self.history = history
        self.ready = self.done = self.closing = False
        self.active_output = False
        self.quiet_samples = 0
        self.last_output = None

    # send: Worker-owned WebSocket text sender.
    # Exceptions: Transport failures propagate.
    def start(self, send):
        session = {
            "model": "gpt-live-1.1", "store": False, "instructions": STYLE,
            "audio": {"format": {"type": "audio/pcm", "rate": 16000}, "output": {"voice": "marin"}},
        }
        if self.generation:
            session["instructions"] += " The caller interrupted. Listen for their new question before replying."
            prior = self.history.before(self.origin)
            if prior:
                session["input"] = prior
        send_event(send, "session.start", session=session)

    # send: Worker-owned WebSocket text sender.
    # pcm: Contiguous mono PCM for this generation, beginning exactly at origin.
    # Exceptions: Transport failures propagate.
    def feed(self, send, pcm):
        send_event(send, "session.input_audio.append", audio=base64.b64encode(pcm).decode("ascii"))

    # send: Worker-owned WebSocket text sender.
    # Exceptions: Transport failures propagate.
    def finish(self, send):
        if not self.closing:
            self.closing = True
            self.active_output = False
            send_event(send, "session.close")

    # No parameters. The gap releases the speaker, independently of turn identity.
    # Exceptions: Playback callback errors propagate.
    def end_segment(self):
        if self.active_output:
            self.owner.turn_done(self.generation)
        self.active_output = False
        self.quiet_samples = 0
        self.last_output = None

    # now: Current monotonic time.
    # Exceptions: Callback errors propagate.
    def tick(self, now):
        if self.last_output is not None and now - self.last_output >= OUTPUT_GAP_SECONDS:
            self.end_segment()

    # pcm: PCM16LE belonging exclusively to this connection.
    # Exceptions: Playback callback errors propagate.
    def audio(self, pcm):
        for start in range(0, len(pcm), OUTPUT_FRAME_BYTES):
            frame = pcm[start:start + OUTPUT_FRAME_BYTES]
            if all(abs(value) <= 16 for (value,) in struct.iter_unpack("<h", frame)):
                self.quiet_samples += len(frame) // 2
                if self.quiet_samples >= QUIET_FRAMES:
                    self.end_segment()
            else:
                self.quiet_samples = 0
                self.last_output = time.monotonic()
                self.active_output = True
            if self.active_output:
                self.owner.play(frame, self.generation)

    # send: Worker-owned WebSocket sender.
    # event: Validated Live event.
    # Exceptions: Unexpected provider closure or malformed audio propagate to the worker.
    def handle(self, send, event):
        kind = event["type"]
        if kind == "session.started":
            self.ready = True
        elif kind == "session.closed":
            if not self.closing:
                raise VoiceProtocolError("The voice provider closed the Live session")
            self.done = True
        elif not self.closing:
            if kind == "session.output_audio.delta":
                self.audio(audio_bytes(event))
            elif kind in ("session.input_transcript.delta", "session.output_transcript.delta"):
                role = "user" if kind == "session.input_transcript.delta" else "assistant"
                self.history.append(role, event, self.origin)
