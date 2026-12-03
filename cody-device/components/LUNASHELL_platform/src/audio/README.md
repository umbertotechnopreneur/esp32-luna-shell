> **File name** `README.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\cody-device\components\LUNASHELL_platform\src\audio\README.md`<br>
> **Path relative to the repository root** `cody-device/components/LUNASHELL_platform/src/audio/README.md`

<img src="https://raw.githubusercontent.com/umbertotechnopreneur/VibeWare/main/Branding/vibeware-logo.png" alt="VibeWare floppy logo" width="72">

# Audio ownership

One shared codec/transport owner handles playback, capture, standby and the voice
AFE. The frame-driven typewriter cue uses its fixed mailbox and existing route;
it does not create a second I2S owner.

The output worker mixes up to four voices into one mono PCM stream. A speech
stream uses one voice. With four effects playing, a new notice or speech
request can ask the worker to release an ordinary effect. The worker prefers
an effect that has not started rendering, then the oldest eligible sequence.
An audible effect fades over 8 ms. Its request reports `SUPPRESSED` once the
worker has finished reading its samples. One notice can wait for that handoff.
Equal-priority notices and pinned or explicit system/user PCM keep their leases.
Read the admission disposition even when the call returns `ESP_OK`.

While a notice plays, ordinary effects ease down to 60% of their authored
gain. During speech, effects ease down to 30% and notices to 70%. The speech
stream keeps its configured gain. The ramps take 12 ms down and 70 ms up.
The output owner applies these gains before submitting both the mixed speaker
reference to the voice front end and the PCM to the codec.

On Cody, application cue admission follows Sounds, quiet hours and standby.
Activity requests have a 1.5 s cooldown. The ordinary start deadline is 200 ms.
The device effects owner can retry certain still-visible events within their
presentation window. Short activity clips can last up to 350 ms, pet and single
Codex notices up to 2 s, and boot music up to 5 s.

Canonical clock policy, saved codec volume and real operation errors are preserved.
Stubs represent audio/AFE features excluded by the selected build.

---

**VibeWare** · Created by Umberto Giacobbi · [Cody on GitHub](https://github.com/umbertotechnopreneur/esp32-luna-shell) · [VibeWare](https://github.com/umbertotechnopreneur/VibeWare)

> **File name** `README.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\cody-device\components\LUNASHELL_platform\src\audio\README.md`<br>
> **Path relative to the repository root** `cody-device/components/LUNASHELL_platform/src/audio/README.md`
