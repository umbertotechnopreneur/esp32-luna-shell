> **File name** `README.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\cody-device\assets\cody\audio\gentle-sfx\README.md`<br>
> **Path relative to the repository root** `cody-device/assets/cody/audio/gentle-sfx/README.md`

<img src="https://raw.githubusercontent.com/umbertotechnopreneur/VibeWare/main/Branding/vibeware-logo.png" alt="VibeWare floppy logo" width="72">

# Cody gentle SFX listening candidates

Ten short excerpts from the local SONY Loops archive: one eye-close candidate
and nine presence/activity variations. The selected originals are retained under
[source-masters](../source-masters/). This folder contains selection metadata;
no playback is connected to the firmware.

Generate through the repository's public entry point:

```powershell
.\scripts\device.ps1 generate -Generator cody-gentle-sfx
```

The generator requires `ffmpeg` and `ffprobe` on PATH. To use another copy of the
same archive, supply `-ToolArguments @('--archive-root', 'D:\Local Sfx')`.
Outputs stay in `artifacts/audio/cody-gentle-sfx/`: ten WAV candidates,
`cody-gentle-sfx-audition.wav`, and `manifest.json`. The audition starts after
one second of silence, separates each cue by two seconds, and ends with two
seconds of silence. Its cue offsets are recorded in the manifest.

Each candidate is mono 16 kHz PCM16, 200–720 ms long, with a target peak of
-26 dBFS, reduced high-frequency content, and a smooth fade at both edges.
The generator selects an active fixed-length passage within each configured
source window; exact source hashes, trims, filters, gain, duration, file size,
and audition offsets are recorded for review. The first and last PCM samples
are explicitly zero. No added melody, voices, alarm or success notification is
authored. A listening review is still required to assess the source excerpts.
Digital level alone cannot establish perceived gentleness or speaker volume.

## Proposed sparse use

- `cody-eye-close`: reserve for a deliberate eye-close expression, at most once
  in 20 seconds; routine blinking stays silent.
- `cody-soft-rustle`, `cody-page-nudge`, `cody-cloth-settle`: alternate small
  settle/fidget gestures.
- `cody-pencil-thought`, `cody-doodle`: occasional visible idle activity.
- `cody-water-drift`, `cody-tiny-bubble`: isolated curious or drifting gestures.
- `cody-idle-murmur`, `cody-small-stretch`: rare presence/stretch variations.

During long pairing waits, keep the first 45 seconds quiet, then allow at most
one presence/activity cue every 45–90 seconds, with irregular gaps and no
immediate repeat. Couple a cue to an actual visible gesture; waiting time or a
network retry alone should not trigger it. Never loop these sounds or use them
as evidence that pairing has completed. These are authoring recommendations;
no automatic triggers have been implemented.

## Source rights

The owner confirmed on 2026-12-04 that the selected source masters are in the
public domain. These ten candidates still require a listening review and have no
firmware trigger.

---

**VibeWare** · Created by Umberto Giacobbi · [Cody on GitHub](https://github.com/umbertotechnopreneur/esp32-luna-shell) · [VibeWare](https://github.com/umbertotechnopreneur/VibeWare)

> **File name** `README.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\cody-device\assets\cody\audio\gentle-sfx\README.md`<br>
> **Path relative to the repository root** `cody-device/assets/cody/audio/gentle-sfx/README.md`
