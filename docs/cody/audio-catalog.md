> **File name** `audio-catalog.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\docs\cody\audio-catalog.md`<br>
> **Path relative to the repository root** `docs/cody/audio-catalog.md`

# Cody sound catalog

**4 December 2026**

This audition set contains **58 clips for 20 events and expressions**. All eight manga icons have three variants. The first-listen reel contains one proposed starting choice per row. The longer reels keep variants in A, B, C order and leave a longer pause between events.

The Muse firmware now uses **32 of these clips**. All manga icons use A, B and C. Joy, fear, sadness and crying use A and B. The active playback owner cycles each family independently and advances after successful admission. The retired display frame admits one cue when a face and its matching icon appear together. The network and Codex comparison reels remain available as listening previews. [Authored Muse bank](../../cody-device/assets/cody/audio/codex-actions/muse/selection.json) · [Presentation audio](../../cody-device/components/CODY_companion/include/CODY_muse_presentation_audio.hpp)

[Play the first-listen reel](<../../artifacts/audio/cody-catalog/00-first-listen.wav>) · 0:21.11

```text
Clips by family  (1 block = 2 WAVs; source: this catalog)
Wi-Fi and PC          █████         10
Codex alerts          ██████        12
Manga icons           ████████████  24
Character moods       ██████        12
```

## Listening order

Each timestamp is the beginning of the individual sample in the reel named above its table. The first choice is marked in bold. The last column gives the intended trigger for a future mapping.

### Wi-Fi and PC

[Play the comparison reel](<../../artifacts/audio/cody-catalog/01-network.wav>) · 0:10.40

| Event or expression | A | B | C | Proposed trigger |
| --- | --- | --- | --- | --- |
| Wi-Fi connected | **[0:00.00](<../../artifacts/audio/cody-catalog/network/wifi-connected-a.wav>)**<br>Single rising electronic sweep, with no pause. | [0:00.72](<../../artifacts/audio/cody-catalog/network/wifi-connected-b.wav>)<br>Rounded rising steps from about 1 to 3 kHz. | [0:01.91](<../../artifacts/audio/cody-catalog/network/wifi-connected-c.wav>)<br>Low chirp, short pause and higher ringing answer. | A local IP becomes available. |
| Wi-Fi lost | **[0:03.21](<../../artifacts/audio/cody-catalog/network/wifi-lost-a.wav>)**<br>Single downward electronic sweep, with no pause. | [0:03.93](<../../artifacts/audio/cody-catalog/network/wifi-lost-b.wav>)<br>Broken, longer descending line that sinks into a low tail. | [0:05.18](<../../artifacts/audio/cody-catalog/network/wifi-lost-c.wav>)<br>High chirp, brief gap and lower cutoff. | The observed local network goes down. |
| PC connected | **[0:06.40](<../../artifacts/audio/cody-catalog/network/pc-connected-a.wav>)**<br>Short confirming pulses around a stable high pitch. | [0:07.23](<../../artifacts/audio/cody-catalog/network/pc-connected-b.wav>)<br>Lower, steadier computer handshake in separate pulses. | — | Cody confirms the authenticated PC link. |
| PC lost | [0:08.54](<../../artifacts/audio/cody-catalog/network/pc-lost-a.wav>)<br>Thin digital tone breaking into short radio static. | **[0:09.47](<../../artifacts/audio/cody-catalog/network/pc-lost-b.wav>)**<br>Lower, grainy interruption with short irregular pulses. | — | The authenticated PC link drops while Wi-Fi stays up. |

### Codex alerts and compaction

[Play the comparison reel](<../../artifacts/audio/cody-catalog/02-codex-events.wav>) · 0:14.48

| Event or expression | A | B | C | Proposed trigger |
| --- | --- | --- | --- | --- |
| Attention needed | [0:00.00](<../../artifacts/audio/cody-catalog/attention/attention-a.wav>)<br>A clear pair of bright two-kilohertz pips with a natural gap. | **[0:00.73](<../../artifacts/audio/cody-catalog/attention/attention-b.wav>)**<br>Two medium-register buzzes at a measured pace. | [0:01.65](<../../artifacts/audio/cody-catalog/attention/attention-c.wav>)<br>Two rough, modulated electronic pulses with a clipped cadence. | A new actionable notice requires a response. |
| Context window approaching its limit | **[0:03.03](<../../artifacts/audio/cody-catalog/codex/tokens-warning-a.wav>)**<br>Three closely spaced high pulses. A polite early warning. | [0:03.78](<../../artifacts/audio/cody-catalog/codex/tokens-warning-b.wav>)<br>Two upward calls separated by a short pause. | [0:04.85](<../../artifacts/audio/cody-catalog/codex/tokens-warning-c.wav>)<br>One low, vibrating ring with a rounded cutoff. | Fresh context occupancy crosses a selected warning threshold. |
| Context window limit reached | [0:06.47](<../../artifacts/audio/cody-catalog/codex/tokens-limit-a.wav>)<br>A drawn-out falling arcade signal with a broken finish. | **[0:08.08](<../../artifacts/audio/cody-catalog/codex/tokens-limit-b.wav>)**<br>A blunt low interruption with a compact buzzy body. | [0:08.71](<../../artifacts/audio/cody-catalog/codex/tokens-limit-c.wav>)<br>A descending mechanical shutdown, fuller and slower. | A fresh, matching observation confirms no free space or an explicit context-length rejection. |
| Context compaction starts | [0:10.69](<../../artifacts/audio/cody-catalog/codex/compaction-a.wav>)<br>One short zipper stroke, like material pulled into a smaller space. | [0:11.43](<../../artifacts/audio/cody-catalog/codex/compaction-b.wav>)<br>A digital shuffling sweep settles into a low mechanical tail. | **[0:13.03](<../../artifacts/audio/cody-catalog/codex/compaction-c.wav>)**<br>A soft scan with small rotating pulses and a smooth ending. | An authenticated PreCompact edge starts the visible compaction presentation. |

### Manga icons · question to thinking

[Play the comparison reel](<../../artifacts/audio/cody-catalog/03-manga-question-to-thinking.wav>) · 0:13.15

| Event or expression | A | B | C | Proposed trigger |
| --- | --- | --- | --- | --- |
| Question | **[0:00.00](<../../artifacts/audio/cody-catalog/manga-a/question-a.wav>)**<br>Robot syllables in a short, syncopated question. | [0:01.21](<../../artifacts/audio/cody-catalog/manga-a/question-b.wav>)<br>Rounded gurble with a rising inflection, like a quick “huh?” | [0:01.90](<../../artifacts/audio/cody-catalog/manga-a/question-c.wav>)<br>Thin electronic squawk that stretches the questioning syllable. | The question symbol appears. |
| Exclamation | [0:03.38](<../../artifacts/audio/cody-catalog/manga-a/exclamation-a.wav>)<br>Firm spring accent with a short mechanical rebound. | **[0:04.42](<../../artifacts/audio/cody-catalog/manga-a/exclamation-b.wav>)**<br>Fast air swipe into a short dry hit. | [0:05.18](<../../artifacts/audio/cody-catalog/manga-a/exclamation-c.wav>)<br>Damped comic gong with a quick metallic attack. | The exclamation symbol appears. |
| Idea | [0:06.75](<../../artifacts/audio/cody-catalog/manga-a/idea-a.wav>)<br>Rounded metal glint with a warm pitched decay. | **[0:07.88](<../../artifacts/audio/cody-catalog/manga-a/idea-b.wav>)**<br>Higher, compact chime, like a small light switching on. | [0:08.86](<../../artifacts/audio/cody-catalog/manga-a/idea-c.wav>)<br>Clean electronic ping with a sustained bright tail. | The idea symbol appears. |
| Thinking | [0:10.58](<../../artifacts/audio/cody-catalog/manga-a/thinking-a.wav>)<br>Close pencil strokes for concentrated thinking. | **[0:11.40](<../../artifacts/audio/cody-catalog/manga-a/thinking-b.wav>)**<br>Quiet rounded mutter with a small flutter at the end. | [0:12.48](<../../artifacts/audio/cody-catalog/manga-a/thinking-c.wav>)<br>Short uneven servo tick for a small mechanical thought. | The thinking symbol appears. |

### Manga icons · heart to sleep

[Play the comparison reel](<../../artifacts/audio/cody-catalog/04-manga-heart-to-sleep.wav>) · 0:13.70

| Event or expression | A | B | C | Proposed trigger |
| --- | --- | --- | --- | --- |
| Heart | **[0:00.00](<../../artifacts/audio/cody-catalog/character/heart-a.wav>)**<br>A short affectionate pop followed by a little breath. | [0:00.71](<../../artifacts/audio/cody-catalog/character/heart-b.wav>)<br>A rounded double articulation for a warmer response. | [0:01.70](<../../artifacts/audio/cody-catalog/character/heart-c.wav>)<br>Two softened heart pulses, the quietest character response. | The heart appears with an affectionate response. |
| Sweat | **[0:03.14](<../../artifacts/audio/cody-catalog/character/sweat-a.wav>)**<br>Rounded cartoon sweat drop with a quick tail. | [0:03.79](<../../artifacts/audio/cody-catalog/character/sweat-b.wav>)<br>Shorter, sharper drop for an embarrassed reaction. | [0:04.50](<../../artifacts/audio/cody-catalog/character/sweat-c.wav>)<br>Small soft hiss for an embarrassed release. | A sweat drop appears, such as during an embarrassed reaction. |
| Tension | [0:05.88](<../../artifacts/audio/cody-catalog/character/tension-a.wav>)<br>Short metallic flex with a tail that relaxes. | **[0:06.92](<../../artifacts/audio/cody-catalog/character/tension-b.wav>)**<br>A brief vibrating mechanism under strain. | [0:07.98](<../../artifacts/audio/cody-catalog/character/tension-c.wav>)<br>A compact synth creak softened into toy-like strain. | The tension symbol appears. |
| Sleep | **[0:09.43](<../../artifacts/audio/cody-catalog/character/sleep-a.wav>)**<br>A small electronic snore. | [0:10.88](<../../artifacts/audio/cody-catalog/character/sleep-b.wav>)<br>A real snore shaped into one soft, short breath. | [0:12.33](<../../artifacts/audio/cody-catalog/character/sleep-c.wav>)<br>Soft processed breathing with a rounded release. | The sleep symbol appears while Cody can still play an effect. |

### Character moods

[Play the comparison reel](<../../artifacts/audio/cody-catalog/05-character-moods.wav>) · 0:14.78

| Event or expression | A | B | C | Proposed trigger |
| --- | --- | --- | --- | --- |
| Joy | [0:00.00](<../../artifacts/audio/cody-catalog/character/joy-a.wav>)<br>Pitched toy chuckle in two short bursts. | **[0:01.06](<../../artifacts/audio/cody-catalog/character/joy-b.wav>)**<br>A buoyant, wordless cartoon reply. | [0:02.45](<../../artifacts/audio/cody-catalog/character/joy-c.wav>)<br>Three clipped laugh pulses, pitched toward the character. | One visible positive reaction, such as Cody responding to a pet gesture. |
| Sadness | **[0:04.09](<../../artifacts/audio/cody-catalog/character/sadness-a.wav>)**<br>A soft descending sigh. | [0:05.38](<../../artifacts/audio/cody-catalog/character/sadness-b.wav>)<br>A slightly higher sigh with a longer release. | [0:06.67](<../../artifacts/audio/cody-catalog/character/sadness-c.wav>)<br>A short filtered electronic lament. | One visible sad expression or short downward reaction. |
| Crying | **[0:08.24](<../../artifacts/audio/cody-catalog/character/crying-a.wav>)**<br>A small sampler cry with a single dynamic arc. | [0:09.54](<../../artifacts/audio/cody-catalog/character/crying-b.wav>)<br>An isolated, filtered sob for Cody, pitched upward. | [0:10.80](<../../artifacts/audio/cody-catalog/character/crying-c.wav>)<br>A cartoon whistle alternative to the vocal sobs. | One visible crying beat or clear tears animation. |
| Fear | **[0:12.18](<../../artifacts/audio/cody-catalog/character/fear-a.wav>)**<br>Quick cartoon gulp for a brief fright. | [0:12.93](<../../artifacts/audio/cody-catalog/character/fear-b.wav>)<br>A compact tremble that reads as nervous energy. | [0:13.90](<../../artifacts/audio/cody-catalog/character/fear-c.wav>)<br>A tiny intake and release for a startled look. | One visible startle or fearful expression. |

### First-listen timestamps

| Event | Variant | Start |
| --- | --- | ---: |
| Wi-Fi connected | A | 0:00.00 |
| Wi-Fi lost | A | 0:00.80 |
| PC connected | A | 0:01.60 |
| PC lost | B | 0:02.51 |
| Attention needed | B | 0:03.53 |
| Context window approaching its limit | A | 0:04.53 |
| Context window limit reached | B | 0:05.36 |
| Context compaction starts | C | 0:06.07 |
| Question | A | 0:07.63 |
| Exclamation | B | 0:08.92 |
| Idea | B | 0:09.76 |
| Thinking | B | 0:10.82 |
| Heart | A | 0:11.98 |
| Sweat | A | 0:12.76 |
| Tension | B | 0:13.49 |
| Sleep | A | 0:14.63 |
| Joy | B | 0:16.16 |
| Sadness | A | 0:17.63 |
| Crying | A | 0:18.99 |
| Fear | A | 0:20.38 |

## Event boundaries

- **Network.** Wi-Fi already has independent connect and loss cues. The PC has its own authenticated link cues. The audition pairs Wi-Fi up with a rising contour and Wi-Fi down with a falling contour. The PC alternatives use a pulse or radio texture. [Current network producer](../../cody-device/components/CODY_companion/src/runtime/CODY_device_effects.cpp#L490)
- **Codex alert.** Treat requesting attention, approaching a context limit and reaching a context limit as separate events. The current weekly allowance alarm uses account data and Jump or Surprise cues. The per-context previews use the proposed fresh occupancy or an explicit context rejection. Automatic compaction has its own source, separate from the exact native `Last call`, `Window` and `Free` values currently displayed. [Weekly allowance alarm](../../cody-device/components/CODY_companion/include/CODY_usage_alarm.hpp) · [Native token observations](../../cody-desktop/plugins/cody-codex-plugin/README.md#L220)
- **Compaction.** The native presenter follows authenticated Active and Refreshed boundaries. The Confusion cue helper is exercised by native tests. The registered playback paths currently give us evidence for generic activity sounds during compaction. Dedicated compaction playback still needs an integration check. The proposed sound is a short scan at onset, once per observed chat, turn and compaction sequence. [Presenter](../../cody-device/components/CODY_companion/src/scenes/CODY_onboarding.cpp#L5535) · [Cue selection helper](../../cody-device/components/CODY_companion/src/model/CODY_character_direction.cpp#L481)
- **Manga and moods.** Joy is a visible pet response. Fear is the brief startle driven by observed movement. Sadness and crying have authored scenes in the expressive rotation. When these reactions and their matching manga symbols share a frame, the expression's cue takes precedence. Sounds, quiet hours, microphone capture and higher-priority speech or alerts govern the cues. [Icon mapping](../../cody-device/components/CODY_companion/src/runtime/CODY_device_effects.cpp) · [Mixer policy](../../cody-device/components/LUNASHELL_platform/src/audio/README.md)

## Source and audio checks

Each manifest row points to the original file relative to the private Sfx library. It includes the source offset, output duration, processing recipe and WAV name. These 58 edits use 57 masters. Question B and Joy B use different parts of LoFi Gurbles 04 to give the character a related voice. The edits are ready for individual and grouped listening. Acoustic review of the selected Muse clips on the device remains open.

All 58 WAVs were checked as 16 kHz mono PCM16 with nonzero, unique PCM payloads, quiet endpoints and no digital clipping. The file-level sample peaks range from -22.0 to -12.0 dBFS. Some deliberately soft gestures, especially Thinking and Sleep, need a check on the small speaker. The individual clip payload totals 1072.2 KiB if every variant were embedded. Candidate selection can reduce the size.

[Network sources](<../../artifacts/audio/cody-catalog/network/manifest.json>) · [Attention sources](<../../artifacts/audio/cody-catalog/attention/manifest.json>) · [Codex sources](<../../artifacts/audio/cody-catalog/codex/manifest.json>) · [First four manga sources](<../../artifacts/audio/cody-catalog/manga-a/manifest.json>) · [Character and remaining manga sources](<../../artifacts/audio/cody-catalog/character/manifest.json>)

> **File name** `audio-catalog.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\docs\cody\audio-catalog.md`<br>
> **Path relative to the repository root** `docs/cody/audio-catalog.md`
