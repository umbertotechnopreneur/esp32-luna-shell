"""Per-user settings owned by the local Cody broker."""

import json
import os
import tempfile
import threading

from ccp_audio_config import unique_fields

MODES = {"note": "CODY_WORK_NOTES", "ask": "CODY_VOICE_ASK", "live": "CODY_VOICE_LIVE"}


class VoiceSettings:
    # directory: Existing private CCP runtime directory.
    # Exceptions: None until settings are read or changed.
    def __init__(self, directory):
        self.path = directory / "voice-settings.json"
        self.lock = threading.Lock()

    # No parameters. Caller holds the settings lock.
    # Raises ValueError or OSError for invalid or inaccessible settings.
    def _load(self):
        try:
            with self.path.open("rb") as stream:
                raw = stream.read(1025)
        except FileNotFoundError:
            return {}
        if len(raw) > 1024:
            raise ValueError("Voice settings exceed their storage bound")
        data = json.loads(raw, object_pairs_hook=unique_fields)
        if not isinstance(data, dict) or not data.keys() <= MODES.keys() or any(type(value) is not bool for value in data.values()):
            raise ValueError("Voice settings contain unsupported values")
        return data

    # mode: Exact voice mode. Configuration errors close audio admission.
    # Exceptions: None. The GUI gets the original error from snapshot().
    def enabled(self, mode):
        try:
            return self.snapshot()[mode]
        except (OSError, ValueError):
            return False

    # No parameters. Persisted choices take precedence over the process defaults.
    # Raises ValueError or OSError for invalid or inaccessible settings.
    def snapshot(self):
        with self.lock:
            stored = self._load()
            return {mode: stored.get(mode, os.environ.get(env) == "1") for mode, env in MODES.items()}

    # mode: Exact selected voice mode.
    # enabled: User's explicit desired value.
    # Raises ValueError or OSError; a failed write preserves the existing file.
    def set(self, mode, enabled):
        if not isinstance(mode, str) or mode not in MODES or type(enabled) is not bool:
            raise ValueError("Choose a voice mode and an on/off value")
        with self.lock:
            settings = self._load()
            settings[mode] = enabled
            self.path.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
            staged = None
            try:
                with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=self.path.parent, delete=False) as output:
                    staged = output.name
                    json.dump(settings, output)
                    output.flush()
                    os.fsync(output.fileno())
                os.replace(staged, self.path)
                staged = None
            finally:
                if staged is not None:
                    os.unlink(staged)
