"""Offline Cody microphone, encrypted UDP and native mixer regression with delayed and lost replies."""

import base64
import ctypes as C
import json
import os
import re
import struct
import subprocess
import math
from pathlib import Path
import sys
import tempfile
import time
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "cody-device/simulator/windows"))
from cody_external_peer import external_peer_root


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "cody-device/simulator/windows"))
# The selected plugin supplies every gateway import in the explicit external smoke.
provider_plugin = None
check_mode = None
provider_args = sys.argv[1:] if __name__ == "__main__" else []
if provider_args[:1] in (["--installed-openai"], ["--source-openai"]):
    installed = provider_args.pop(0) == "--installed-openai"
    if installed and not provider_args:
        raise SystemExit("--installed-openai requires the installed plugin directory")
    provider_plugin = (Path(provider_args.pop(0)).resolve(strict=True) if installed else
                       external_peer_root())
    if len(provider_args) > 1 or (provider_args and provider_args[0] not in ("ask", "live")):
        raise SystemExit("Choose ask or live, or omit the mode to check both")
    check_mode = provider_args[0] if provider_args else None
    provider_mcp = provider_plugin / "mcp"
    manifest = json.loads((provider_plugin / ".codex-plugin/plugin.json").read_text(encoding="utf-8"))
    if manifest["name"] != "cody-codex-plugin" or not (provider_mcp / "ccp_voice_input.py").is_file():
        raise SystemExit("The selected path must contain the Cody plugin")
    provider_label = f"{'Installed Cody' if installed else 'Cody worktree'} {manifest['version']}"
    sys.dont_write_bytecode = True
    sys.path.insert(0, str(provider_mcp))
    import ccp_voice_input
    import ccp_server

from cody_native_device import NativeDevice
from cody_native_snapshot import checked
from cody_native_voice import BLOCK, SILENCE, NativeVoiceFixture
from cody_studio_audio import AudioProbe


# fixture: Running native microphone and loopback gateway.
# description: Name included in the timeout diagnostic.
# condition: Reads actual native state or observed gateway progress.
# seconds: Wall-clock deadline, including the simulated link delay.
# Exceptions: A fixture error propagates immediately; a stalled path raises AssertionError.
def wait_for(fixture, description, condition, seconds=7):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        if fixture.error is not None:
            raise fixture.error
        if condition():
            return
        phase, _ = fixture.state()
        if phase in (7, 8):
            raise AssertionError(f"{description}: firmware reported phase {phase}")
        time.sleep(.010)
    raise AssertionError(f"{description}: timed out in {fixture.state()}, {fixture.replies} gateway replies")


# api: Verified native test sink exports.
# Returns the stored effective PCM and its actual clock.
# Exceptions: Rejects incomplete native readback.
def waveform(api):
    probe = AudioProbe()
    query = api.cody_host_audio_test_snapshot
    query.argtypes, query.restype = [C.POINTER(AudioProbe), C.c_size_t], C.c_int
    checked("voice probe snapshot", query(C.byref(probe), C.sizeof(probe)))
    if probe.abi != 1 or probe.size != C.sizeof(probe) or probe.truncated:
        raise AssertionError("Native PCM probe was truncated or incompatible")
    # Leave room for newly retired audio between query and copy.
    capacity = max(1, probe.stored_frames + 16000)
    samples = (C.c_int16 * capacity)()
    written = C.c_size_t()
    read = api.cody_host_audio_test_read
    read.argtypes, read.restype = [C.POINTER(C.c_int16), C.c_size_t, C.POINTER(C.c_size_t)], C.c_int
    checked("voice PCM readback", read(samples, capacity, C.byref(written)))
    return samples[:written.value], probe.last_rate


# samples: Real effective output recorded after the native mixer, software mute and volume.
# rate: Measured transport clock in Hz.
# Returns longest consecutive duration of the synthetic 600 Hz microphone signal.
# Exceptions: None; absent or silent output has zero matching duration.
def longest_tone(samples, rate):
    if not rate:
        return 0.0
    length = rate // 50
    sine = [math.sin(2 * math.pi * 600 * i / rate) for i in range(length)]
    cosine = [math.cos(2 * math.pi * 600 * i / rate) for i in range(length)]
    longest = current = 0
    for offset in range(0, len(samples) - length + 1, length):
        block = samples[offset:offset + length]
        power = sum(x*x for x in block)
        x = sum(a*b for a, b in zip(block, sine))
        y = sum(a*b for a, b in zip(block, cosine))
        current = current + length if power and 2*(x*x+y*y) >= .85*length*power else 0
        longest = max(longest, current)
    return longest / rate


# device: Isolated test-probe device whose UI thread is not running.
# Exceptions: Propagates the same clock and settings errors as an interactive startup.
def prepare_test_device(device):
    snapshot = device.read_snapshot()
    snapshot["clock"] = {"epoch_seconds": 1794744000, "utc_offset_minutes": 0}  # 2026-11-15 12:00 UTC
    device.apply_snapshot(snapshot)
    bootstrap = device.api.cody_host_cody_settings_bootstrap
    bootstrap.argtypes, bootstrap.restype = [C.POINTER(C.c_int)], C.c_int
    output_error = C.c_int()
    checked("isolated Cody settings bootstrap", bootstrap(C.byref(output_error)))
    checked("isolated Cody output policy", output_error.value)


class ConversationPlayback(unittest.TestCase):
    # No parameters. One process owns a native device for the entire Ask/Live lifecycle.
    # Exceptions: AssertionError on missing audio, interruption, network recovery or release.
    def test_ask_and_live_with_delayed_loopback_and_a_lost_pcm_reply(self):
        base = ROOT / "artifacts/simulator"
        base.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="voice-check-", dir=base) as directory:
            device = NativeDevice({"reason": "SIMULATED-VOICE-CHECK"}, Path(directory) / "session.nvs",
                                  80, True, 1, audio_mode="test-probe")
            prepare_test_device(device)
            fixture = NativeVoiceFixture(device, delay_ms=40, jitter_ms=6, drop_audio=True)
            try:
                fixture.action(1)
                fixture.action(3)
                wait_for(fixture, "Ask capture", lambda: fixture.state()[0] == 1)
                wait_for(fixture, "Ask microphone input", lambda: len(fixture.receiver.latest.phrase) >= 24000)
                fixture.action(4)
                wait_for(fixture, "Ask speaker drain", lambda: fixture.state()[0] == 5)
                self.assertEqual(fixture.dropped_audio, 1)
                ask_pcm, ask_rate = waveform(device.api)
                ask_tone = longest_tone(ask_pcm, ask_rate)
                self.assertGreaterEqual(ask_tone, .32, "Missing continuous microphone echo at the native mixer")

                fixture.action(2)
                fixture.action(3)
                wait_for(fixture, "First Live reply", lambda: fixture.state()[1])
                # Let the mixer write a measurable prefix before the manual interruption.
                first = len(ask_pcm)
                wait_for(fixture, "Live PCM", lambda: len(waveform(device.api)[0]) - first >= 2400)
                fixture.action(5)
                wait_for(fixture, "Live interrupt at gateway", lambda: fixture.receiver.latest.interrupted.is_set())
                wait_for(fixture, "Live microphone resumes", lambda: fixture.state() == (1, False))
                wait_for(fixture, "Second Live reply", lambda: fixture.state()[1])
                fixture.action(4)
                self.assertFalse(fixture.state()[1], "Finish left the local speaker active")
                wait_for(fixture, "Live closure", lambda: fixture.state()[0] == 5)
                live_pcm, live_rate = waveform(device.api)
                live_tone = longest_tone(live_pcm[first:], live_rate)
                self.assertGreaterEqual(live_tone, .08, "Live never rendered the microphone tone")
                print(f"SIMULATED voice: Ask {ask_tone:.3f}s continuous echo, Live {live_tone:.3f}s, "
                      f"40 +/- 6 ms link, {fixture.dropped_audio} lost reply recovered; Interrupt and Finish retired.")

                fixture.action(1)
                fixture.action(3)
                wait_for(fixture, "Second Ask capture", lambda: fixture.state()[0] == 1)
                wait_for(fixture, "Second Ask microphone input", lambda: len(fixture.receiver.latest.phrase) >= 24000)
                fixture.receiver.latest.playback.fail("Synthetic provider rejection")
                fixture.action(4)
                wait_for(fixture, "Authenticated provider failure", lambda: fixture.state() == (8, False))
                print("SIMULATED voice: confirmed provider failure after Send with speaker inactive.")
            finally:
                fixture.close()


# No parameters. Render a fixed public example question in memory using Windows' installed voice.
# Exceptions: Operating system, synthesizer and malformed output errors propagate.
def synthetic_question():
    if os.name != "nt":
        raise RuntimeError("The optional installed-plugin smoke uses Windows speech synthesis")
    script = r"""
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Speech
$voice = [System.Speech.Synthesis.SpeechSynthesizer]::new()
$audio = [IO.MemoryStream]::new()
try {
    $format = [System.Speech.AudioFormat.SpeechAudioFormatInfo]::new(
        16000, [System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen,
        [System.Speech.AudioFormat.AudioChannel]::Mono)
    $voice.SetOutputToAudioStream($audio, $format)
    $voice.Speak('What color is grass? Answer with one word.')
    $voice.SetOutputToNull()
    [Console]::Write([Convert]::ToBase64String($audio.ToArray()))
} finally {
    $voice.Dispose()
    $audio.Dispose()
}
"""
    shell = Path(os.environ["SystemRoot"]) / "System32/WindowsPowerShell/v1.0/powershell.exe"
    encoded = base64.b64encode(script.encode("utf-16le")).decode("ascii")
    run = subprocess.run([str(shell), "-NoProfile", "-NonInteractive", "-EncodedCommand", encoded],
                         capture_output=True, check=True, timeout=20, creationflags=subprocess.CREATE_NO_WINDOW)
    pcm = base64.b64decode(run.stdout.strip(), validate=True)
    if not 3200 <= len(pcm) <= 320000 or len(pcm) % 2 or not any(pcm):
        raise ValueError("The synthetic speech source returned invalid PCM")
    return [BLOCK.from_buffer_copy(pcm[i:i + 640].ljust(640, b"\x00")) for i in range(0, len(pcm), 640)]


# wire: Ordered 16 kHz mono PCM16LE returned by the authenticated playback requests.
# samples: Effective PCM copied from the native mixer probe.
# rate: Actual mixer clock; the probe may resample and apply volume.
# Returns the number of matched, nonoverlapping 20 ms voiced windows, capped at three.
# Exceptions: Invalid sample encodings propagate.
def matched_reply_windows(wire, samples, rate):
    if rate < 8000 or not samples:
        return 0
    source = [n for n, in struct.iter_unpack("<h", wire)]
    source_offsets = list(range(0, 320, 4))
    sink_offsets = [round(i * rate / 16000) for i in source_offsets]
    matched = start = examined = 0
    for base in range(0, len(source) - 319, 320):
        frame = [source[base + i] for i in source_offsets]
        power = sum(x*x for x in frame)
        if power < len(frame) * 64**2 or max(frame) - min(frame) < 256:
            continue
        examined += 1
        # Coarse correlation rejects unrelated cues cheaply, full correlation
        # confirms the actual provider waveform independently of output gain.
        coarse = frame[::8]
        coarse_offsets = sink_offsets[::8]
        coarse_power = sum(x*x for x in coarse)
        for pos in range(start, len(samples) - sink_offsets[-1]):
            candidate = [samples[pos + offset] for offset in coarse_offsets]
            dot = sum(a*b for a, b in zip(coarse, candidate))
            if dot <= 0 or dot*dot < .75*coarse_power*sum(x*x for x in candidate):
                continue
            candidate = [samples[pos + offset] for offset in sink_offsets]
            dot = sum(a*b for a, b in zip(frame, candidate))
            if dot > 0 and dot*dot >= .90*power*sum(x*x for x in candidate):
                matched += 1
                start = pos + round(320 * rate / 16000)
                break
        if matched >= 3 or examined >= 16:
            break
    return matched


# receiver: Isolated gateway with at most one recording. Only public, sanitized errors are surfaced.
# Exceptions: None. Audio, provider response bodies, chat text and credentials are never selected.
def provider_diagnostic(receiver):
    with receiver.lock:
        if not receiver.records:
            return "no admitted recording"
        record = next(iter(receiver.records.values()))
        reason = (record.playback.error if record.playback else "") or record.error
        if not reason:
            return f"gateway status {record.status}, {record.received_bytes} input bytes"
        if re.fullmatch(r"[A-Za-z0-9_ .()-]{1,180}", reason) and "sk-" not in reason:
            return reason
        return "gateway reported a provider error"


# mode: Explicit Ask or Live operation, one request in a fresh native runtime.
# Exceptions: Real provider, firmware and local test-sink failures propagate.
def check_provider(mode):
    from ccp_windows import windows_user_variable
    if not os.environ.get("OPENAI_API_KEY") and os.name == "nt":
        value = windows_user_variable("OPENAI_API_KEY")
        if value:
            os.environ["OPENAI_API_KEY"] = value
    if not os.environ.get("OPENAI_API_KEY"):
        raise RuntimeError("The installed plugin requires OPENAI_API_KEY in this process")
    for name in ("ccp_voice_input", "ccp_voice_conversation", "ccp_voice_providers", "ccp_voice_transcription",
                 "ccp_voice_playback", "ccp_server"):
        if Path(sys.modules[name].__file__).resolve().parent != provider_mcp:
            raise RuntimeError("The selected plugin must own every speech module")
    blocks = synthetic_question()

    class ObservedGateway(ccp_voice_input.VoiceInputServer):
        # recording: Exact session authenticated by the installed gateway.
        # cursor: First requested device playback block. Retries use the gateway's cached reply.
        # Exceptions: Original admission and playback errors propagate.
        def pull_reply(self, recording, cursor):
            result = super().pull_reply(recording, cursor)
            for kind, pcm in result:
                if kind == ccp_voice_input.playback.PCM:
                    self.wire_samples += len(pcm) // 2
                    self.wire_prefix.extend(pcm[:max(0, 128000 - len(self.wire_prefix))])
            return result

        # responder: Private simulated peer with a fresh session key.
        # Exceptions: Original gateway initialization errors propagate.
        def __init__(self, responder):
            super().__init__(responder)
            self.wire_prefix = bytearray()
            self.wire_samples = 0

    class ProviderFixture(NativeVoiceFixture):
        gateway_type = ObservedGateway

        # frame: Position in the current synthetic recording, in 20 ms blocks.
        # Exceptions: None; keep feeding genuine digital silence after the question.
        def microphone(self, frame):
            return (blocks[frame], True) if frame < len(blocks) else (SILENCE, False)

    base = ROOT / "artifacts/simulator"
    base.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="voice-provider-", dir=base) as directory:
        device = NativeDevice({"reason": "SIMULATED-PROVIDER-VOICE"}, Path(directory) / "session.nvs",
                              80, True, 1, audio_mode="test-probe")
        prepare_test_device(device)
        fixture = ProviderFixture(device, delay_ms=1, jitter_ms=0)
        try:
            fixture.action(1 if mode == "ask" else 2)
            fixture.action(3)
            wait_for(fixture, mode + " listening", lambda: fixture.state()[0] == 1)
            with fixture.receiver.lock:
                record = next(iter(fixture.receiver.records.values()))
            wait_for(fixture, mode + " upload", lambda: record.received_bytes >= len(blocks)*640)
            if mode == "live":
                wait_for(fixture, "Live provider audio", lambda: fixture.receiver.wire_samples >= 1600, 55)
                wait_for(fixture, "Live mixer audio", lambda: matched_reply_windows(bytes(fixture.receiver.wire_prefix),
                                                                                *waveform(device.api)) == 3, 20)
            fixture.action(4)
            wait_for(fixture, mode + " completed", lambda: fixture.state()[0] == 5, 65)
            samples, rate = waveform(device.api)
            matched = matched_reply_windows(bytes(fixture.receiver.wire_prefix), samples, rate)
            if matched != 3:
                raise AssertionError(f"Only {matched}/3 spoken windows matched ({fixture.receiver.wire_samples} "
                                     f"provider samples, {len(samples)} mixer samples at {rate} Hz)")
            print(f"{provider_label} {mode}: {fixture.receiver.wire_samples} authenticated "
                  f"provider samples, {len(samples)} mixer samples, 3 distinct spoken windows matched.")
        except Exception as error:
            raise AssertionError(f"{mode}: {error}; {provider_diagnostic(fixture.receiver)}") from None
        finally:
            fixture.close()


if __name__ == "__main__":
    if provider_plugin is None:
        unittest.main()
    elif check_mode:
        check_provider(check_mode)
    else:
        failures = []
        for selected in ("ask", "live"):
            selection = ["--installed-openai", str(provider_plugin)] if installed else ["--source-openai"]
            command = [sys.executable, "-B", str(Path(__file__).resolve()), *selection, selected]
            try:
                result = subprocess.run(command, timeout=160, check=False, capture_output=True,
                                        creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0)
                if result.returncode:
                    sys.stderr.buffer.write(result.stderr)
                    failures.append(f"{selected} exit {result.returncode}")
                    continue
                prefix = f"{provider_label} {selected}: "
                receipt = next((line for line in result.stdout.decode(errors="replace").splitlines()
                                if line.startswith(prefix)), None)
                if receipt is None:
                    failures.append(f"{selected} returned no mixer receipt")
                else:
                    print(receipt, flush=True)
            except (OSError, subprocess.TimeoutExpired) as error:
                failures.append(f"{selected} {type(error).__name__}")
        if failures:
            raise SystemExit("Voice provider checks failed: " + ", ".join(failures))
