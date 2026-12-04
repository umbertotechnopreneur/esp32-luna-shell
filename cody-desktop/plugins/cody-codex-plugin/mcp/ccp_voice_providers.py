"""OpenAI wire protocols for recorded questions and real-time conversation."""

from __future__ import annotations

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


class LiveProtocol:
    url = "wss://api.openai.com/v1/live/sessions"

    # owner: Conversation callbacks and terminal controls.
    # Exceptions: None.
    def __init__(self, owner):
        self.owner = owner
        self.ready = False
        self.done = False
        self.closing = False
        self.input_text_end_ms = 0
        self.interrupted_at_input_ms = None
        self.output_gap = False
        self.active_output = False
        self.quiet_samples = 0
        self.last_output = None

    # send: Worker-owned WebSocket text sender.
    # Exceptions: Transport failures propagate.
    def start(self, send):
        send_event(send, "session.start", session={
            "model": "gpt-live-1.1", "store": False, "instructions": STYLE,
            "audio": {"format": {"type": "audio/pcm", "rate": 16000}, "output": {"voice": "marin"}},
        })

    # send: Worker-owned WebSocket text sender.
    # pcm: Ordered PCM16LE microphone bytes at the session's declared 16 kHz.
    # Exceptions: Transport failures propagate.
    def feed(self, send, pcm):
        send_event(send, "session.input_audio.append", audio=base64.b64encode(pcm).decode("ascii"))

    # send: Worker-owned WebSocket text sender.
    # Exceptions: Transport failures propagate.
    def finish(self, send):
        if not self.closing:
            self.closing = True
            self.end_segment()
            send_event(send, "session.close")

    # send: Worker-owned WebSocket sender for the documented Live steering event.
    # played_ms: Device playback duration. Live does not accept a truncation timestamp.
    # Exceptions: Transport errors propagate.
    def interrupt(self, send, played_ms):
        if self.interrupted_at_input_ms is not None:
            return
        self.interrupted_at_input_ms = self.input_text_end_ms
        self.output_gap = False
        self.active_output = False
        self.quiet_samples = 0
        self.last_output = time.monotonic()
        send_event(send, "session.instructions.append", delegation_id=None, content=(
            "The caller interrupted. Stop the previous answer and listen to the caller. "
            "Respond naturally to their new utterance."
        ))

    # No parameters. Release the local playback segment or observe a gap while muted.
    # Exceptions: Callback errors propagate.
    def end_segment(self):
        was_playing = self.active_output
        self.active_output = False
        self.quiet_samples = 0
        self.last_output = None
        self.output_gap = True
        if was_playing:
            self.owner.turn_done()

    # now: Current monotonic clock value for the output stream.
    # Exceptions: Callback errors propagate.
    def tick(self, now):
        if self.last_output is not None and now - self.last_output >= OUTPUT_GAP_SECONDS:
            self.end_segment()

    # pcm: Provider PCM16LE. Analyze 20 ms slices even when a message contains several frames.
    # Exceptions: Callback errors propagate.
    def audio(self, pcm):
        for start in range(0, len(pcm), OUTPUT_FRAME_BYTES):
            frame = pcm[start:start + OUTPUT_FRAME_BYTES]
            silent = all(abs(value) <= 16 for (value,) in struct.iter_unpack("<h", frame))
            if silent:
                self.quiet_samples += len(frame) // 2
                if self.quiet_samples >= QUIET_FRAMES:
                    self.end_segment()
                    continue
            else:
                self.quiet_samples = 0
                self.last_output = time.monotonic()
                # Primary Live PCM has no turn IDs. A steering acknowledgment or
                # a gap alone cannot open the local player after an interruption.
                if (self.interrupted_at_input_ms is not None and self.output_gap
                        and self.input_text_end_ms > self.interrupted_at_input_ms):
                    self.interrupted_at_input_ms = None
                self.output_gap = False
                self.active_output = self.interrupted_at_input_ms is None
            if self.active_output:
                self.owner.play(frame)

    # send: Worker-owned WebSocket text sender.
    # event: Validated Live event.
    # Exceptions: Invalid messages and callback errors propagate.
    def handle(self, send, event):
        kind = event["type"]
        if kind == "session.started":
            self.ready = True
        elif kind == "session.closed":
            self.end_segment()
            if not self.closing:
                self.owner.clear_output()
                raise VoiceProtocolError("The voice provider closed the Live session")
            self.done = True
        elif kind == "session.output_audio.delta" and not self.closing:
            self.audio(audio_bytes(event))
        elif kind == "session.input_transcript.delta" and not self.closing:
            if event["delta"].strip():
                self.input_text_end_ms = max(self.input_text_end_ms, event["end_ms"])
