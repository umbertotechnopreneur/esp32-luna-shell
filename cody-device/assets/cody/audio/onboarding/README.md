> **Nome file** `README.md`<br>
> **Percorso completo** `E:\Cody\worktrees\codi-standalone\cody-device\assets\cody\audio\onboarding\README.md`<br>
> **Percorso relativo alla radice del repository** `cody-device/assets/cody/audio/onboarding/README.md`

# First-boot melody

The original 4.6-second startup melody is synthesized from the project-owned
generator. The generated mono 16 kHz PCM is embedded in the firmware and the
matching WAV is an audition copy. Neither file is sourced from an installed
application or a prebuilt release.

Generate both files from source with
`scripts/device.ps1 generate -Generator cody-onboarding-boot-music`.
The display owner consumes a separate durable one-shot marker after the first
visible boot frame and before requesting the music. A suppressed, failed or
interrupted attempt is not replayed on an ordinary restart. If the marker
cannot be saved, the melody is withheld and its original persistence error is
logged. The last floppy frame remains visible while an admitted cue is active,
subject to a bounded failure deadline. Sounds and quiet-hours policy remain
with the shared audio owner. Physical playback and flash capacity are unverified.

## Standalone tutorial loop

The tutorial uses a 13.714-second excerpt from *Which Brand Of Mustard Shall I Buy* by congusbongus. The author published the bossa nova track under CC0. [Original recording and license](https://opengameart.org/content/which-brand-of-mustard-shall-i-buy)

The embedded [loop](generated/oobe-lounge.pcm16le) starts 13.714 seconds into the original and spans two tracker patterns. The excerpt uses short boundary fades and mono PCM at 16 kHz. The audio owner applies the Sounds setting and quiet-hours policy. Playback ends when the tutorial closes or the device sleeps.

> **Nome file** `README.md`<br>
> **Percorso completo** `E:\Cody\worktrees\codi-standalone\cody-device\assets\cody\audio\onboarding\README.md`<br>
> **Percorso relativo alla radice del repository** `cody-device/assets/cody/audio/onboarding/README.md`
