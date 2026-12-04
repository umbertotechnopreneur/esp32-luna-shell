> **File name** `README.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\cody-device\assets\cody\audio\boot-hello\README.md`<br>
> **Path relative to the repository root** `cody-device/assets/cody/audio/boot-hello/README.md`

<img src="https://raw.githubusercontent.com/umbertotechnopreneur/VibeWare/main/Branding/vibeware-logo.png" alt="VibeWare floppy logo" width="72">

# Boot greeting auditions

Three short vocal candidates from the original recordings under
[source-masters](../source-masters/), shaped with ffmpeg. These are pseudolanguage experiments, not verified English "hey"/"hi"
recordings. The owner previously selected C (`cody-hello-murmur`) for the boot cue;
A (`cody-hello-chatter`), B (`cody-hello-gurble`) and the original chime remain
available. Perceived intelligibility and device acoustics still need listening.

```powershell
.\scripts\device.ps1 generate -Generator cody-boot-hello
```

Requires ffmpeg/ffprobe on PATH. An alternate archive can be supplied with
`-ToolArguments @('--archive-root', 'D:\Local Sfx')`. Selection, phrase boundaries,
pitch and additional post-pitch tempo are in `source-selection.json`; the total
speed multiplier is their product, not an independent tempo control. Output stays in
`artifacts/audio/cody-boot-hello/`, not in versioned firmware assets.

Each candidate has a mono 22,050 Hz PCM16 WAV and raw PCM, plus a `-boot` preview
containing the unchanged original chime, 100 ms of silence and the greeting.
Filters remove low rumble/high hiss and fade both boundaries; the normalized
peak is -9 dBFS. This is a digital level, not a speaker loudness measurement.
The manifest records exact source hashes, filters, sample counts and output
hashes. Only the original chime identity is accepted: no implicit fallback or
duplicate greeting if an already-combined boot asset is supplied.

The audition generator never replaces a firmware asset. It synthesizes the
SHA-pinned original 1.3-second chime when preparing historical previews. It
does not read the current firmware boot sound or append a greeting twice.

## Earlier firmware selection

As of 2026-10-10, `assets/cody/runtime.yaml` explicitly selects
`audio.eyes_open_cue: boot-rise` from `../codex-actions/`. This replaces the
previous composed chime and C greeting. The three greeting auditions remain
available here, but are not included in the selected boot cue. Their preparation
still requires exact authored source and rendered PCM hashes, with no fallback.

```powershell
.\scripts\device.ps1 generate -Generator cody-runtime-assets
```

The earlier selection appended C to the 1.3-second eyes-open chime:
57,330 chime bytes + 4,410 gap bytes + 28,672 vocal bytes = 90,412 flash PCM bytes
(about 2.05 seconds). The new BootRise is 79,380 PCM bytes (1.8 seconds) and
is prepared by `cody-codex-sfx` before `cody-runtime-assets` consumes it.

Canonical-clock waiting, quiet-hours suppression and the once-per-boot trigger
are unchanged. An ordinary software-standby wake does not repeat the boot cue.
Busy typewriter microclicks keep their existing nonblocking drop policy while
the boot sound owns the codec. No extra decoder or audio worker is introduced.

The owner confirmed on 2026-12-04 that the selected source masters are in the
public domain. Original source paths, sample hashes and derived PCM identities
remain recorded for provenance.

Local asset preparation does not establish playback, perceived loudness or
successful deployment.

---

**VibeWare** · Created by Umberto Giacobbi · [Cody on GitHub](https://github.com/umbertotechnopreneur/esp32-luna-shell) · [VibeWare](https://github.com/umbertotechnopreneur/VibeWare)

> **File name** `README.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\cody-device\assets\cody\audio\boot-hello\README.md`<br>
> **Path relative to the repository root** `cody-device/assets/cody/audio/boot-hello/README.md`
