> **File name** `README.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\cody-device\assets\cody\audio\codex-actions\README.md`<br>
> **Path relative to the repository root** `cody-device/assets/cody/audio/codex-actions/README.md`

<img src="https://raw.githubusercontent.com/umbertotechnopreneur/VibeWare/main/Branding/vibeware-logo.png" alt="VibeWare floppy logo" width="72">

# Cody boot and Codex action sounds

The original Codex selection lists nine recordings from the owner's purchased local SFX
archive. Only transformed Cody cues are versioned in this bank. Original source recordings
stay read-only outside the repository. `source-selection.json` records their
relative paths, SHA-256 identities, chosen windows, pitch, filters, envelopes,
mix gains and provenance. The generated manifest retains exact transformations,
PCM hashes, durations and digital levels.

The compiled table contains 66 clips. The 15 dedicated device cues use
seven existing recordings from the [personality bank](../../personality-icons/audio/),
six versioned recording-lifecycle WAVs and two synthesized battery variants.
The generator uses the same rounded-note envelope for the three battery tones.
The 32 additional Muse clips include three for each manga symbol and two each
for joy, fear, sadness and crying. The versioned WAVs in `muse/`
retain the precise purchased master paths, hashes, offsets and processing in
their [selection](muse/selection.json). The compiled table occupies 965,170
bytes of PCM. Its inputs and exact compiled sample hashes are listed in the
[manifest](generated/manifest.json).

| Family | Signals |
| --- | --- |
| Battery | One soft note at 50%, two descending notes at 20%, and a sharper motif at 10%. At 5% and empty the latter plays two and three times respectively. Charging has its own rising sound. |
| Network | Four different signals identify Wi-Fi available/lost and authenticated PC available/lost. A provisioning failure has a separate sound. |
| Voice | Start countdown, send, native queue receipt, unconfirmed result, failure and cancellation. The queue sound requires a successful queue receipt from the PC. |

Generate using the existing public entry point:

```powershell
.\scripts\device.ps1 generate -Generator cody-codex-sfx
```

An alternate archive location is explicit:
`-ToolArguments @('--archive-root', 'D:\Local Sfx')`. ffmpeg and ffprobe must
be on PATH. Missing or changed source samples fail preparation; no substitute
is selected. Generated WAV/PCM and the typed C++ asset catalog are in
`generated/`. The combined listening preview is
`artifacts/audio/cody-codex-sfx/cody-codex-sfx-audition.wav`, with one second
before the first cue and between cues. Its offsets are recorded in the manifest.
Individual action WAV previews remain beside the versioned PCM. Muse inputs
are immutable WAVs and feed the same generated C++ bank directly.

| Cue | Duration | Intended actual event |
| --- | ---: | --- |
| BootRise | 1,800 ms | Once-per-boot greeting through the existing boot owner |
| Working | 230 ms | Selected chat starts a turn |
| Reading | 210 ms | Reserved for an observed reading action; never inferred |
| Editing | 240 ms | Entry into an observed edit operation |
| Running | 280 ms | Entry into an observed command operation |
| ResponseReady | 350 ms | Assistant response complete; does not imply task success |
| Paused | 260 ms | Paused or waiting for explicit permission |
| Interrupted | 230 ms | User interruption |
| SessionEnded | 340 ms | Selected chat actually ends |
| ConnectionLost | 340 ms | Authenticated PC liveness expires |
| ConnectionRestored | 340 ms | Authenticated PC liveness returns |
| Question | 1,800 ms | One soft bell when a new question asks for the user's decision |
| AnswerReceived | 250 ms | Agent confirms reply delivery |
| ChecksPassed | 350 ms | Explicitly observed checks pass |
| ChecksFailed | 340 ms | Explicitly observed checks fail |
| ApprovalRequired | 300 ms | Permission must be handled on the PC |
| QuestionReminder | 300 ms | One quieter bell for a still-pending question |
| BookmarkSaved | 280 ms | A confirmed local chat bookmark after its result is visible |
| QuestionsOpen | 220 ms | Open the signed events list from question previews |
| ActivityOpen | 240 ms | Open the PC-followed current activity view |

BootRise is a warm overlapping rise with a soft tail at 22,050 Hz. The action
cues are mono 16 kHz PCM16. Ordinary activity and repeated clips retain the
350-ms limit; a single notice may last two seconds through the same chunked owner.
Boot peaks at -13 dBFS; ordinary actions peak at -14 to -20 dBFS. Question and
QuestionReminder peak at -24/-27 dBFS respectively. These are authored
digital levels, not measured loudness on Cody's speaker. Boundary samples are
zero. No continuous busy bed or speech is included.

Questions use one softened Soft Chime recording, failed checks use descending bell notes, and
confirmed reply delivery uses a short arcade chirp. Response-ready, passed checks and restored
connection have subtle electronic layers drawn from the owner's SFX collection. Each cue keeps its
own event identity. The more audible notice levels
retain digital headroom and do not override the user's speaker volume or Sounds switch.

Pending questions use one 1,800-ms Question bell with a long fading tail,
then one quieter 300-ms QuestionReminder every 60 awake seconds. This replaces
the five/four-clip alert sequences rejected by the owner on 16 October.
Only fresh, connected, visible Pending questions qualify. Admitted Send,
terminal outcomes, stale observations and hidden views stop future reminders.
Standby pauses the awake clock. Hidden/offline intervals start a fresh 60-second
interval on return and do not replay the initial alert. Initial questions, reply-ready,
approvals and completed checks may retry a busy speaker for up to 2.5 seconds while
the same event remains current. Suppressed attempts are consumed. Both question cues use one filtered source layer,
a smooth attack/release and explicit digital headroom. Each request plays its sample once.

Other cues trigger once on a semantic state change, never on each status packet, repaint,
poll, tool output chunk or reconnect attempt. The display remains authoritative:
a suppressed or expired cue must not delay activity presentation or replay later.
Busy event notices retry only within the bounded current-event window; no catch-up
queue survives a source gap. Reading is prepared as an asset only until its
event can be observed reliably.

`CODY_codex_audio.hpp` provides `notify_codex_audio`, `notify_question_audio`, `set_codex_audio_suspended`,
`set_codex_audio_enabled` and `get_codex_audio_status`. The existing optional
owner handles these cues through one shared mailbox; `Dispatched` is admission,
not completion. Codex activity requests are limited to one start every 1.5
seconds. Other notices skip that limit but do not interrupt an in-flight sound.
Codex presentation starts suspended and has a cancellation generation separate
from personality-symbol visibility. Volume zero, quiet hours, global sound
policy and standby still apply. Quiet hours remain configurable and default Off
only when their settings key is absent; existing preferences are preserved.
Real failures remain in the owner's status and
canonical snapshot. An outcome from another channel has `cue: None` in the
Codex view; observers must correlate cue and request sequence.

## Rights and review

The owner confirmed perpetual commercial-use source licences on 2026-10-04 and
requested this selection on 2026-10-10. This records the owner's statement;
licence documents were not found in the inspected archive, whose PDFs are
package indexes. Package terms remain authoritative. Repository licensing does
not relicense the original sample packs.

Asset generation and the authorized native/runtime host checks are complete.
The integrated Debug wake-word firmware built with eight jobs and was flashed
on COM10 on 10 October 2026 at `da37aaac` (`cody-26-gda37aaac`); all four image
hashes were verified. Listening review and actual speaker playback remain
unverified; compilation and installation do not establish audible behavior.

The earlier repeated question alert and ten-second reminder cadence were included in
Release `cody-193-g7eab1a9d`, built and flashed on COM10 on 16 October 2026.
New native cadence coverage remains unexecuted; actual speaker playback and
reminder timing have not been physically observed.

The replacement soft bell and quieter single reminder were included in Release
`cody-196-gda3e03ad`, built and flashed on COM10 on 16 October 2026. This delivery
does not establish perceived speaker loudness or sound quality.

---

**VibeWare** · Created by Umberto Giacobbi · [Cody on GitHub](https://github.com/umbertotechnopreneur/esp32-luna-shell) · [VibeWare](https://github.com/umbertotechnopreneur/VibeWare)

> **File name** `README.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\cody-device\assets\cody\audio\codex-actions\README.md`<br>
> **Path relative to the repository root** `cody-device/assets/cody/audio/codex-actions/README.md`
