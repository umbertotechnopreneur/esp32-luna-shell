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

"""Author Cody's boot, Codex, device and Muse cues."""

from array import array
from pathlib import Path
import argparse
import hashlib
from io import BytesIO
from itertools import groupby
import json
import math
import re
import struct
import sys
import wave

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from scripts.common.asset_provenance import text_source_hash
from scripts.common.cody_codex_audio import BOOT_IDENTITY, GENERATED, fields, load_selection, number, unique_mapping
from scripts.generators.generate_cody_gentle_sfx import probe_source, run_media_tool, source_sha256
from scripts.generators.generate_cody_personality_audio import note

# These clips belong exclusively to the desktop link, Codex panels and their
# remote events. Working is shared with Muse's working pose and stays local.
DESKTOP_ONLY_CUES = frozenset({
    "Reading", "Editing", "Running", "ResponseReady", "Paused", "Interrupted",
    "SessionEnded", "ConnectionLost", "ConnectionRestored", "Question",
    "AnswerReceived", "ChecksPassed", "ChecksFailed", "ApprovalRequired",
    "QuestionReminder", "BookmarkSaved", "QuestionsOpen", "ActivityOpen",
    "PcConnected", "PcLost",
})

PERSONALITY_AUDIO = ROOT / "cody-device/assets/cody/personality-icons/audio"
MUSE_SELECTION = GENERATED.parent / "muse" / "selection.json"
# These recordings already have versioned PCM and WAV masters. Only their
# existing samples enter the device catalog. IDs stay stable across reordering.
DEVICE_RECORDINGS = (
    (0x43430020, "BatteryLow", PERSONALITY_AUDIO / "low-battery.wav"),
    (0x43430021, "Charging", PERSONALITY_AUDIO / "charging.wav"),
    (0x43430022, "WifiConnected", PERSONALITY_AUDIO / "wifi-connected.wav"),
    (0x43430023, "WifiLost", PERSONALITY_AUDIO / "no-wifi.wav"),
    (0x43430024, "PcConnected", PERSONALITY_AUDIO / "codex-connected.wav"),
    (0x43430025, "PcLost", PERSONALITY_AUDIO / "no-codex.wav"),
    (0x43430026, "ProvisioningFailed", PERSONALITY_AUDIO / "confusion.wav"),
    (0x43430027, "VoiceStart", GENERATED / "voice-start.wav"),
    (0x43430028, "VoiceSend", GENERATED / "voice-send.wav"),
    (0x43430029, "VoiceQueued", GENERATED / "voice-queued.wav"),
    (0x4343002A, "VoiceUnconfirmed", GENERATED / "voice-unconfirmed.wav"),
    (0x4343002B, "VoiceFailure", GENERATED / "voice-failure.wav"),
    (0x4343002C, "VoiceCancelled", GENERATED / "voice-cancelled.wav"),
)


# path: Versioned mono 16 kHz WAV and its sibling raw PCM for a short device event.
# Raises ValueError or OSError if the format, waveform or size is inconsistent.
def read_device_recording(path):
    pcm = read_cue_wav(path, path.read_bytes(), 5600)
    if pcm != path.with_suffix(".pcm16le").read_bytes():
        raise ValueError(f"Invalid Cody device cue payload: {path}")
    return pcm


# path: Authored file identity for diagnostics.
# wav_bytes: Complete immutable WAV to decode.
# max_frames: Inclusive duration limit at 16 kHz.
# Raises ValueError or wave.Error for invalid geometry or a truncated payload.
def read_cue_wav(path, wav_bytes, max_frames):
    with wave.open(BytesIO(wav_bytes), "rb") as recording:
        frames = recording.getnframes()
        if (recording.getnchannels(), recording.getsampwidth(), recording.getframerate()) != (1, 2, 16000):
            raise ValueError(f"Invalid Cody cue format: {path}")
        pcm = recording.readframes(frames)
    if not 0 < frames <= max_frames or len(pcm) != frames * 2:
        raise ValueError(f"Invalid Cody cue payload: {path}")
    return pcm


# No parameters: loads the bounded 16 kHz edits selected for Muse artwork.
# Raises ValueError or OSError for malformed provenance, identity or waveform data.
def read_muse_recordings():
    selection = json.loads(MUSE_SELECTION.read_text(encoding="utf-8"), object_pairs_hook=unique_mapping)
    fields(selection, ("schema_version", "cues"), "Muse selection")
    if type(selection["schema_version"]) is not int or selection["schema_version"] != 1:
        raise ValueError("Unsupported Muse cue selection schema")
    if not isinstance(selection["cues"], list) or not selection["cues"]:
        raise ValueError("Muse cue selection requires recordings")
    recordings = []
    for cue in selection["cues"]:
        fields(cue, ("id", "name", "file", "source", "source_sha256", "start_s", "processing", "intent",
                    "wav_sha256"), "Muse cue")
        cue_id, name = cue["id"], cue["name"]
        if type(cue_id) is not int or not 0x43430030 <= cue_id <= 0x434300FF:
            raise ValueError(f"Invalid Muse cue ID: {cue_id!r}")
        if not isinstance(name, str) or not re.fullmatch(r"Muse[A-Z][a-z]+[ABC]", name):
            raise ValueError(f"Invalid Muse cue name: {name!r}")
        filename = f"{name[4:-1].lower()}-{name[-1].lower()}.wav"
        if cue["file"] != filename:
            raise ValueError(f"Invalid Muse cue filename for {name}")
        source = cue["source"]
        if (not isinstance(source, str) or any(part in ("", ".", "..") for part in source.split("/")) or
                any(char in source for char in ("\\", ":", "\0"))):
            raise ValueError(f"Invalid Muse master path for {name}")
        source_hash = cue["source_sha256"]
        if not isinstance(source_hash, str) or not re.fullmatch(r"[0-9a-f]{64}", source_hash):
            raise ValueError(f"Invalid Muse master hash for {name}")
        number(cue["start_s"], 0, 60, f"Muse {name} source offset")
        if any(not isinstance(cue[key], str) or not cue[key].strip() for key in ("processing", "intent")):
            raise ValueError(f"Missing Muse cue processing or intent for {name}")
        path = MUSE_SELECTION.parent / filename
        wav_bytes = path.read_bytes()
        if hashlib.sha256(wav_bytes).hexdigest() != cue["wav_sha256"]:
            raise ValueError(f"Muse WAV identity mismatch: {path}")
        # A single Pet-channel clip may last at most two seconds.
        pcm = read_cue_wav(path, wav_bytes, 32000)
        origin = {"source_file": path.relative_to(ROOT).as_posix(), "wav_sha256": cue["wav_sha256"],
                  "source_path": source, "source_sha256": source_hash, "source_start_s": cue["start_s"],
                  "processing": cue["processing"], "intent": cue["intent"]}
        recordings.append((cue_id, name, pcm, origin))
    return recordings


# name: Stable battery threshold cue. Both use the same rounded-note envelope as BatteryLow.
# Raises ValueError for any unsupported cue name.
def battery_threshold_pcm(name):
    if name == "BatteryHalf":
        duration_ms, peak = 105, 2300
        tones = ((0.0, .105, 440, -15),)
    elif name == "BatteryCritical":
        duration_ms, peak = 195, 5400
        tones = ((0.0, .067, 740, -60), (.077, .118, 395, -65))
    else:
        raise ValueError(f"Unknown battery sound: {name}")
    count = duration_ms * 16
    samples = [sum(note(index / 16000 - start, duration, pitch, glide, .08)
                   for start, duration, pitch, glide in tones) for index in range(count)]
    scale = peak / max(map(abs, samples))
    samples[0] = samples[-1] = 0
    return struct.pack(f"<{count}h", *(round(sample * scale) for sample in samples))

# values: Finite decoded mono samples at the cue's target clock.
# length: Required exact excerpt length in samples.
# rate: Decoded sample clock.
# Raises ValueError if the source window is too short or contains no usable sound.
def active_excerpt(values, length, rate):
    if len(values) < length or any(not math.isfinite(value) for value in values):
        raise ValueError("Cody action audio: source window is short or nonfinite")
    energy = sum(value * value for value in values[:length])
    best_energy = energy
    best_start = 0
    previous = 0
    for start in range(max(1, rate // 200), len(values) - length + 1, max(1, rate // 200)):
        energy -= sum(value * value for value in values[previous:start])
        energy += sum(value * value for value in values[previous + length:start + length])
        if energy > best_energy:
            best_energy = energy
            best_start = start
        previous = start
    if best_energy <= 1e-12:
        raise ValueError("Cody action audio: configured source window is silent")
    return values[best_start:best_start + length], best_start


# layer: One authored bounded source passage, pitch and envelope.
# rate: Output clock, 16000 for actions or 22050 for the boot owner.
# source: Read-only external source with verified format and identity.
# Raises ValueError or RuntimeError for source or media processing failures.
def render_layer(layer, rate, source):
    if layer["window_end_ms"] / 1000 > source["format"]["duration_seconds"]:
        raise ValueError(f"Cody action audio: window exceeds {source['relative_path']}")
    downmix = "pan=mono|c0=0.5*c0+0.5*c1" if source["format"]["channels"] == 2 else "pan=mono|c0=c0"
    pitch_clock = round(rate * layer["pitch_ratio"])
    filters = [
        f"atrim=start={layer['window_start_ms'] / 1000:.6f}:end={layer['window_end_ms'] / 1000:.6f}",
        "asetpts=PTS-STARTPTS", downmix,
        f"highpass=f={layer['highpass_hz']}:p=2", f"lowpass=f={layer['lowpass_hz']}:p=2",
        f"aresample={rate}", f"asetrate={pitch_clock}", f"aresample={rate}",
    ]
    encoded = run_media_tool("ffmpeg", [
        "-hide_banner", "-loglevel", "error", "-nostdin", "-i", str(source["path"]),
        "-map", "0:a:0", "-af", ",".join(filters), "-ac", "1", "-ar", str(rate),
        "-c:a", "pcm_f64le", "-f", "f64le", "pipe:1",
    ])
    values = array("d")
    values.frombytes(encoded)
    if sys.byteorder != "little":
        values.byteswap()
    values, trim_frames = active_excerpt(values, round(layer["duration_ms"] * rate / 1000), rate)
    attack = round(layer["fade_in_ms"] * rate / 1000)
    release = round(layer["fade_out_ms"] * rate / 1000)
    for index in range(attack):
        values[index] *= math.sin(math.pi * index / (2 * (attack - 1))) ** 2
    for index in range(release):
        values[len(values) - release + index] *= math.cos(math.pi * index / (2 * (release - 1))) ** 2
    peak = max(abs(value) for value in values)
    if peak <= 1e-10:
        raise ValueError(f"Cody action audio: silent shaped layer {source['relative_path']}")
    # Normalize layers before their explicit mix gains; source recording level is not product volume.
    values = [value / peak * layer["gain"] for value in values]
    return values, {
        **layer,
        "source_path": source["relative_path"], "source_sha256": source["sha256"],
        "source_format": source["format"], "ffmpeg_filters": filters,
        "active_excerpt_offset_frames_after_pitch": trim_frames,
        "actual_pitch_ratio": pitch_clock / rate,
        "fade_curve": "sine-squared", "normalization_gain_before_mix": 1 / peak,
    }


# cue: One named action or boot cue with an explicit target duration and level.
# sources: Verified read-only source recordings indexed by stable names.
# Raises ValueError or RuntimeError for invalid source material or failed rendering.
def render_cue(cue, sources):
    rate = cue["sample_rate_hz"]
    mixed = [0.0] * round(cue["duration_ms"] * rate / 1000)
    layers = []
    for layer in cue["layers"]:
        values, metadata = render_layer(layer, rate, sources[layer["source"]])
        offset = round(layer["offset_ms"] * rate / 1000)
        if offset + len(values) > len(mixed):
            raise ValueError(f"Cody action audio: layer exceeds the cue {cue['name']}")
        for index, value in enumerate(values):
            mixed[offset + index] += value
        layers.append(metadata)
    peak = max(abs(value) for value in mixed)
    if not math.isfinite(peak) or peak <= 1e-10:
        raise ValueError(f"Cody action audio: silent mixed cue {cue['name']}")
    gain = 32767 * 10 ** (cue["target_peak_dbfs"] / 20) / peak
    samples = [round(value * gain) for value in mixed]
    samples[0] = 0
    samples[-1] = 0
    pcm = struct.pack(f"<{len(samples)}h", *samples)
    return samples, pcm, {
        "id": cue["id"], "name": cue["name"], "slug": cue["slug"], "intent": cue["intent"],
        "sample_rate_hz": rate, "sample_count": len(samples), "pcm_bytes": len(pcm),
        "duration_ms": len(samples) * 1000 / rate,
        "target_peak_dbfs": cue["target_peak_dbfs"], "linear_gain_after_mix": gain,
        "peak_dbfs": 20 * math.log10(max(abs(value) for value in samples) / 32768),
        "rms_dbfs": 20 * math.log10(math.sqrt(sum(value * value for value in samples) / len(samples)) / 32768),
        "pcm_sha256": hashlib.sha256(pcm).hexdigest(), "layers": layers,
    }


# path: Authored WAV output below the repository asset or artifacts directories.
# pcm: Mono little-endian PCM16 payload.
# rate: Payload's exact sample rate.
# Raises OSError or wave.Error for a real output failure.
def write_wav(path, pcm, rate):
    with wave.open(str(path), "wb") as output:
        output.setparams((1, 2, rate, 0, "NONE", "not compressed"))
        output.writeframes(pcm)


# prepared: Fully rendered cue samples and metadata, before any firmware file is replaced.
# Raises OSError for an output failure or ValueError when a desktop cue is missing.
def write_catalog(prepared):
    header = ['#pragma once', '#include <cstddef>', '#include <cstdint>',
              '#ifdef ESP_PLATFORM', '#include "sdkconfig.h"', '#endif', 'namespace CODY {',
              'enum class CodexAudioCue : uint32_t {', '    None = 0,']
    entries = [entry for entry in prepared if entry[2]["slug"] != BOOT_IDENTITY]
    if not DESKTOP_ONLY_CUES.issubset({metadata["name"] for _, _, metadata in entries}):
        raise ValueError("The authored catalog is missing a desktop-only cue")
    for _, _, metadata in entries:
        header.append(f"    {metadata['name']} = 0x{metadata['id']:08X}U,")
    desktop_build = '#if !defined(CONFIG_LUNA_SHELL_CODY_STANDALONE) || !CONFIG_LUNA_SHELL_CODY_STANDALONE'
    header += ['};', 'namespace CodexAudioAssets {', 'struct Clip {', '    CodexAudioCue cue;',
               '    const int16_t *samples;', '    size_t sample_count;', '    uint32_t sample_rate_hz;', '};',
               desktop_build, f'inline constexpr size_t clip_count = {len(entries)};', '#else',
               f'inline constexpr size_t clip_count = {len(entries) - len(DESKTOP_ONLY_CUES)};', '#endif',
               'extern const Clip clips[clip_count];', '} // namespace CodexAudioAssets', '} // namespace CODY', '']
    source = ['#include "codex_audio_assets.hpp"', 'namespace CODY::CodexAudioAssets {', 'namespace {']
    views = []
    for desktop_only, group in groupby(entries, key=lambda entry: entry[2]["name"] in DESKTOP_ONLY_CUES):
        if desktop_only:
            source.append(desktop_build)
            views.append(desktop_build)
        for samples, _, metadata in group:
            name = f"k{metadata['name']}"
            source.append(f"const int16_t {name}[] = {{")
            for index in range(0, len(samples), 16):
                source.append("    " + ", ".join(str(value) for value in samples[index:index + 16]) + ",")
            source.append("};")
            views.append(f"    {{CodexAudioCue::{metadata['name']}, {name}, {len(samples)}, {metadata['sample_rate_hz']}}},")
        if desktop_only:
            source.append('#endif')
            views.append('#endif')
    source += ['} // namespace', 'const Clip clips[clip_count] = {', *views, '};', '} // namespace CODY::CodexAudioAssets', '']
    (GENERATED / "codex_audio_assets.hpp").write_text("\n".join(header), encoding="utf-8")
    (GENERATED / "codex_audio_assets.cpp").write_text("\n".join(source), encoding="utf-8")


# No parameters: authors only the selected transformed cues, never modifying the source archive.
# Raises the original source, media, authoring or filesystem error; no substitute sounds.
def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive-root", type=Path)
    arguments = parser.parse_args()
    selection = load_selection()
    archive = (arguments.archive_root or Path(selection["archive_root"])).resolve(strict=True)
    sources = {}
    for identity, authored in selection["sources"].items():
        path = (archive / authored["path"]).resolve(strict=True)
        if not path.is_relative_to(archive):
            raise ValueError(f"Cody action audio: source escapes archive {identity}")
        digest = source_sha256(path)
        if digest != authored["sha256"]:
            raise ValueError(f"Cody action audio: source identity mismatch for {identity}")
        sources[identity] = {"path": path, "relative_path": authored["path"], "sha256": digest, "format": probe_source(path)}
    authored = [render_cue(cue, sources) for cue in selection["cues"]]
    prepared = authored.copy()
    device_pcm = [(cue_id, name, read_device_recording(path), {"source_file": path.relative_to(ROOT).as_posix()})
                  for cue_id, name, path in DEVICE_RECORDINGS]
    for cue_id, name in ((0x4343002D, "BatteryHalf"), (0x4343002E, "BatteryCritical")):
        device_pcm.append((cue_id, name, battery_threshold_pcm(name), {"source": "original rounded-tone synthesis"}))
    device_pcm.extend(read_muse_recordings())
    for cue_id, name, pcm, origin in device_pcm:
        slug = re.sub(r"(?<!^)(?=[A-Z])", "-", name).lower()
        if any(entry["id"] == cue_id or entry["name"] == name or entry["slug"] == slug for _, _, entry in prepared):
            raise ValueError(f"Duplicate device cue identity: {name}")
        count = len(pcm) // 2
        metadata = {"id": cue_id, "name": name, "slug": slug, **origin,
                    "sample_rate_hz": 16000, "sample_count": count, "pcm_bytes": len(pcm),
                    "duration_ms": count / 16, "pcm_sha256": hashlib.sha256(pcm).hexdigest()}
        prepared.append((struct.unpack(f"<{count}h", pcm), pcm, metadata))
    GENERATED.mkdir(parents=True, exist_ok=True)
    for _, pcm, entry in authored:
        (GENERATED / f"{entry['slug']}.pcm16le").write_bytes(pcm)
        path = GENERATED / f"{entry['slug']}.wav"
        write_wav(path, pcm, entry["sample_rate_hz"])
        entry["wav_sha256"] = hashlib.sha256(path.read_bytes()).hexdigest()
    write_catalog(prepared)
    # Listening preview is not a firmware asset and is never played automatically.
    preview_root = ROOT / "artifacts/audio/cody-codex-sfx"
    preview_root.mkdir(parents=True, exist_ok=True)
    audition = bytearray(bytes(16000 * 2))
    offsets = []
    for _, pcm, entry in prepared:
        if entry["sample_rate_hz"] != 16000:
            pcm = run_media_tool("ffmpeg", ["-v", "error", "-nostdin", "-f", "s16le", "-ar", str(entry["sample_rate_hz"]),
                "-ac", "1", "-i", str(GENERATED / f"{entry['slug']}.pcm16le"), "-ar", "16000", "-c:a", "pcm_s16le", "-f", "s16le", "pipe:1"])
        offsets.append({"cue": entry["name"], "start_ms": len(audition) * 1000 // 32000, "duration_ms": len(pcm) * 1000 / 32000})
        audition.extend(pcm)
        audition.extend(bytes(16000 * 2))
    write_wav(preview_root / "cody-codex-sfx-audition.wav", audition, 16000)
    manifest = {
        "schema_version": 1, "selection_sha256": selection["selection_sha256"],
        "generator": "scripts/device.ps1 generate -Generator cody-codex-sfx",
        "generator_sha256": text_source_hash(Path(__file__)),
        "contract_sha256": text_source_hash(ROOT / "scripts/common/cody_codex_audio.py"),
        "licensing": selection["licensing"], "channels": 1, "encoding": "PCM16LE",
        "listening_review": "Authored first pass; perceived sound and device playback have not been evaluated.",
        "action_pcm_bytes": sum(len(pcm) for _, pcm, entry in prepared if entry["slug"] != BOOT_IDENTITY),
        "cues": [entry for _, _, entry in prepared],
        "audition": {"file": "artifacts/audio/cody-codex-sfx/cody-codex-sfx-audition.wav", "gap_ms": 1000, "offsets": offsets},
    }
    (GENERATED / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(f"Prepared {len(prepared)} Cody cues; boot 1800 ms; action PCM {manifest['action_pcm_bytes']} bytes.")
    print(f"Preview: {preview_root / 'cody-codex-sfx-audition.wav'}")


if __name__ == "__main__":
    main()
