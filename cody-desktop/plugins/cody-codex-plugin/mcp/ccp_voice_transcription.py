"""Transcribe one in-memory Cody question with the OpenAI Audio API."""

from __future__ import annotations

import http.client
import io
import json
import re
import secrets
import wave

from ccp_voice_providers import VoiceProtocolError

PCM_RATE = 16000
QUESTION_PCM_BYTES = 60 * PCM_RATE * 2
RESPONSE_BYTES = 256 * 1024
TRANSCRIPT_LIMIT = 24000


# pcm: One completed 16 kHz mono PCM16LE recording. Audio and text stay in memory.
# key: Existing OPENAI_API_KEY value. Never included in diagnostics.
# stopped: Worker cancellation event. A committed HTTPS request may still finish.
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
    connection = http.client.HTTPSConnection("api.openai.com", timeout=20)
    try:
        connection.connect()
        if stopped.is_set():
            return ""
        connection.request("POST", "/v1/audio/transcriptions", body=body, headers={
            "Authorization": "Bearer " + key,
            "Content-Type": "multipart/form-data; boundary=" + boundary,
        })
        response = connection.getresponse()
        raw = response.read(RESPONSE_BYTES + 1)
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
        raise VoiceProtocolError(f"Transcription connection failed ({type(error).__name__})") from None
    finally:
        connection.close()
