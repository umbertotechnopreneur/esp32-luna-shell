> **File name** `audio-inventory.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\docs\cody\audio-inventory.md`<br>
> **Path relative to the repository root** `docs/cody/audio-inventory.md`

# Cody sound inventory and playback review

**Inventory on 3 December 2026 and subsequent implementation review · Cody Companion, ESP32-S3 1.75-inch target**

**The ordinary Muse firmware now has 34 sound IDs with an event that can request them, up from 28.** The recording-enabled variant reaches 40, or 41 with the WhatsApp experiment. Battery, local Wi-Fi, the authenticated PC link and recording now have distinct feedback. The mixer keeps four simultaneous voices and can fade an ordinary effect when an important notice or speech needs its place. [Current mixer behavior](../../cody-device/components/LUNASHELL_platform/src/audio/README.md) · [Current event mappings](../../cody-device/components/CODY_companion/src/runtime/CODY_device_effects.cpp)

**Cody's character voice is ready for a listening decision.** Four local excerpts have been edited into a comparison reel. They have no automatic Home trigger. TTS-enabled builds can already speak text locally. The proposed first use for the selected voice is an occasional wordless reaction when Muse visibly acknowledges a pet or changes expression. [Listen to the four character candidates](../../artifacts/audio/cody-murmur-audition/00-cody-murmur-comparison.wav)

## What the counts mean

The baseline follows the working copy of `main` at `03c4b3cc` on 3 December. The updated counts follow the revised source and generated sample table. An ID counts as used when a compiled producer can submit it under a device condition. Frequency of use, intelligibility, loudness and latency on the physical speaker require separate measurements.

| Unit counted | Baseline | Updated | How to read it |
| --- | ---: | ---: | --- |
| Audio files under `cody-device/assets` in the 3 December inventory | 115 | 115 | 60 WAV, 54 raw PCM16LE and 1 OGG, totalling 2,848,659 bytes. 110 belong to Cody, two to general boot and three to Leg Edition. The four new audition excerpts reside under local artifacts. |
| Distinct waveforms among Cody's 54 raw PCM files | 53 | 53 | WAV and raw usually carry the same samples. The raw `boot-rise` and `cody-eyes_open` files also match each other. |
| Those raw waveforms with an ordinary device trigger | 24 | **28** | The recording-enabled variants reach 25 and 34 respectively. Two additional battery waveforms in the updated application bank are generated directly into C++ and fall outside this raw-file count. |
| Entries in the compiled application sound bank | 19 | **34** | Nine added battery/network cues and six added recording cues. |
| Sound IDs with an ordinary device trigger | 28 | **34** | Originally 17 application IDs, seven pet/onboarding and four local. Now 23 application IDs, the same seven pet/onboarding and four local. The local IDs are touch, Wi-Fi key, preference confirmation and wake. The key uses a shorter slice of the touch buffer. |
| Sound IDs with recording enabled | 29 | **40** | Previously, sending used `Running`. The six lifecycle cues now each have a dedicated trigger. |
| Sound IDs with recording and the WhatsApp experiment | 30 | **41** | The experiment contributes one incoming-message chime. |
| Clips available for manual Studio audition | 26 | **41** | Studio lists all 34 application clips plus seven pet/onboarding clips. This includes clips with no active automatic Muse producer. |
| Source master recordings behind ordinary device cues | 11 | **11** | The original Codex/pet recipes use 12 distinct masters in total. The twelfth serves `Editing`. The first-boot melody is original synthesis. |

The compiled application table grew from 220,800 to 338,240 bytes of PCM. The six pet clips contribute 196,160 bytes and the first-boot melody 147,200 bytes. Combined payload grew from **564,160 to 681,600 bytes**, an increase of **117,440 bytes** before descriptors, local waveform arrays and code. The five application clips available for manual audition without an automatic producer in either current Muse variant are `Editing`, `Running`, `Paused`, `ConnectionLost` and `ConnectionRestored`. [Cody component and embedding rules](../../cody-device/components/CODY_companion/CMakeLists.txt) · [Compiled sample table](../../cody-device/assets/cody/audio/codex-actions/generated/codex_audio_assets.cpp) · [Source and synthesis for added cues](../../scripts/generators/generate_cody_codex_sfx.py) · [Studio audition list](../../cody-device/simulator/windows/cody_studio_audio.py)

### Starting inventory of application sounds, 3 December

| Ordinary Codex clip | Uses in the 3 December firmware source |
| --- | --- |
| Working / Reading | Working accompanies Muse's visible working indicator. Reading accompanies its Thinking symbol. Neither visual establishes that the PC is running a tool. |
| ResponseReady | Authenticated reply ready, Muse Idea. The recording variant also uses it on the three-second countdown. |
| Paused / Interrupted / SessionEnded | Paused signals battery at 20%. Interrupted serves provisioning failure and Muse Sweat. SessionEnded serves the Sleep symbol. Interrupted and SessionEnded also distinguish some terminal voice outcomes. |
| ConnectionLost / ConnectionRestored | PC link loss and recovery. Battery at 10%, 5% and empty reuses ConnectionLost once, twice and three times. Successful Wi-Fi provisioning and opening Options both reuse ConnectionRestored. |
| Question / QuestionReminder | A new pending question gets a 1.8-second bell. An eligible, still-pending question gets a 300 ms reminder at 60 seconds, with a digital peak 3 dB below the initial bell. The question symbol uses Question. Battery at 50% uses QuestionReminder. |
| AnswerReceived / ApprovalRequired | Confirmed delivery of a selected answer and a PC approval request. Muse Heart and Exclamation reuse these clips respectively. |
| ChecksPassed / ChecksFailed | Verified checks outcomes and local Wi-Fi ready/lost outcomes. ChecksFailed also accompanies Muse Tension and an unconfirmed voice outcome. |
| BookmarkSaved / QuestionsOpen / ActivityOpen | Confirmed bookmark, navigation from question previews into events, and navigation to PC-followed activity. With event visuals enabled, a pending PR reuses BookmarkSaved and a new Notice reuses ActivityOpen. |

That table accounts for all **17** ordinary IDs in the original Codex bank. The other two compiled IDs were `Running` (voice send in the recording variant) and `Editing` (manual audition). The retained onboarding switch mentions tool activity and checks-running, while the Muse build selects the event handler in the effects owner. The updated screen mappings appear below. [Event, voice and symbol mappings](../../cody-device/components/CODY_companion/src/runtime/CODY_device_effects.cpp) · [Conditional onboarding handlers](../../cody-device/components/CODY_companion/src/scenes/CODY_onboarding.cpp)

### Pet, local and symbol sounds in both versions

| Pet or local sound | Current trigger and duration |
| --- | --- |
| BootDing / FirstBootMelody | Returning-device boot, 1.20 s. A separate first-boot marker selects a 4.60 s original melody for the first visible boot. Ordinary standby wake has its own 120 ms sound. |
| BirthRise / BirthGreeting | Two birth-introduction transitions, 2.00 s and 1.40 s. BirthGreeting is a composed cue. Spoken words would be a separate feature. |
| Pet Tap / Jump / Surprise | Pet tap is 180 ms, jump 600 ms, surprise 750 ms. The active paths include touch on the mascot, visible motion surprise, guide illustrations and usage alarms. The guide chooses between all three. Usage alarms choose Jump or Surprise by level. |
| UI touch / Wi-Fi key / preference saved | A 30 ms touch, a 20 ms slice for a Wi-Fi keyboard key, and a two-note 120 ms confirmation after a changed preference persists. The separately synthesized local jump helper has no active caller. |

**Eight Muse symbols reuse Codex recordings.** Question → Question, Exclamation → ApprovalRequired, Idea → ResponseReady, Thinking → Reading, Heart → AnswerReceived, Sweat → Interrupted, Tension → ChecksFailed, Sleep → SessionEnded. The display owner waits for the frame that actually showed the symbol, and remembers its previous state. Repainting should stay silent. [Visible-frame triggers](../../cody-device/components/CODY_companion/src/runtime/CODY_device_ui.cpp) · [Usage alarm thresholds](../../cody-device/components/CODY_companion/include/CODY_usage_alarm.hpp)

### Material identified for reuse on 3 December

| Material | Contents and opportunity |
| --- | --- |
| 17 synthesized personality and connectivity sounds | The complete original bank is 128,960 PCM bytes. Seven recordings now serve low battery, charging, Wi-Fi ready/lost, PC ready/lost and provisioning failure (the original confusion clip). The other ten recordings remain available for listening: sleep, fear, joy, hunger, thirst, heat, cold, curiosity, affection and frustration. [Listening reel](../../cody-device/assets/cody/personality-icons/audio/audition-all.wav) |
| 8 rendered cues originally outside the 19-entry Codex playback table | `boot-rise`, `status-open`, `voice-start`, `voice-send`, `voice-queued`, `voice-unconfirmed`, `voice-failure`, `voice-cancelled`. Each has a WAV and a raw PCM file, totalling 16 files. The six voice sounds occupy 50,240 raw PCM bytes, run 1.57 s in total and now have recording lifecycle triggers. Boot-rise and status-open remain outside the device table. [Rendered files](../../cody-device/assets/cody/audio/codex-actions/generated/) |
| Earlier runtime and model-cost | `cody-eyes_open` duplicates BootRise. `cody-audio_ready` is also retained. A rendered model-cost pluck and its source OGG exist alongside a host-side decision path. None adds an ordinary Muse sound ID. [Runtime renders](../../cody-device/assets/cody/runtime/generated/) · [Model-cost source selection](../../cody-device/assets/cody/audio/model-cost/source-selection.json) |
| 10 authored gentle excerpts | Eye-close, soft rustle, page nudge, cloth settle, pencil thought, doodle, water drift, tiny bubble, idle murmur and small stretch. The recipes specify 200–720 ms edits. All ten sources exist. The “idle murmur” recipe uses a machine hum. [Gentle SFX recipes](../../cody-device/assets/cody/audio/gentle-sfx/source-selection.json) |
| 3 vocal audition recipes | Chatter, gurble and murmur, with exact trims and pitch/tempo settings. The previously selected murmur is an edited muffled human voice. The current boot sequence uses the pet/onboarding bank. [Boot greeting recipes](../../cody-device/assets/cody/audio/boot-hello/source-selection.json) |

The repository also contains the general Luna boot render and its Sony *Soft Chime* master, verified byte-for-byte against the archive. Leg Edition has three original motion WAVs and synthesizes matching cues on demand. The desktop plugin's incoming voice WAVs are user recordings. These assets belong to other playback paths and contribute no IDs to the ordinary Cody totals. [General boot assets](../../cody-device/assets/sfx/) · [Leg Edition motion cues](../../cody-device/assets/leg-edition/sfx/README.md) · [Desktop recording receiver](../../cody-desktop/plugins/cody-codex-plugin/mcp/ccp_voice_input.py)

## Inside the original Sfx folder

On 4 December the owner confirmed that the selected masters are in the public
domain. The original recordings referenced by the current selections are now
also retained under [source-masters](../../cody-device/assets/cody/audio/source-masters/).

The supplied folder contains 7,139 files, including **6,583 audio files occupying 47,000,628,740 bytes (43.77 GiB)**. The format counts are 6,580 WAV, 2 OGG and 1 MP3. The other 556 files include project/session files, sampler programs and caches. The inventory found no ZIP, RAR or 7z containers. Each row in the local CSV identifies one audio file by its path relative to the supplied Sfx folder. File counts include any copies and derived material. [Filterable archive inventory](../../artifacts/audio/cody-sfx-library.csv)

| Collection | Audio files | Share of files¹ | What is in it |
| --- | ---: | --- | --- |
| SONY Loops | 2,302 | ██████████████ 35.0% | Electronics, science fiction, humanoid vocals, cartoon effects and everyday foley. |
| BBC Sound effects | 2,240 | ██████████████ 34.0% | Includes 99 electronically generated recordings. Often useful as a source for short edits. |
| 1001 Sound Effects | 1,001 | ██████ 15.2% | Includes 90 science-fiction files and 43 video-game sounds. |
| AKAI Sound Effects | 836 | █████ 12.7% | Sample-library audio. Other AKAI program files are excluded from the audio count. |
| Songs | 186 | █ 2.8% | Music projects, stems and loops. |
| QSee Mobile Prepared | 18 | ▏0.3% | Prepared UI derivatives of 18 sources already present in 1001 Sound Effects. |

¹ Percentages use all 6,583 audio paths on 3 December 2026. The first four collections account for **6,379** paths. Across both complete Codex/pet banks, the 12 used masters have matching archive SHA-256 values. The three vocal recipes introduce three different masters. Two of the ten gentle sources overlap with the Codex/pet masters. The full CSV remains local because it also indexes the owner's music projects.

### What to audition first

Paths below are relative to the owner's Sfx folder. The selection uses file metadata and existing edit recipes. FFprobe was already installed. Duration and channel data describe the files. Tonal fit and perceived loudness on Cody still require listening.

| Candidate | Verified source or recipe | First use to audition |
| --- | --- | --- |
| `1001 Sound Effects/Sci Fi/Little Droid 01.wav` through `04.wav` | Four mono 44.1 kHz originals, 1.648 / 1.189 / 1.122 / 2.542 s. | Four contrasting syllables for a curious look, a pet response or a quiet aside. Audition 150–500 ms edits. |
| `SONY Loops/Sound Design - Sci-Fi/Cyber Talk Assortment.wav` | 7.742 s, mono 44.1 kHz. | Find different openings and endings for a two-syllable robot phrase. |
| `SONY Loops/Vocals - Humanoid/Chatterbug 01.wav` | 23.187 s, mono 44.1 kHz. The boot-chatter recipe already selects 0.10–1.29 s of this file. | Compare the existing edit with the two other boot vocal recipes before designing a voice. |
| `SONY Loops/Vintage Cartoon/Comedy Vocals/LoFi Gurbles 01.wav` and `1001 Sound Effects/Vocals & Wallas/Muffled Talking Male.wav` | Existing gurble and murmur recipes select 0.03–1.25 s and 0.15–1.50 s of the masters. | Compare a comic inflection with a quieter, less intelligible aside. |
| `SONY Loops/Electronics/Synthetic Chirp.wav` and `1001 Sound Effects/Sci Fi/Quick Bleep.wav` | 243 ms and 271 ms. The Sony chirp already contributes to Codex effects. | Use the bleep as a reference for an interface accent. Listen for confusion with the existing notification family. |
| `QSee Mobile Prepared/ui_back.wav`, `ui_next.wav`, `ui_connect.wav` | 64, 135 and 154 ms. The QSee set was prepared for a noisier environment. | Compare back/forward gestures and a pairing-success accent at Cody's normal desk volume. |
| `1001 Sound Effects/Video Game Sounds/Arcade Chirp 01.wav` and `Arcade Chirp Descend 01.wav` | 590 ms and 1.754 s. | Optional playful response to a deliberate pet gesture. Keep it distinct from a question or failure. |

## Screen coverage after implementation

Use an observed transition as the trigger. The same screen can show waiting, success and failure, while a repaint or a return from Details can show old information again. The route keys below follow the current working catalog. [Screen catalog](screen-catalog.md) · [Notification lifecycle](notifications.md)

| Priority and screen | Implemented trigger in the current source | Listening decision or remaining opportunity |
| --- | --- | --- |
| 1 · Voice capture and delivery, `atlas-v1:28/29` | Six dedicated cues cover the three-second start countdown, transmission of END, native Codex queue acceptance, unconfirmed outcome, failure and cancellation. The intermediate “On your PC” receipt stays silent. Capture suppresses playback. | Listen for a clear distinction between sending and acceptance by the native queue. Assess on-device intelligibility and whether a listener mistakes the queue tone for a spoken reply. |
| 1 · Wi-Fi setup, online/offline and finding the PC, `atlas-v1:07–09/14–15/32` | Local Wi-Fi ready/lost and authenticated PC ready/lost have four distinct cues. A successful provisioning session confirms a local IP. A failed provisioning session has its own cue. A local outage suppresses its duplicate peer transition as the connection recovers. Opening Options uses the ordinary tap. | Compare loss of Wi-Fi with closing the PC app while Wi-Fi remains healthy. Reopen Options beside both sounds and listen for any ambiguity. |
| 1 · Battery and charging, `atlas-v1:33/34` | At 50% Cody requests a soft 105 ms tone. At 20% it uses the existing 250 ms low-battery clip. The 195 ms critical motif plays once at 10%, twice at 5% and three times at empty. Charging has its own cue when the power controller reports a transition into charging with external power present. | Listen to all five thresholds at ordinary desk volume. A critical warning can wait for a protected recording only while its banner stays current. Check that it remains recognizable without masking speech. |
| 2 · Muse Home and first-run guide, `next-v1:16`, `ui-v1:guide-*` | Pet taps and visible symbols have sound. A thoughtful face can appear in neutral idle. Guide illustrations reuse Tap/Jump/Surprise. | Tie a quiet nonverbal syllable to the onset of a selected gesture. Keep guide instruction, pairing outcomes and expressive sounds distinguishable. Reuse boot vocal edits and gentle foley first. |
| 2 · Questions, approvals and results, `atlas-v1:23/26/27/31` | Question and reminder are distinct. Approvals, checks and reply receipts have event cues. PR pending may sound like bookmark saved. | Preserve the question bell and reminder. Distinguish PR pending from a saved bookmark. Opening old notifications, scrolling choices and redrawing a result must preserve the original event's one-shot behavior. |
| 2 · Pairing wait, `atlas-v1:07/12/14` | Provisioning completion uses the confirmed local Wi-Fi cue. Failure uses a dedicated motif. The waiting screen has no dedicated ambient sound. | Keep initial entry quiet. After a long wait, a visible fidget may trigger one page nudge or servo stretch. Stop immediately when the session changes or a question needs attention. |
| 3 · Settings, Wi-Fi keyboard, Audio levels and counters | Touch and key taps already differ in length. Changed settings have a specific saved cue. Usage alarms share Jump/Surprise. | Preserve the saved-setting confirmation and short keyboard feedback. Give an actionable usage threshold a two-note signature of its own. Keep scrolling, changing meter values and passive counter refreshes silent. |

### A voice for Cody

Use three degrees of expression. A **single robotic syllable** can acknowledge a deliberate pet. A **short, two-syllable mumble** can accompany one visible thoughtful or settling gesture on Home. A **rare spoken aside** such as “Hmm. Interesting.” can use the local voice when enabled. Give each family an identifiable contour so that none sounds like the first notes of Question, ChecksFailed or a recording prompt.

As a first listening preset, use six short edits across curiosity, affection and settling, with two takes each. Shuffle without immediate repeats and use a one-in-three chance on an eligible idle gesture after at least 90 seconds of quiet. Cap unsolicited sounds at two per ten minutes and intelligible asides at one per session during evaluation. These are starting values for listening, not measured preferences. Default ambient speech to off and give the owner a separate frequency control. Sounds, quiet hours, sleep, pending attention, recording and spoken replies take precedence. Discard a missed aside instead of playing it later.

Use local, pre-edited PCM for syllables on every Cody build. Six 300 ms mono 16 kHz PCM16 edits cost **57,600 bytes** before descriptors. For intelligible words, select a short authored phrase in a supported language and reuse the local eSpeak path. The existing event reader speaks canonical questions, selected answers and reply segments in English. Settings also has a manual “Hello from Cody” preview. Keep ambient phrase text and cooldowns separate from the Codex event ledger. The old yawn/whistle/greeting shuffle and 300 ms whistle offer a design reference in the older model and simulator. Muse's current neutral-idle presenter changes the mouth expression after 20 s without playing a corresponding phrase. [Active Muse presenter](../../cody-device/components/CODY_companion/src/scenes/CODY_pixel_demo.cpp) · [Earlier idle selection](../../cody-device/components/CODY_companion/src/model/CODY_response.cpp) · [Speech request handling](../../cody-device/components/CODY_companion/src/scenes/CODY_onboarding.cpp)

## How the updated player drives the speaker

The ES8311 speaker receives one mono PCM output. A single worker mixes up to **four independent voices** into that output. Four effects may overlap. A TTS stream reserves one of the same four positions, leaving room for three effects. Seeing a single speaker stream in diagnostics is compatible with hearing several sounds at once. [Output worker](../../cody-device/components/LUNASHELL_platform/src/audio/LUNASHELL_audio.cpp#L2443) · [Four-voice mixer](../../cody-device/components/LUNASHELL_platform/include/LUNASHELL_audio_mixer.hpp)

**Figure 1. Current source and data ownership on the speaker path**

```mermaid
flowchart TB
  subgraph sources["Producers own event meaning"]
    E["Device effects<br/>Wi-Fi, PC, battery and notices"]
    P["Display owner<br/>pet, visible symbols, touch and boot"]
    T["Local eSpeak worker<br/>utterance and buffered samples"]
  end
  subgraph engine["Platform audio owns admission and rendering"]
    A["Cue admission<br/>slot, deadline, lifecycle and policy"]
    S["TTS stream reservation<br/>one position in the same four"]
    M["Output worker<br/>up to four voices, one mono PCM block"]
  end
  E -->|"one selected event per update"| A
  P -->|"ID and borrowed immutable samples"| A
  T -->|"bounded PCM stream"| S
  A -->|"accepted voice states"| M
  S -->|"available speech frames"| M
  M -->|"mixed PCM"| C["ES8311 codec and speaker"]
  M -->|"speaker reference when active"| V["Voice front end<br/>echo cancellation"]
  C -->|"write outcome via output owner"| D["DeviceSnapshotService<br/>level, rate, volume and status"]
```

**Format and output.** The renderer accepts PCM and generated triangle, square, saw and noise sources, individual gain, delay, attack and release. PCM positions use linear interpolation into the transport clock. The output worker uses up to `min(320, rate / 50)` frames per block, about 20 ms at 16 kHz or 14.5 ms at 22.05 kHz. End-to-end latency also includes admission, scheduling and codec output. While a notice plays, ordinary effects ease to 60% of authored gain. During speech, effects ease to 30% and notices to 70%. The gain ramps take 12 ms down and 70 ms up. The renderer sums in 32 bits, clamps to PCM16 and supplies the mixed reference to echo cancellation. Physical clipping and loudness remain unmeasured. [Sample conversion and summing](../../cody-device/components/LUNASHELL_platform/include/LUNASHELL_audio_mixer.hpp) · [Gain and output policy](../../cody-device/components/LUNASHELL_platform/src/audio/README.md)

**Profiles and speech.** The bare `cody-companion` catalog variant has speaker output without TTS or voice capture. The interactive firmware menu defaults to `tts-flash` for Cody when no feature was specified. Flash TTS carries English. The SD TTS variant can also load Italian, Mandarin and Cantonese data. The wake-word variant adds the dual microphone input and flash TTS. The SD language files serve eSpeak. Muse plays short effects from compiled samples. [Variant catalog](../../cody-device/config/sdkconfig/v1/catalog.json) · [Menu selection](../../scripts/commands/menu.ps1) · [Local TTS and languages](../../cody-device/components/LUNASHELL_tts/src/LUNASHELL_tts.cpp)

### Why two events can still sound like one

**Figure 2. Two near-simultaneous events, from the application to the speaker**

```mermaid
flowchart TD
  I["Wi-Fi or battery edge and a notice arrive"] --> W["Device effects chooses one winner for this update"]
  W -->|"eligible event"| G{"Policy allows it?"}
  W -->|"other event"| L["Only a still-current event with an explicit retry path can return"]
  G -->|"no"| N["Report suppressed, or the relevant policy error"]
  G -->|"yes"| B{"Free voice or eligible effect to release,<br/>and cooldown satisfied?"}
  B -->|"no"| X["Return busy or cooldown disposition"]
  B -->|"yes"| R["Admit the request<br/>Fade a displaced effect over 8 ms if needed"]
  R --> F{"Still current when the worker starts?"}
  F -->|"no"| Z["Expire or cancel"]
  F -->|"yes"| H["Mix with previously admitted audio and report the outcome"]
```

1. **Before the mixer**, the device-effects update chooses one winner among simultaneous observations. Critical battery and voice warning outrank a generic notice. Other callers, including touch or pet, can submit independently. The event owner keeps one current pending semantic sound, with a 2.5 s window. Visible Muse symbol/working effects have their own bounded retry while the same visual remains visible, up to 4 s. A new observation or a screen change can retire an older one. [Effect selection and retry](../../cody-device/components/CODY_companion/src/runtime/CODY_device_effects.cpp#L339) · [Muse retry window](../../cody-device/components/CODY_companion/src/runtime/CODY_device_ui.cpp#L3733)
2. **At admission**, a fifth ordinary effect can receive `DROPPED_BUSY` together with `ESP_OK`. A foreground notice or speech request can displace an eligible ordinary effect, preferring a voice that has not yet rendered and then the oldest eligible voice. A playing effect fades over 8 ms. One notice can wait for this handoff. Equal-priority notices and pinned or explicit system/user PCM keep their leases. A caller must inspect its admission disposition. Ordinary Codex activity has a 1.5 s cooldown and Muse normally assigns a 200 ms request-start expiry. [Admission and ownership](../../cody-device/components/LUNASHELL_platform/src/audio/README.md) · [Slot selection](../../cody-device/components/LUNASHELL_platform/include/LUNASHELL_audio_mixer.hpp)
3. **During rendering**, the worker revisits active voices at each block. It honors policy changes and standby. The application also suppresses ordinary effects during recording. The voice front end receives the mixed speaker reference for echo cancellation when active. The snapshot records mean absolute level, current rate and volume. A mixed output uses cue ID zero when several voices contribute. That snapshot cannot identify which two notices competed or tell how many samples clipped. [Block selection and identity](../../cody-device/components/LUNASHELL_platform/src/audio/LUNASHELL_audio.cpp#L2443) · [Capture-phase rules](../../cody-device/components/CODY_companion/src/runtime/CODY_device_effects.cpp)

The fixed typewriter mailbox has its own purpose. The application mixer admits ordinary short effects up to 350 ms, pet cues or a single Codex notice up to 2 s, and boot music up to 5 s. These limits determine how much of a library recording an editor can submit as one clip. [Audio ownership](../../cody-device/components/LUNASHELL_platform/src/audio/README.md) · [Input limits](../../cody-device/components/LUNASHELL_platform/src/audio/LUNASHELL_audio.cpp#L2680)

## Engineering and listening checks

On the 1.75C, a Debug wake-word build with `-AudioAudition` exposes **Test sounds** under **Preferences > Behavior > Alerts & voice > Read aloud**. Select it with Sounds enabled and quiet hours inactive. The board speaks the same English sentence twice. The second pass adds a question bell while speech is playing. The battery, network and recording clips follow in that order. The audition uses the real TTS and speaker owners and logs each completed request to USB. Testing event detection requires real inputs for the corresponding device service.

The native mixer and event-producer contracts passed on Windows. Studio rendered all 41 cues to nonzero 22.05 kHz output and verified distinct PCM for the 15 added cues. Sounds, volume, quiet hours and cancellation checks passed. The run reported 58 tests with two skipped preference symlink cases because the Windows account lacked symlink privileges. The ESP32-S3 Debug build with wake-word, voice input and flash TTS produced a 6,426,736-byte image with 12% of the application partition free. The device still needs a listening test. [Application image](../../artifacts/build-cody-companion-wake-word-debug/esp32_luna_shell.bin)

| Area | Implementation status | Evidence to collect |
| --- | --- | --- |
| Request accounting | The owner exposes per-request dispositions and sequences. Aggregated counts by event, mix role, cause of suppression, clipped samples and latency remain open work. | On the native PCM sink, submit two staggered clips, four clips, then a fifth. Compare the individual outcomes with mixed blocks. Repeat with three effects plus local speech. |
| Mixer priority | The native contract exercised a fifth notice, speech admission, terminal acknowledgement, PCM gain ramps and stream cancellation. | On the physical speaker, check speech intelligibility, continuity and latency from event to first output block. [Native mixer contract](../../scripts/tests/audio_mixer_contract.cpp) |
| Battery, network and dictation | The revised producers implement the dedicated sounds and preserve their triggering conditions. | Compare local Wi-Fi vs PC disconnect, a threshold crossing vs failed checks, and sending vs native queue acceptance. Listen with the display hidden, then check the matching screen. Re-enter a screen and check that the event stays consumed. [Native device sound contract](../../scripts/tests/cody_native/device_sound_contract.cpp) |
| Muse voice | The four comparison clips are available for selection. A gesture-linked scheduler, optional ambient phrases and a frequency control remain proposals. | Once a voice is chosen, listen during long idle, pet interactions, a simultaneous question, active TTS, microphone recording, quiet hours and standby/wake. Measure perceived repetition, false wake-ups, CPU, stack and memory headroom on the board. |

The native Studio/simulator can render mixer PCM and expose block, peak and nonzero-frame observations for repeatable overlap and cancellation checks. The inventory quantities above come from filesystem enumeration, hashes, sample comparisons, FFprobe metadata and static source tracing. The remaining acoustic decisions require listening to the physical speaker and microphone at the owner's usual volume. [Native audio backend](../../cody-device/simulator/native/CODY_host_audio_runtime.cpp) · [Studio audio probe](../../cody-device/simulator/windows/cody_studio_audio.py)

> **File name** `audio-inventory.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\docs\cody\audio-inventory.md`<br>
> **Path relative to the repository root** `docs/cody/audio-inventory.md`
