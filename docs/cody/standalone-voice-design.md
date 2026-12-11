> **File name** `standalone-voice-design.md`<br>
> **Full path** `E:\Cody\worktrees\codi-standalone\docs\cody\standalone-voice-design.md`<br>
> **Path relative to the esp32-luna-shell repository root** `docs/cody/standalone-voice-design.md`

# Cody Standalone — a day with Cody, from “Sofì” to a spoken reply

**Design for review · 5 December 2026 · Waveshare ESP32-S3 Touch AMOLED 1.75C · Personal device**

Cody is a pocket companion that lives on the round display and answers when spoken to. **Cody** is its default personal name, which the owner can change, **Muse** is the character on screen, and **“Sofì”** is the intended wake word. Touch, motion, expressive sounds and the rhythm of sleep belong to the device. For a conversation, Cody connects directly to OpenAI over Wi-Fi at home or through a phone hotspot.

The four ImageGen storyboards below show the proposed experience on the Waveshare 1.75C. Their Italian captions sit outside the device. Each picture captures a moment to evaluate on hardware. The branch `codi-standalone` begins from `186d9fac` on `main`. Its product scope is this one companion and its direct voice connection. The engineering sections below describe the work still required.

## Development milestones

Phase one delivers a standalone speaking pet. Each milestone ends with something the owner can try on the 1.75C before the next expands the scope. Phase two begins with a separate decision on account data and integrations.

| Milestone | Work | What the owner must be able to do |
|---|---|---|
| **1A · A clean standalone boot** | Separate the target and asset lists. Strip CCP, remote event and quota work from the standalone build. Keep Muse, board support, keyboard, Wi-Fi, sensor snapshots, audio, WakeNet and local TTS. Capture a baseline for executable space, internal RAM and PSRAM. | Power on with the PC off and no network. See Muse wake on a clean Home and reach device setup. Confirm the standalone target never waits for CCP. |
| **1B · A pet that lives offline** | Connect care, startle, tilt, shake, affection, naps and the daily rhythm to one local state machine. Connect the local synthesizer to the shared mixer. | Stroke to reassure a startled Muse, tilt and shake it, watch it doze, and see hunger follow the measured battery. Hear a locally synthesized phrase with Wi-Fi off. |
| **1C · The first meeting and pairing** | Deliver the name, color/monochrome and local voice preview, the fixed “Sofì” cue, a resumable tour and the setup choices below. Evaluate Italian voice data in internal storage. | Name the pet, hear the selected name with the available voice, skip connectivity and return later. Complete the on-device Wi-Fi route and the supported phone routes. Verify the chosen name after restart and failure recovery. |
| **1C.1 · Local Web setup** | Implemented in source. Cody serves an Italian page with device preferences and physical approval of a project key. The offline Home can show the original globe after Muse falls asleep. | Scan or type the address, compare the certificate, change a setting, then approve or reject a key on Cody. Build, browser and device acceptance are pending. [Setup flow](#milestone-1c1--local-web-setup) |
| **1D · One recorded exchange** | Implemented in source. Hold/release quick turns, explicit Record & review, text confirmation and a spoken reply over direct TLS from Cody. | Ask a question with the PC off, hear the answer, stop it, and retry deliberately from a surviving draft. [Recorded exchange](#milestone-1d--one-recorded-exchange) |
| **1E · A natural Live conversation** | Retain speech at the wake boundary, start Wi-Fi in parallel, drive Muse from actual speaker output and handle double talk. | Say “Sofì, traducimi…” in one breath, interrupt a spoken answer with a correction and end the call. The pet resumes its local mood. |
| **1F · Physical acceptance** | Verify offline reading in each offered local language, chat recovery, gestures, grayscale, frame rate, echo, credentials, reconnects and power. Evaluate a larger voice only with measured headroom. | Run a full day/night scenario on battery, including repeated voice calls. Compare measured latency and energy with the baseline and review the real speaker and microphone. |
| **2A · Codex data feasibility** | Verify authorized sources, scope and account identity for work activity, credits, remaining balance and the five-hour and weekly windows. Record source units, reset times and freshness independently. | For each proposed value, show a verified account example or mark it unavailable. Distinguish a currency balance, credits, plan-window usage and standalone API charges. |
| **2B · Optional useful answers** | After 2A, add an on-demand spoken answer or one small detail view for supported data. Make any dependency on a desktop integration explicit and optional. | Ask for remaining quota and hear which window, account and observation time it belongs to. With that integration off, the standalone pet and voice still work. |

A nickname, a mood and a voice turn have distinct owners. Changing the nickname never changes the detector. Hunger cannot fabricate a battery measurement. An API key for spoken conversations is not evidence of access to Codex account limits. The interpreter and explicitly saved ideas are candidates for subsequent product review.

### Milestone 1A as installed on the 1.75C

Select the `cody-standalone` profile. On its first cold boot the device plays the existing VibeWare floppy sequence and one-time melody, subject to sound settings. Muse fades in and greets the owner. The next screen keeps Muse on the display with **Touch Muse**. A fresh press and release on the portrait saves the meeting locally and opens Muse Home. A touch held during the introduction, a tap outside the portrait or a drag does not complete the meeting. If the write fails, the same screen invites another tap. Subsequent boots open Home. The greeting, birth and music use standalone settings so installing this profile on a previously configured Companion still gives Muse a first meeting.

```mermaid
flowchart LR
    Boot["First cold boot"] --> Floppy["Floppy and first-boot melody"]
    Floppy --> Birth["Muse appears and greets you"]
    Birth --> Touch["Touch Muse"]
    Touch -->|Fresh tap on portrait| Save["Save meeting locally"]
    Save -->|Confirmed| Home["Muse Home"]
    Save -->|Write or readback failed| Touch
    Again["Later boot after the meeting"] --> Home
    Home -->|Press BOOT| Settings["Local preferences"]
    Settings -->|Back| Home
```

From Home, press **BOOT** to open preferences. Wi-Fi setup can be started there whenever the owner chooses. **Replay intro** schedules the birth animation for the next restart and keeps the completed meeting. The guidance for name, appearance and voice below describes later milestones. Physical display, touch, sound and power acceptance are tracked in [active work](../../TODO.md).

```powershell
# Run set-target once in an empty build directory.
.\scripts\device.ps1 set-target -Board waveshare-esp32s3-touch-amoled-1.75c -Profile cody-standalone -BuildMode Debug -BuildDir artifacts/fw-1a
.\scripts\device.ps1 build -Board waveshare-esp32s3-touch-amoled-1.75c -Profile cody-standalone -BuildMode Debug -BuildDir artifacts/fw-1a -Jobs 8
```

The 1A Debug app built for the 1.75C is 6,343,392 bytes. Each 7,798,784-byte OTA slot has 1,455,392 bytes free (18.66%). The speech model image is 873,366 bytes in its own partition. The native simulator exercised the first meeting with Wi-Fi disconnected and existing Companion settings, followed by another boot with the same saved state. It reached Muse Home and local preferences on both runs. On the physical 1.75C, USB flashing preserved the settings partition. The board reported completion of the birth sequence and entry into the greeting at 20.8 seconds. A later snapshot during the greeting reported 62,011 bytes of free internal RAM (largest block 38,912) and 5,061,012 bytes of free PSRAM. The board had a synchronized network clock during this run.

### Milestone 1B on the 1.75C

The standalone Home owns Muse's care and rest while the pet is on screen. A stroke across the head or cheek is a caress. Tilt changes Muse's balance, and a distinct shake gives one hop. A sudden sound in a quiet room can startle Muse. Stroke again to reassure it. Low battery supplies the hunger signal; confirmed charging supplies the feeding signal. When the battery observation is unavailable, the device suspends that interpretation.

On an idle Home, the initial daytime timings are 25 seconds to doze and 50 seconds to sleep. At night or during a confirmed quiet period they are 15 and 35 seconds. Both sequences fit within the default 60-second panel standby delay on battery. An unset clock uses the daytime nap timings. The change to morning alone does not wake Muse. The power service still owns the panel and standby. The first hunger threshold is 20%. It clears at 23% or when the power-management chip confirms a full charge. Transient emotions stay in memory.

To hear the voice from flash, open **BOOT → Preferences → Audio → Say hello**. With the default nickname, Cody says “Hi, I'm Cody. I'm happy you're here.” In 1C the greeting uses the saved nickname. The installed voice is English. Sounds, output volume and quiet hours apply to playback through the shared mixer.

```mermaid
flowchart LR
    Touch["Home touch on Muse"] -->|Care or wake| Pet["Local pet state"]
    Sensors["DeviceSnapshotService"] -->|Motion, battery, clock| Pet
    Mic["Microphone levels from the existing audio feed"] -->|Abrupt rise over room level| Sensors
    Mixer["Shared speaker mixer"] -->|Playback inhibits startle| Sensors
    Pet -->|Pose and manga symbol| Muse["Home on the round display"]
    Audio["Audio: Say hello"] -->|Local English synthesis| Mixer
```

The source is implemented. Build, simulator and physical acceptance for 1B are pending. [Deferred checks](../../TODO.md#standalone-1b-on-the-175c)

### Milestone 1C on the 1.75C

After the floppy, melody and birth, touch Muse and use the native keyboard to keep **Cody** or choose a nickname of up to 24 printable ASCII characters. The name belongs to the pet. Its owner name and the wake cue remain independent. The appearance screen previews the same Muse as you adjust hue, saturation or black and white. The English voice in flash can pronounce the confirmed nickname before Wi-Fi setup.

```mermaid
flowchart LR
    Greeting["Touch Muse"] --> Name["Name · Cody prefilled"]
    Name -->|Confirm nickname| Look["Hue, saturation and monochrome"]
    Look -->|Confirm appearance| Pair["Hear my name · choose connectivity"]
    Pair -->|Skip pairing| Home["Offline Muse Home"]
    Pair -->|Set up Wi-Fi| Setup["Local Wi-Fi setup"]
    Home -->|BOOT when needed| Preferences["Preferences"]
    Preferences --> Setup
    Preferences -->|Personalize Muse| Edit["Edit name and appearance"]
    Edit -->|Save both| Preferences
```

Each confirmed step saves the profile locally so a restart can resume the first unfinished step. A device that finished the 1A meeting starts with naming. From Home, open **BOOT → Preferences → Personalize Muse** to edit the name and appearance together. **Save** returns to Preferences. The wake cue is **Sofì**. The target still uses its existing Sophia acoustic model. Detection of the Italian pronunciation awaits a physical trial. The English preview works with the available English voice, including when the owner chooses to stay offline. Build, simulation and device acceptance for this milestone are deferred. [1C acceptance](../../TODO.md#standalone-1c-on-the-175c)

## A day with Cody

### First meeting and appearance

On first boot Muse looks up and waits for a touch. The owner can give it a personal name on the native keyboard or keep Cody. Then the owner can keep its familiar cream coat, turn the hue wheel, lower the saturation or choose black and white. Its face and silhouette stay recognizable across every choice. A local preview shows attentive eyes and a talking mouth before Wi-Fi setup. With the default name and an available Italian voice, an unhurried first meeting can include **“Ciao, sono Cody. Come posso aiutarti?”** If the owner has already asked a question, that question gets the first answer.

![First boot on the round 1.75C, then listening and speaking with the same Muse in color and grayscale](standalone/first-boot-color-and-mono.png)

*Figure 1. The left column shows hue, saturation and monochrome controls. The other two columns show the same character listening and speaking. The tight dots and exclamation mark read differently from an open mouth and wider stars even in grayscale.*

### Touch, gravity and play

During the day a swipe across the head or cheek is a caress. Muse leans in, closes its eyes briefly and shows one heart. When the owner tilts the puck, Muse shifts its weight against gravity, lifts one mitten to balance and settles as the device steadies. A deliberate shake produces a short hop and landing. These are local interactions and work with Wi-Fi off. Reuse the existing character direction and read touch and IMU observations through the platform snapshot. A stale measurement cannot trigger a reaction. [Character behavior](behavior.md) · [Character direction](../../cody-device/components/CODY_companion/src/model/CODY_character_direction.cpp)

![A caress, tilt and shake followed by Cody falling asleep, stretching awake and greeting the owner](standalone/gestures-and-daily-life.png)

*Figure 2. Read left to right. One heart acknowledges a stroke, the tilted case shows the balancing gesture, and the shadow under the feet makes the jump legible. The lower row follows the same character through sleep, waking and greeting.*

| Owner action on Home | How Cody resolves it |
|---|---|
| Quick tap, then lift | Reveal the small action layer. A tap on a visible control performs that control's action. |
| Start moving the finger over Muse | Recognize the stroke once it crosses the movement threshold before the hold is accepted. Consume the contact as a caress. Lifting the finger completes the gesture. |
| Hold still until capture starts | Muse adopts the listening pose. From that point, release sends the quick recorded turn. Sliding into the cancel area discards it. The same contact cannot also count as a caress. |
| Tilt or shake | Follow fresh IMU observations. One shake produces one hop, then settles before another can be admitted. A shake never sends a draft or interrupts a call. |
| Tap a dark panel in ordinary standby | First restore the character and controls. A new deliberate gesture can begin recording. An accepted voice wake takes its own immediate capture path. |

### Pauses, sleep and a sudden sound

A pause starts with slower breathing and a blink. Given more quiet time, the eyelids droop, the head tips and a small **z** appears. At a natural stopping point Muse curls up with **Zzz**. Use the local clock and the owner's quiet-hours setting for the night routine. After a daytime pause a look around or a stretch is enough. At night use dimmer artwork, a quieter manner and a short farewell before the power owner turns the panel off. On the next morning interaction Muse stretches awake. The clock changing to morning by itself need not light the screen, play a greeting or open a voice session. Without a valid clock, inactivity can still lead to a nap and the next deliberate interaction can wake it.

![Cody resting, dozing and asleep, then curious, startled and reassured by a caress](standalone/rest-sleep-and-reassurance.png)

*Figure 3. Half-closed eyes and a single z show the transition into sleep. Closed eyes and the Zzz balloon mark settled sleep. The bottom row distinguishes a curious glance, a brief startle and recovery after a touch.*

During quiet Home use a sudden external sound can make Cody startle once, raise its hands and show the Sweat symbol. Let it settle on its own, or sooner when stroked. Explore a gentler sideways glance and a Question symbol for a softer unexpected sound. Use a bounded local sound-level change relative to the room and a cooldown. Suppress this reaction during capture, speech and local sound effects so Cody cannot frighten itself. The owner can see these expressions in monochrome with Sounds off. No ambient audio needs to leave the device for these reactions. A person pausing to find a word during a call keeps the floor. Start the pet's inactivity timer again when the conversation ends.

### From “Sofì” to a conversation

Imagine Cody dozing beside the owner. **“Sofì, traducimi in inglese: arrivo tra dieci minuti.”** The eyes open on the local wake event. A small exclamation mark and close blue sparks acknowledge the owner as the device holds the start of the sentence and brings up the network. Green stars spread and the mouth opens when the first audible syllable reaches the speaker. Cody answers **“I’ll be there in ten minutes.”** The owner can interrupt with **“Anzi, quindici.”** Muse stops its mouth, looks up and listens. Cody answers **“I’ll be there in fifteen minutes.”** End the call and Muse goes back to the locally appropriate day or night pose.

![Full duplex conversation compared with recording a message, explicitly sending it and hearing the reply](standalone/live-and-recorded-turns.png)

*Figure 4. The upper row shows Live with the microphone still open during Cody's answer. The lower row shows Record & review with a local recording, an explicit Send and speaker-only playback. The quick hold-and-release shortcut skips the separate Send screen.*

```mermaid
flowchart TD
    Home["Local Home · awake, dozing or asleep"] -->|"stroke, tilt, shake or external sound"| Play["Local gesture or expression"]
    Play -->|"motion settles"| Home
    Home -->|"Sofì or Talk"| Live["Live · hear the complete phrase"]
    Home -->|"hold still"| Draft["Quick local recording"]
    Home -->|"Record and review"| Review["Local draft"]
    Review -->|"Send or transcribe and confirm"| Reply["Spoken answer"]
    Draft -->|"release to send"| Reply
    Draft -->|"slide to cancel"| Home
    Review -->|"discard"| Home
    Live -->|"first audible output"| Speak["Muse speaks while listening"]
    Speak -->|"owner interrupts"| Live
    Speak -->|"End or call finishes"| Return["Release voice resources"]
    Live -->|"End or connection failure"| Return
    Reply -->|"playback ends or Stop"| Return
    Return -->|"local time, quiet hours and activity"| Home
```

### The voice behind the face

Use the same character brief for Live and recorded replies. The device owns gestures and timing. Give the voice model only the context needed for this turn, such as language, a valid night-time setting or an explicit translation request. A pet reaction can complete in silence.

> You speak as the owner's little round companion. Use the saved pet name supplied by the device, defaulting to Cody. Speak in the owner's language, warmly and briefly. At a first introduction you can say “Ciao, sono Cody. Come posso aiutarti?” with the owner's chosen name substituted for Cody. At night, if called without a question, a soft “Sono qui” is enough. When the owner gives a task, answer it immediately. For a translation, speak the translated phrase in the requested language. Accept corrections naturally. Mention only gestures, device actions and saved items that the device has actually confirmed.

Two ideas from the review can follow the core experience. **Hand-to-hand interpreter** would let the owner choose a language pair, hear a translation and pass Cody to the other speaker for a deliberate button-held turn. **An idea kept for later** would let “Sofì, tienimi questa idea” save selected text locally, show the Idea bulb after a successful write and retrieve or delete it later. Both are proposals. The first conversational milestone is one good exchange and a convincing return to life as a pet.

## The local pet state machine

Use one deterministic owner for care and emotion. Reuse the current character-response model for motion inertia, stress and fatigue and the existing affection owner for the recognized caress. Feed both from timestamped, valid observations in `DeviceSnapshotService`. Muse selects a pose from those values. OpenAI supplies language while a voice interaction is active. [Character response](../../cody-device/components/CODY_companion/src/model/CODY_response.cpp) · [Affection owner](../../cody-device/components/CODY_companion/include/CODY_happiness.hpp) · [Canonical sensor data](../bsp/core/device-snapshot.md)

Model **care needs** (energy and affection), **temporary emotion** (calm, curious, content or startled) and **daily rhythm** (awake, dozing or asleep) independently. Hunger can persist while a caress changes the expression from startled to content. During voice, listening and speaking take visual priority. Safety-critical device warnings, explicit Stop and shutdown retain their normal platform priority.

| Need or transition | Evidence and guard | What Muse communicates |
|---|---|---|
| Energy → hungry → feeding → satisfied | Derive hunger from the measured battery percentage, use hysteresis around existing low-battery thresholds and consume a fresh sample only once. A confirmed charging state can show feeding. Recovery follows a real rise in charge or a valid full indication. A cable alone cannot establish recovery. On stale/absent data suspend the inference and retain real technical battery warnings separately. | Slower posture or a brief food-seeking gesture. Plugging in can show relief. A fuller pose follows actual recovery. The owner's charging action is the food. |
| Calm → seeks affection → content | Advance the existing affection/bond model with eligible awake time. A single deliberate caress gives one positive change. Observe standby and avoid catch-up penalties after a long absence or reboot. | Lean closer or seek a touch occasionally. One heart and a brief afterglow on a caress. |
| Calm → curious/playful → calm | Fresh accelerometer/gyro observations select a balancing lean or one shake hop. Debounce the motion and let the pose settle. | Gaze, arms and weight shift with tilt. A shake produces a jump. |
| Calm → startled → reassured | A qualifying external sound above the local room baseline may startle Cody. A cooldown blocks repeated starts. A gentle stroke or time restores calm. Active speech, capture and the pet's own cues inhibit startle. | Raised hands and Sweat, then a softened pose. No background upload. |
| Awake → dozing → asleep → awake | Eligible inactivity with a valid local time can select daytime nap or night sleep. Quiet hours govern sounds. Accepted wake speech or deliberate touch returns Cody to attention; a still-active turn takes precedence over idle timers. | Blink, small z, then Zzz. A morning stretch appears on the next interaction. Unknown clock permits a plain nap only. |

```mermaid
stateDiagram-v2
    [*] --> Calm
    Calm --> Curious: gentle novelty or tilt
    Curious --> Calm: motion settles
    Calm --> Startled: abrupt external sound
    Startled --> Content: caress
    Startled --> Calm: recovery timeout
    Calm --> WantsAffection: eligible awake time
    WantsAffection --> Content: caress
    Content --> Calm: afterglow fades
    Calm --> Dozing: idle and no voice turn
    Dozing --> Sleeping: continued rest or night
    Sleeping --> Calm: local wake
    Dozing --> Calm: deliberate interaction
```

This figure follows the **visible expression** through representative transitions. Feeding and the daily rhythm retain their own values throughout. Keep the state bounded across reconnects. Persist identity, appearance, quiet hours and mini-pet preferences. Start transient fear and motion in a settled state after reboot. **Mini-pet options** can be one short list for care reactions, motion play, sensitivity to outside sounds, daily rhythm and quiet hours. Offer Normal as the initial temperament and Reduced reactions for a quieter companion. Critical battery feedback stays available whenever the power owner has a valid reading.


## The interaction

| Action | What the owner experiences | What Cody does |
|---|---|---|
| Say “Sofì” and continue, or tap Talk | Muse opens its eyes and visibly listens. The owner can continue speaking immediately. | Starts a Live conversation. Captures locally while Wi-Fi, TLS and the session start. |
| Hold Muse, speak, then release | The preview teaches push-to-talk. Slide away before releasing to cancel. | Capture locally during the hold. Release sends the recorded turn to Realtime mini for a spoken reply. |
| Choose Record & review | Muse introduces itself and then listens until Stop or the recording limit. The owner can listen to the recording, discard it, send it or request a transcript. | Plays the introduction and the draft locally. Transcribe uploads the recording for review. Send asks the model for a spoken answer. |
| Review a transcript | The owner can read the whole draft, correct or dictate it again, and press Send. | Sends the approved text as the user message. No assistant answer is requested during transcription. |
| Select Read on a saved message | Muse reads through the speaker. Stop ends playback immediately. | Use local TTS when the language is installed. Offer online reading explicitly for other voices or languages. Microphone upload stays off. |
| Tap End or leave a finished call idle | Muse returns Home. The radio can go back to sleep. | Stops capturing for the call, closes the session, releases audio buffers and applies the local idle policy. |

The existing Talk, Record and Read labels here describe actions. On Home the character gets the center of the round screen. Hold Muse for push-to-talk. Reveal Talk and Record & review with the small action layer. History and device settings belong one level down. Keep PWR for standby and shutdown and preserve the existing BOOT navigation. While idle and awake, retain the familiar mascot interactions. The panel may sleep on battery. Muse remains the first thing the owner sees on wake. [Cody layout](layout.md) · [Display geometry](../bsp/boards/waveshare-esp32s3-touch-amoled-1.75/display-geometry.md)

### Milestone 1D · One recorded exchange

The BOOT menu's **Mode** entry switches between **Mascot** and **Meter** and saves
the selection. Meter opens the weekly Codex reset countdown. A tap alternates it
with the Credits screen when the latest confirmed account reports a positive
finite balance. Both screens omit percentages. When the balance becomes
unavailable, Meter returns to the reset countdown. While recording in
**Record & review**, the listening screen uses the native ribbon driven by
current microphone levels.

The BOOT menu opens **Wi-Fi** directly and offers **Pairing** alongside
**Mode**. Muse occupies the center of the screen while Wi-Fi is connecting.
The first-run tutorial resumes from its saved page and covers BOOT, Wi-Fi,
Pairing, and tapping Meter to switch views. It can also be opened from Settings.
Pairing is offered after the first-run tutorial. Muse thinks while Cody
requests a one-time code. The instructions show the code and explain how to
scan and approve Codex sign-in from the phone. One tap reveals the QR by
itself with its four-module quiet zone. Another tap goes back to the menu
while the phone approval can still complete. Muse dances when the account
links and looks sad if the attempt fails. The personal prototype
uses the internal Codex device-code and read-only usage interfaces over TLS.
It keeps the refresh credential in the device's encrypted settings record,
separate from the voice project key. The device refreshes Meter over Wi-Fi
with the PC off. Authorization and live account readings require board acceptance.

The standalone source adds two touch paths from Muse Home. Hold Muse still for about 400 ms and speak when the screen says **Listening**. Release on Muse to send the audio or slide off before releasing to cancel. A moving stroke still counts as a caress. For a deliberate recorded turn, choose **Record & review**. Muse shows **Speaking** while the installed offline English TTS says **“I'm [name]. I'm listening.”** using the saved pet name. Cody starts saving the spoken message after the phrase and a short speaker tail. If the introduction is muted or unavailable, Cody proceeds to **Listening**. The quick hold starts without an introduction. Tap **Stop** to keep a local draft. Both paths cap recording at 12 seconds. At the cap Cody keeps the draft and waits for an explicit **Send**, even in the hold gesture.

From **Recording ready**, choose **Listen** to hear the original recording through Cody's mixer. **Stop** returns to the same draft. **Transcribe** uploads the WAV explicitly to `gpt-transcribe` and keeps the original PCM in RAM, so **Listen** also works from the transcript. Listening uses the local speaker without calling OpenAI. The transcript can be paged through. **Send** from the recording asks for a spoken answer to the audio. Use **Edit** to change short ASCII text or **Add note** to append a correction to a longer or non-ASCII transcript when space permits. The display substitutes glyphs it cannot render. The retained text is UTF-8, and **Send** submits that text as the question. **Discard** clears the current draft. When Wi-Fi or a request fails and the draft survives, Cody leaves it in RAM for an explicit retry. A transport failure can leave delivery uncertain. Each new send uses its own session.

```mermaid
flowchart TD
    Home["Muse Home"] -->|Hold still for about 400 ms| Quick["Listening. Keep holding to record."]
    Home -->|Record & review| Intro["Muse introduces itself through offline TTS"]
    Intro -->|Phrase and speaker tail finish, or muted| Record["Listening. Tap Stop when ready."]
    Quick -->|Slide off before release| Home
    Quick -->|Release on Muse| SendAudio["Send recorded audio"]
    Quick -->|12-second limit| Draft["Recording ready. One RAM draft."]
    Record -->|Stop or 12-second limit| Draft
    Draft -->|Send| SendAudio
    Draft -->|Transcribe WAV| Review["Review transcript. Edit or add a note."]
    Review -->|Send| SendText["Send approved text"]
    Draft -->|Listen| Listen["Play original PCM on Cody"]
    Review -->|Listen| Listen
    Listen -->|Stop or finishes| Same["Return to the same draft or transcript"]
    Draft -->|Discard| Home
    Review -->|Discard| Home
    SendAudio --> Turn["One gpt-realtime-2.1-mini turn over WSS"]
    SendText --> Turn
    Turn -->|PCM through the local mixer| Answer["Spoken answer and text"]
    Turn -->|Muted or quiet hours| AnswerText["Read the answer on Cody"]
    Turn -->|Cancel / Stop| Home
```

Cody uses the key approved through **Web setup** and opens the provider session over Wi-Fi. The AFE delivers 16 kHz mono PCM to a PSRAM buffer owned by Cody. The client converts audio between the device and provider rates and uses the existing speaker mixer. During a provider reply, the displayed speaking state follows the mixer. **Stop** silences the reply and retires the session. Voice capture and the reply take turns in 1D. The Sofì voice handoff and simultaneous speech belong to **1E**. Firmware build, simulator, network response and physical checks remain pending. [Recorded voice controller](../../cody-device/components/CODY_companion/src/runtime/CODY_recorded_voice.cpp) · [Acceptance checklist](../../TODO.md#standalone-1d-on-the-175c)

## Muse as the voice interface

The conversation takes place on Muse's face. Use the same character throughout setup, push-to-talk, Live and recovery. On the 466 × 466 panel, start the standalone scene with the native 64 × 64 artwork centered at integer 7× scale, a 448 × 448 viewport from (9,9). This occupies 96% of the panel diameter. The visible character silhouette is smaller than the viewport. Reserve the outer negative space for symbols and particles. Check ears, face, raised hands, symbol and Stop hit target against the actual circle at all four rotations. If a meaningful feature clips, move the symbol within the safe chord or evaluate 6× framing for that pose. The existing Home uses 5× (320 × 320). Keep the single native sprite and both retained palettes. A large second framebuffer would compete with the audio path. [Character artwork reference](muse-reference.png) · [Home sizing](../../cody-device/components/CODY_companion/src/runtime/CODY_device_ui.cpp) · [Native style controls](../../cody-device/components/CODY_companion/include/CODY_muse_style.hpp)

**First use and personal appearance.** After naming the pet or accepting Cody, show Classic Muse with an optional Customize action. The owner can skip it and return through Settings. Personalization changes the palette of the same character. Expose one adjustment surface and a monochrome choice. [Existing Muse palettes](../../cody-device/components/CODY_companion/include/CODY_muse_themes.hpp)

1. Show a large Muse on a dark background. Use the outside edge as the hue wheel so the owner can see the face while dragging. A separate short saturation control can take the chosen tint from subdued to vivid. Offer Classic and Black & white as single-tap choices. Start Classic at its authored colors. Back cancels a pending edit and Done applies it. Expose the same controls after setup.
2. Give a brief, repeatable local preview of Listening and Speaking while editing. The preview uses synthetic presentation state, stays visibly inside customization and starts neither a recording nor a network session. The first real push-to-talk occurs after connection setup. A single hint teaches “Hold to talk. Release to send.” Remove the hint after the owner completes a turn.
3. Persist hue, saturation and the explicit monochrome choice with local preferences. Compute palette changes when a selection or voice state changes. Preserve brightness separation among fur, outline, eyes, mouth and background after RGB565 conversion. In color mode the particle accents for voice states keep their meanings. Black & white renders the whole Muse scene, symbols and particles included, in graded luminance. Restore the owner's chosen hue when leaving monochrome. [Current palette application](../../cody-device/components/CODY_companion/src/rendering/CODY_muse_frame.cpp)

**A frame-by-frame example.** In “Sofì, translate this”, the eyes open first. Blue points draw attention toward the face as the microphone captures the phrase. The mouth closes during the short wait. Three dots above one shoulder hold the owner's attention if the wait persists. When the first audible syllable reaches the speaker, the mouth opens and green points trace a wider orbit. As soon as the owner interrupts, the mouth closes, the green orbit subsides and the blue listening pose returns. A successful exchange needs no status sentence.

| Real state | Face and manga symbol | Particle direction, color and quantity | Sound and text |
|---|---|---|---|
| Rest or deliberate pet | Quiet breathing and blink. Heart may appear once after a pet. | 0 in standby, 0–2 dim neutral points while awake. | Quiet idle. A deliberate pet may play the existing Heart cue. |
| Wake, held button or active capture | Wide attentive eyes, mouth closed. Brief Exclamation at accepted wake, then clear the symbol. | Listening blue `#5CB8FF`. Target 4 slow sparks in a narrow ellipse. Increase to 6 with sustained near-end speech, smoothing gains between frames. | One short acknowledgement if allowed and the owner is not already speaking. Preserve the first word. |
| Waiting for the answer | Thoughtful mouth and Thinking dots, after a short delay to avoid flicker. | 3 softer violet points tracing a slow ellipse. Start with the existing thinking accent `#E07BFF`. | One quiet matching Thinking cue on first visible appearance if speech and quiet policy allow it. No looping wait sound. |
| Speaking or reading | Talking mouth follows a smoothed envelope of actually played speech. Eyes remain attentive during Live. | Speaking green `#6FF0BF`. Start at 4 points, rise to 6–8 for voiced phrases. Widen the ellipse gently and let it settle in pauses. | The answer is the dominant audio. No start jingle over the first syllable. |
| User speaks over Muse | Stop the mouth at local speaker cut, turn the gaze toward the owner and return to Listening. | Let old green sparks retire immediately. Resume the narrow blue pattern once near-end capture is active. | No reprimand or failure cue. The correction is an ordinary part of a conversation. |
| Explicit discard or stop | An immediate, brief still pose signals that the action took effect. | For user-discard only, try 3 red `#FF5C5C` sparks fading once in about 180 ms, then 0. A normal End settles quietly. | One soft stop tick if admitted. No text needed for an intentional discard. |
| Needs help or cannot continue | Sweat for a recoverable problem, Question if a choice is required. Give the face and symbol a steady red accent on failure. | 0 on the stable error frame. The static pose remains legible in monochrome. | One eligible matching cue. Show one actionable line such as “Wi-Fi unavailable” with Retry. |
| Settled sleep | Closed eyes. The Sleep symbol may appear briefly on an intentional farewell. | Fade to 0 before panel-off. | Existing Sleep cue follows Sounds and quiet hours. Panel-off requires no continuing animation. |

These counts are proposed **visible totals** for evaluation. Back and front are two passes through one orbit. The renderer accepts a configured particle count from 0 to 16 and scales it by pose, so calibrate the configured values against the observed totals. It supports a single particle tint at a time with front/back brightness variation and one manga slot per frame. The eight authored symbols are Question, Exclamation, Idea, Thinking, Heart, Sweat, Tension and Sleep. Reserve upper-side space for one symbol, clear of the eyes, and use the existing gesture repertoire for the rest. One symbol and one eligible cue per state transition. A cue suppressed during speech or quiet hours expires rather than playing later. Keep the existing semantic colors and the short mascot samples when splitting the shared asset bank. Audition intentionally short edits when the matching legacy clip would mask speech. [Renderer and particle passes](../../cody-device/components/CODY_companion/third_party/muse/muse_pixel.c) · [Symbol and sound inventory](audio-inventory.md)

**Controls, visibility and physical acceptance.** Tap Muse to reveal the small action layer. Hold Muse to record a quick question and release to send it, with a visible slide-away cancel before release. “Record & review” is a separate deliberate choice whose draft waits for Send. On an active call keep End readily accessible. Keep a small distinguishable microphone/transmission indicator visible whenever audio is going online, including during assistant speech in full duplex. A local-only draft uses a different shape. A review, a caption requested by the owner or an error may use text space. Routine voice states leave the center free. Preserve gesture hit targets and offer text status on demand for people who prefer it.

For visual acceptance show wake, capture, wait, speak, interruption and failure first in color, then in black and white with audio muted. Ask the owner to identify each state without a caption. Verify that small particles survive the real AMOLED at low brightness, faces and symbols survive rotation, animation stays smooth with full duplex active and a redraw never plays a second cue. Compare Talk with particles at 0 and 8 while measuring rendering time, audio underruns and battery use. In reduced motion, keep a static symbolic/pose change and still allow Stop. The stage size, palette defaults, counts and timings are proposals for this physical review.

## Firmware composition

Add a separate standalone build selection for the 1.75C. Establish the new composition at build time so omitted modules consume neither image space nor runtime workers. Leave the companion profile available for future development. The current `CODY_companion` component combines mascot rendering, Codex views and domain dependencies. Split their source selection and generated assets before attributing savings. [Component build](../../cody-device/components/CODY_companion/CMakeLists.txt) · [Feature catalog](../../cody-device/config/sdkconfig/v1/catalog.json)

| Area | Decision for standalone | Boundary or required change |
|---|---|---|
| Muse, CODY2D, native frame owner, touch, gesture and orientation | Keep | Reuse existing Idle, Listening, Thinking, Speaking and Error poses. Replace Codex event-to-expression bindings with local voice state. Preserve Muse artwork, themes, chosen effects and their licenses. |
| Board support, Wi-Fi station, clock, PMU, IMU, power keys | Keep | Read battery, connectivity and sensor observations through `DeviceSnapshotService`. Use sensing locally. The system power owner coordinates radio/audio release and wake. |
| ES7210 microphones, ES8311 output, AFE, WakeNet, echo cancellation, output mixer | Keep | One owner per hardware path. Feed the echo canceller the final mixed speaker signal, including cues. Give remote speech one mixer voice. Suppress self-triggering while preserving genuine double talk. |
| Voice capture, playback, idle policy and onboarding | Adapt | Replace PC admission, COUNTDOWN/READY, UDP delivery, remote acknowledgement and offline-PC timers with bounded local capture, direct transport, playback progress and session lifetime. Complete boot at usable local Home even offline. |
| Local storage, settings and diagnostics | Keep selectively | NVS for settings and protected credential provisioning, LittleFS for bounded local text history. Retain real memory, audio and power diagnostics. The 1.75C has no microSD. |
| PC integration and activity projection | Omit | CCP discovery, pairing, heartbeat, chat following, event sync, approval/question panels, bookmarks, project dashboards and their dedicated sounds. Omit the desktop plugin, MCP transport and proprietary relay from the runtime path. |
| Statistics and future Codex work | Defer Codex to phase two | Show real battery and connectivity locally. API-reported seconds can belong to the current call. Keep account activity, five-hour and weekly quotas, credits and balance in the phase-two feasibility and delivery milestones. |
| Local speech engine and voice data | Keep and evaluate | Retain native eSpeak and the shared playback owner for offline greetings, saved text and short phrases. Validate Italian from internal storage and benchmark a larger voice separately. Use natural cloud speech for Live. |
| New work | Add | Standalone voice lifecycle, care and feeling transitions, direct TLS clients, pet-name and protected credential provisioning, a paired LAN setup flow, local text turns and bounded audio buffering. Reuse the current desktop provider as a protocol reference. |

[Character renderer](../../cody-device/components/CODY_companion/src/rendering/CODY_muse_frame.cpp) · [Audio ownership](../../cody-device/components/LUNASHELL_platform/src/audio/README.md) · [Current boot and runtime](runtime.md) · [Board inventory](../bsp/boards/purchased-amoled-comparison.md) · [Device observations](../bsp/core/device-snapshot.md)

## Architecture and data ownership

```mermaid
flowchart TB
    subgraph D["Cody 1.75C"]
        MIC["Microphones and AFE<br/>WakeNet, speech and echo cancellation"]
        LIFE["Voice session owner<br/>mode, capture marks and generation"]
        MIX["Output mixer and codec<br/>queue, gain and played samples"]
        UI["Muse and touch<br/>expression and user actions"]
        DEV["Platform owners<br/>power, Wi-Fi and snapshot"]
        PET["Pet model<br/>needs, feelings and day/night"]
        TTS["Local TTS<br/>installed language resources"]
        STORE["Local storage<br/>settings, protected key and text history"]
        NET["Direct API client<br/>TLS, bounded frames and provider events"]
        MIC -->|"wake mark and enhanced mono PCM"| LIFE
        LIFE -->|"speaker samples for this generation"| MIX
        MIX -->|"final speaker reference"| MIC
        MIX -->|"playback position and drain"| LIFE
        LIFE -->|"listening, waiting, speaking or fault"| UI
        UI -->|"talk, send, stop or read"| LIFE
        DEV -->|"fresh movement, battery and clock"| PET
        PET -->|"local expression and care response"| UI
        LIFE -->|"voice owns foreground or releases it"| PET
        LIFE -->|"offline phrase or Read"| TTS
        TTS -->|"local speech PCM"| MIX
        DEV -->|"fresh power and network observations"| LIFE
        LIFE -->|"turn text and final status"| STORE
        LIFE <-->|"audio, text and session events"| NET
        STORE -->|"credential access for authenticated connection"| NET
    end
    NET <-->|"WSS · Live or Realtime"| API["OpenAI voice APIs"]
    NET <-->|"HTTPS · recording and transcript"| STT["OpenAI file transcription"]
```

The audio task moves samples and preserves sample positions. Wi-Fi association, TLS, JSON/base64 handling and filesystem writes run outside the audio callback. Maintain one active foreground voice operation and a generation identifier. Capture and playback are independent within Live. End, standby, a new call or a failed connection retires its generation. A late packet from a retired generation can never speak through Muse. The renderer observes lifecycle events and the mixer's played position. A redraw cannot open the microphone, trigger a request or replay a cue.

## One sentence from wake to reply

```mermaid
sequenceDiagram
    actor U as Owner
    participant A as Local AFE
    participant C as Session owner and Muse
    participant O as OpenAI Live
    participant M as Mixer and speaker
    U->>A: Sofì, traducimi in inglese...
    A->>C: Accepted wake sequence and sample mark
    par Local response
        C->>C: Wake display, show Listening, retain phrase onset
        A->>C: Buffer subsequent microphone frames
    and Connection
        C->>O: Wi-Fi, verified TLS, WebSocket and session.start
        O-->>C: session.started
    end
    C->>O: Send buffered speech in order, then live samples
    O-->>C: Output audio deltas
    C->>M: PCM tagged with call generation
    M-->>C: First audible samples, then playback progress
    C->>C: Move Muse's mouth to played speech
    U->>A: Anzi, tra quindici
    A->>C: Near-end speech while output is playing
    C->>M: Duck or clear queued speech on confirmed interruption
    C->>O: Continue the owner's correction
    O-->>C: Updated spoken answer
    U->>C: End
    C->>O: session.close
    O-->>C: session.closed and final usage if received
    C->>C: Release audio and radio, return to Home
```

1. **Idle.** In hands-free mode WakeNet and the microphones run locally in software standby. The display may be dark, and no audio is sent to OpenAI. WakeNet currently recognizes the trained **Sophia** model. The UI's “Sofia” setting is independent of the spoken phonetics. Validate the Italian two-syllable **Sofì** separately. If it misses the target, retain touch activation and the trained pronunciation for evaluation, then assess a dedicated wake model before promising the short form. A manual-only option can stop the local recognizer. The board's wake wiring governs deeper sleep choices. Keep the supported PWR wake path available. [Wake model and standby](../bsp/services/wake-on-word.md)
2. **Capture the first syllable.** The current AFE explicitly discards the detected block, and the current voice owner drops samples during preparation/countdown. Replace this behavior in the standalone path. Retain a short volatile overlap at the wake boundary and begin the post-wake spool immediately. Limit the overlap to the tail needed to preserve the first command syllable. Measure the boundary with contiguous speech in Italian. Deduplicate the power and voice events by wake sequence. [Wake detection](../../cody-device/components/LUNASHELL_platform/src/audio/LUNASHELL_voice_afe.cpp) · [Current capture](../../cody-device/components/LUNASHELL_platform/src/audio/LUNASHELL_voice_input.cpp)
3. **Connect in parallel.** Associate with the saved access point, establish a usable clock for certificate validation, verify the TLS peer and open the authenticated socket. Continue capturing in PSRAM while this proceeds. Wait for the provider's session-ready event before sending audio. Feed backlog in sample order at a rate validated for the endpoint. Measure the delay carried into the live stream. If the connection took too long for natural conversation, offer to send the intact phrase as a recorded question. On timeout or overflow, preserve the local draft where possible and explain what the owner can retry. Never remove the beginning and present the rest as a complete request.
4. **Play the answer.** Decode complete PCM samples into a bounded queue. Change Muse from Listening to Thinking after a finished request while waiting for output. During full duplex its microphone can still be live. Enter Speaking on locally played, audible samples and return on playback drain. Quiet hours or a muted speaker should lead to readable text when available and visible muted status. A socket event alone cannot establish that the owner heard an answer.
5. **Interrupt and finish.** Use near-end voice after echo cancellation, with touch Stop as a deterministic control. Suppress queued old speech immediately on confirmed interruption and keep the first syllable of the correction. Track the actually played sample cursor before clearing the queue. GPT-Live handles overlapping speech. Normal corrections stay in the same session. If stale output cannot be reliably separated on the primary socket, end that generation, reconnect with local context and replay only the intentionally captured correction. An explicit End always wins over reconnect. On a normal close, retain final usage and release the audio lease. [Current reply playback](../../cody-device/components/LUNASHELL_platform/src/audio/LUNASHELL_voice_reply.cpp) · [Live session lifecycle](https://developers.openai.com/api/docs/guides/live-conversations)

### Milestone 1E · Live on Cody

The Home offers **Live** alongside **Record & review**. A fresh acoustic wake event can open Live from the confirmed Home or globe when Sofia is enabled. That path keeps a 320 ms overlap in volatile memory to cover the display handoff. The detector still uses the existing Sophia model. The first syllable and the requested Italian pronunciation need physical acceptance.

```mermaid
sequenceDiagram
    actor Owner
    participant Muse
    participant Cody as Cody microphone and mixer
    participant API as GPT-Live
    Owner->>Muse: Tap Live or say the enabled wake word
    Muse->>Cody: Start one foreground call
    Cody->>Cody: Retain microphone PCM while Wi-Fi and TLS start
    Cody->>API: session.start
    API-->>Cody: session.started
    loop While the call is open
        Cody->>API: PCM from the microphone
        API-->>Cody: PCM for the speaker
        Cody-->>Muse: Actual playout state
    end
    Owner->>Muse: End
    Muse->>Cody: Stop capture and discard queued playback
    Cody->>API: session.close
```

Input and output use a single WebSocket at 16 kHz and independent bounded PCM queues. Cody sends audio after the server accepts the session. When a connection fails before the first audio handoff, an intact local recording is offered as a draft. Once audio has been handed to the transport, recovery requires a new deliberate call. **End**, standby and leaving for Preferences retire the foreground capture and speaker. The call also ends after twenty seconds of inactivity or five minutes total.

When the owner speaks over Cody, three frames of about 20 ms of consecutive AFE speech trigger an interruption after the microphone has rearmed from quiet. **Interrupt** offers a touch control while Cody is speaking. Both paths discard the queued speaker audio immediately, preserve the beginning of the correction and open a replacement Live connection. The microphone keeps capturing during the handoff. The screen shows **Keep speaking**. **End** still leaves the call and takes precedence over a replacement.

The primary WebSocket does not attach playback timestamps or turn completion events to its PCM. The replacement keeps late audio from the retired socket out of the speaker. Cody delays at most a 200 ms tail of microphone audio during playout and sends the retained correction only through the replacement. It can seed the new connection with the latest bounded caller transcript associated with an earlier reply. It does not seed assistant speech. That context is forgotten when the call closes. Total call duration still includes time before interruption. Echo, false triggers and the tail already in the physical codec need board measurement. [Live WebSocket reference](https://developers.openai.com/api/reference/resources/live/primary-websocket)

```mermaid
sequenceDiagram
    participant AFE as Echo-cancelled microphone
    participant Cody as Cody
    participant Speaker
    participant Old as Original Live connection
    participant New as Replacement Live connection
    AFE->>Cody: Consecutive speech during audible output
    Cody->>Speaker: Discard queued PCM
    Cody-xOld: Retire old connection
    AFE->>Cody: Keep capturing the correction
    Cody->>New: Start with bounded caller context
    New-->>Cody: Session ready
    Cody->>New: Send retained correction, then current microphone PCM
    New-->>Cody: New answer
    Cody->>Speaker: Play new answer
```

## Direct API contracts

| Mode | Device request | Completion and constraints |
|---|---|---|
| Live phone | Bearer-authenticated WSS to `wss://api.openai.com/v1/live/sessions` without query parameters. First event `session.start`, model `gpt-live-1.1`, signed little-endian mono PCM16 at 16 kHz, `store:false`. Use the shared Cody personality brief, saved pet name, language and translation behavior. | After `session.started`, send `session.input_audio.append` as base64 raw PCM. Receive `session.output_audio.delta`. Live supplies no output-audio-done marker or playout timestamp. Use the local mixer for playout and a bounded close timeout. Settle elapsed use from the latest cumulative `usage.seconds`. |
| Record and send | Keep the recording local until explicit **Send** or release on Muse from a quick recording. Open `/v1/realtime?model=gpt-realtime-2.1-mini`, use manual turn detection, convert PCM from 16 to 24 kHz, append, commit the buffer and request a response. | Receive audio deltas, convert from 24 to 16 kHz and drain the codec. **Stop** discards local playout and retires the single-turn connection. |
| Dictate and review | Explicit Transcribe sends a WAV over HTTPS to `POST /v1/audio/transcriptions` with `gpt-transcribe`. Keep the draft editable. Send creates the user text item and requests an audio answer via Realtime mini. | Cancellation before Transcribe clears local audio. After Transcribe, cancellation discards the local draft and prevents submission as a chat message. The recording has already been sent for transcription. |
| Read a message | Route supported installed languages to the on-device synthesizer. If the owner chooses an online voice, send the selected UTF-8 text as quoted data to Realtime mini with an instruction to read it. Keep microphone upload closed. | Stop works immediately on either path. Evaluate both voices on names, accents, numbers and units, and disclose when text must go online. |

The Python plugin already has examples of the Live and Mini event dialects. Port their wire contracts and rate conversion separately from the CCP transport, session targeting and PC-only authentication environment. Pin initial model IDs and validate the selected schema and account access before release. Standard public WebSocket authentication can be implemented by a personal device acting as the trusted client. OpenAI documents long-lived keys for trusted server environments. Anyone who obtains this device's key could incur charges to the owner's project. [Live WebSocket reference](https://developers.openai.com/api/reference/resources/live/primary-websocket) · [Realtime conversations](https://developers.openai.com/api/docs/guides/realtime-conversations) · [File transcription](https://developers.openai.com/api/docs/guides/speech-to-text) · [Speech generation](https://developers.openai.com/api/docs/guides/text-to-speech) · [Key handling](https://help.openai.com/en/articles/5112595-best-practices-for-api-key-safety)

## First boot, pairing and local speech

The first minute starts offline. Muse opens one eye, stretches and invites a touch. Offer a name field with **Cody** prefilled, a small color or monochrome preview, and one practice caress. A second step asks whether to connect now or play offline. The owner can return from Settings. Reuse the native keyboard's paging, uppercase, numbers, punctuation, scrolling and cancel behavior. Give the **pet name** its own setting, separate from the existing owner-name field. Validate against the text and speech capabilities actually shipped. Confirm a change only after saving it, carry the nickname into greetings and the selected chat voice, and allow renaming later. The acoustic wake word stays **Sofì**, including for a pet named Luna. The rendering's default greeting becomes “Ciao, sono Luna. Come posso aiutarti?” for that example.

| Setup route | What already exists | Standalone work and boundary |
|---|---|---|
| **On Cody, from a fresh device** | Touch Wi-Fi scan, SSID selection, keyboard password entry, join and Back. No phone required. | Keep this the simplest complete route. The current visible 64-byte editor suits short names. Use the on-device keyboard for the Wi-Fi password. After Wi-Fi setup, the owner can paste the project key in a phone or computer browser on the same network. |
| **Bluetooth LE, phone nearby** | User-started Espressif Wi-Fi provisioning, QR and a new proof of possession for each Security 1 attempt. A device with no saved network can use this route. | Use this route for Wi-Fi provisioning. Close it after success, cancel or expiry. Once Cody joins the network, open Web setup from Preferences to configure a personal OpenAI key. |
| **Pair over an existing Wi-Fi network** | Station mode, current IP/status and the existing read-only device API. Phone and Cody can already be on the same LAN or hotspot. | Open the password-protected local HTTP setup portal from the display. Profiles that already include the separate read-only diagnostics service retain it. If a guest network or hotspot isolates clients, use a Wi-Fi network where the browser can reach Cody. |
| **Neither device has a shared network** | The keyboard can join a network and BLE can bootstrap one. | For phase one, present those routes immediately. A temporary SoftAP would be a separate capability with its own authenticated setup, radio transition and timeout. It can be evaluated later if owner trials show a real gap. |

Pairing is a local setup convenience. Removing the phone after onboarding leaves every normal hardware, pet and direct voice operation available. Keep setup behind one visible action and keep Care, Talk and Appearance on the character-led experience. A power interruption returns to the first unfinished step, preserving already confirmed identity and settings. Report Wi-Fi ready, credential accepted for local storage and a successful provider response as three separate outcomes. [Wi-Fi setup](navigation.md) · [BLE provisioning](../bsp/services/connectivity-pairing.md) · [Read-only device API](../bsp/services/http-device-api.md) · [Touch keyboard](../../cody-device/components/CODY_companion/include/CODY_text_entry.hpp)

**Local TTS remains in phase one.** Use it for offline greetings, short device phrases and reading saved text when its language is available. Both local and OpenAI speech feed the existing mixer. Start the mouth on played audio, honor quiet hours and let user-directed speech preempt an ordinary pet effect. When reading of a selected language requires online speech, identify that choice and allow cancellation. The direct Live model still supplies the natural full-duplex conversation.

The current flash eSpeak package carries 827,224 bytes of principal English data. The checked-in Italian dictionary and language definition would add 154,524 bytes of raw data if the common phoneme tables are reused. This is a resource estimate for a future internal-storage build. The current flash loader and language selection support English. [Speech data inventory](../../cody-device/assets/tts/espeak-ng/manifest.json) The SD selection contains 3,111,550 bytes for four languages including Italian. The 1.75C has no microSD. Prototype an Italian resource package and loader for internal data storage, with integrity checking and bounded reads. Start with a saved nickname, an Italian greeting and a sentence containing accented names and numbers. Record pronunciation and time to first audible syllable. For any larger local voice, compare intelligibility, executable and data sizes, peak free contiguous internal RAM/PSRAM, audio underruns, energy and simultaneous echo cancellation. Keep the supported smaller voice until a larger candidate performs acceptably. Flash recovered by removing Codex work is only part of this budget. The two OTA application slots and upper data partition have separate roles. [Local speech implementation](../bsp/services/text-to-speech.md) · [1.75C partition layout](../../cody-device/config/partitions/amoled-1.75c-wake-word.csv)


### Milestone 1C.1 · Local Web setup

The standalone firmware contains the Web setup route and its local HTTP page. It can be opened any time after **Skip pairing**. The setup browser needs to reach Cody on the same Wi-Fi. A phone camera suffices, and the address can also be typed into a browser. Neither a PC nor an external server is required. Opening the alpha portal requires access to Cody on the local network. [Acceptance checklist](../../TODO.md#standalone-1c1-on-the-175c)

| Where | What the owner sees and does |
|---|---|
| **Home → BOOT → Preferences → Web setup** | Cody opens a five-minute session on its Wi-Fi station address. Without a usable address it offers **Set up Wi-Fi**, **Retry** or **Done**. The owner can keep using Muse offline. |
| **Cody · QR and Details** | Scan the 268 × 268 QR with a phone. Tap the QR or **Details** for the complete HTTP address, a separate IP line, the session password and remaining time. The code encodes only the address. **QR code** returns to the same QR. **Cancel** closes the route. |
| **Browser · Sign in** | A Muse sign-in page asks for the password on Cody. After sign-in, the browser receives a short-lived session cookie. Viewing preferences and submitting changes require that session. |
| **Browser · Il tuo Cody** | The Italian page shows Muse and two sections. **Dispositivo** offers brightness from 10% to 100%, volume from 0% to 100%, Sounds and Screensaver. The screensaver settings include an optional clock and a delay from 5 to 300 seconds. **Applica** submits each preference separately. **OpenAI** accepts a project key in a masked field and sends it to Cody for local confirmation. |
| **Cody · Device approval** | When a key arrives, choose **Approve** to use it or **Reject** to discard the candidate. Rejection preserves a previously accepted key. The result identifies whether the accepted key survives restart. **Done** returns to Preferences. |

The page serves its portrait, styles and scripts from Cody. Enter the displayed password once per browser session with or without JavaScript. The script updates controls and feedback in place. With JavaScript disabled, standard HTML forms use the same authenticated session. Three footer links lead to the owner's website, the project and the manifesto. [Umberto Giacobbi](https://umbertogiacobbi.biz) · [ESP32 Luna Shell on GitHub](https://github.com/umbertotechnopreneur/esp32-luna-shell) · [VibeWare Manifesto](https://umbertogiacobbi.biz/vibeware/manifesto)

```mermaid
flowchart TD
    Home["Muse Home, including offline"] -->|BOOT then Preferences| Web["Web setup on Cody"]
    Web -->|Wi-Fi unavailable| Join["Set up Wi-Fi or return to Muse"]
    Web -->|Station IPv4 available| QR["Cody shows HTTP address QR"]
    QR -->|Tap QR or Details| Details["URL and password"]
    QR -->|Scan from phone| Browser["Browser on the same Wi-Fi"]
    Details -->|Type URL| Browser
    Browser -->|Enter displayed password| Auth["Cody issues a short-lived cookie"]
    Auth -->|Submit one setting| Pref["Cody applies that preference"]
    Auth -->|Submit project key| Review["Confirm on Cody"]
    Review -->|Approve| Storage["AES-GCM ciphertext in NVS"]
    Review -->|Reject| Discard["Discard candidate"]
    Storage -->|Done| Menu["Preferences"]
    Discard -->|Done| Menu
    QR -->|Cancel| Menu
```

Cody issues a fresh password for each session. Five failed password attempts, session expiry or a Wi-Fi reconnection invalidate the pending session. The alpha firmware commits the approved key to NVS as AES-GCM ciphertext for subsequent boots. The portal takes no action on the OpenAI account. Milestone **1D** introduces the first recorded exchange and its provider response. [Local portal](../../cody-device/components/CODY_companion/src/runtime/CODY_openai_setup_portal.cpp) · [Credential storage](../../cody-device/components/CODY_companion/src/runtime/CODY_openai_credential.cpp) · [Local web page](../../cody-device/components/CODY_companion/web/index.html)

### Credential storage on the 1.75C

Open **Preferences → Web setup** on Cody. Scan the QR from a phone on the same Wi-Fi, enter the session password in the local HTTP page and submit the project key. Approve the save on Cody. Live and Record & review read the same saved key after reboot. The phone is needed for setup and later key changes.

For the lab alpha, the OpenAI credential is stored as AES-256-GCM ciphertext in NVS. Cody generates a wrapping key and stores it locally alongside the encrypted credential in a separate NVS record. A full flash read can recover both records. The alpha profile leaves hardware flash encryption disabled. The temporary setup page uses HTTP, so data sent from the phone is unencrypted in transit over the local network. Connections from Cody to OpenAI use HTTPS.

**Preferences → Replay setup** restarts Cody and replays the first-run sequence with the saved name and color available. It updates only the setup step and intro cues. The network settings and saved OpenAI credential stay in place.

The original globe screensaver is available on offline Home. Enable **Screensaver** in Preferences or on the web page. The globe appears once the chosen inactivity delay elapses while Home is eligible. The date and time can be hidden. The initial settings show date and time after 15 seconds. Touch or shake returns to Muse. The setup screen keeps its own controls until the owner leaves or the session expires. The historical HTTP diagnostics service remains available in repository profiles that include it. The standalone profile enables the temporary HTTP setup route and leaves the historical diagnostics listener disabled. [Globe renderer](../../cody-device/components/CODY_companion/src/scenes/CODY_screensaver.cpp) · [Historical HTTP service](../bsp/services/http-device-api.md)

The Platform lets the signed-in owner create a project key. A personal device storing that key can make billable requests if someone obtains it. OpenAI recommends keeping long-lived keys on a backend for distributed client applications. A Realtime client secret has a limited lifetime and its issuer must already have an authorized credential. Sign in with ChatGPT offers eligible Responses requests for participating apps. Its documented scope does not establish access to the voice endpoints used here. [Project keys](https://developers.openai.com/api/docs/guides/api-keys) · [Key safety](https://help.openai.com/en/articles/5112595-best-practices-for-api-key-safety) · [Realtime client secrets](https://developers.openai.com/api/reference/resources/realtime/subresources/client_secrets/methods/create) · [Sign in with ChatGPT](https://developers.openai.com/siwc/quickstart)

## Setup, history and privacy

1. The naming and appearance steps work offline. Continue through direct keyboard entry, BLE Wi-Fi provisioning or an authenticated setup session on a shared LAN as described above. Keep a way back to Muse and to unfinished setup. For secrets use masked entry, replace/forget and a separately validated length. [On-device setup](navigation.md) · [Touch keyboard](../../cody-device/components/CODY_companion/include/CODY_text_entry.hpp)
2. OpenAI account, project and API billing must already be available to the owner. Use a dedicated revocable project key with the permissions needed for the selected operations. The checked Debug image has flash/NVS encryption disabled. The setup source therefore keeps the approved key in RAM on that build. Acceptance on an encrypted target must cover protected storage, key replacement, erasure and power-cycle behavior. Keep secrets out of URLs, logs, crash exports, screenshots and committed firmware. Server certificate or clock failure blocks transmission and surfaces a clear recovery action. [OpenAI credential guidance](https://help.openai.com/en/articles/5112595-best-practices-for-api-key-safety)
3. Give each local conversation and turn a stable ID. Store UTF-8 user and assistant text in LittleFS, with ordering, source mode and completion status. Commit a reviewed user message exactly as sent. For Live, collect role-tagged transcript fragments and preserve interruption or missing-text status. Mark an interrupted answer explicitly. Approximate transcript times cannot identify the exact last word heard. Track playback separately. Store bounded recent turns, support resume and delete, and write atomically so a reboot recovers either the previous record or the committed update. Use an explicit storage limit and eviction policy visible to the owner.
4. Give a fresh voice session a bounded selection of recent completed text turns from the chosen conversation. It can continue after a power cycle with the intended context. A local New conversation clears that context. Live `store:false` is a provider session-storage choice, not a promise of zero provider retention. No automatic entry is created in personal ChatGPT history. Keep raw recordings in volatile memory by default and release on completion or discard. Reuse the last draft only when the owner explicitly retries a failed request. For Italian review, extend the standalone transcript view and editor for UTF-8 accents, apostrophes and wrapping. Keep ordinary firmware labels within the current ASCII contract. [Live history and transcripts](https://developers.openai.com/api/docs/guides/live-conversations) · [Provider data controls](https://developers.openai.com/api/docs/guides/your-data) · [Current text renderer](../../cody-device/components/CODY2D/src/CODY2D_text.cpp)

## Resource budget and power

The original checkout's local 1.75C wake-word Debug build (image and linker map inspected on 5 December 2026) is the historical baseline. Its image was 7,015,280 bytes. Either OTA app slot in the wake-word layout holds 7,798,784 bytes, leaving 783,504 bytes (765.1 KiB) in that image. The board has 32 MB flash and 8 MB PSRAM. Upper flash includes 16 MiB for file data. It does not expand the executable slot. The linker map attributes about 46.8 KiB of flash to three Codex views, 85 KiB to ten removable cues and 68.4 KiB to the Codex link's code/constants. That last component also occupies about 16.5 KiB of static internal RAM and 22 KiB of static PSRAM. The roughly 200 KiB of candidate flash savings excludes 626,930 bytes of Muse samples in a shared asset object. These are attributable sizes in the existing build. The new TLS client, JSON framing, resampling, text and handoff code consume part of that budget. [1.75C partition layout](../../cody-device/config/partitions/amoled-1.75c-wake-word.csv)

| PCM budget at 16 kHz mono, 16-bit | Product decision |
|---|---|
| 20 ms = 640 bytes. A 250 ms overlap = 8,000 bytes. | Use bounded frames and start with a short volatile wake overlap as a tuning experiment. Discard old background locally. |
| 1 s = 32,000 bytes. The existing 10 s ring = 320,000 bytes. | Reuse the ring concept for cold-connect backlog. Admit only real samples. At its limit surface a recoverable failure. Allow explicit retry with the intact portion identified. |
| 60 s of recorded audio = 1,920,000 bytes before headers. | Preserve up to 60 s only if a memory reservation succeeds. Record mode needs a full local draft before Send. It can reuse the capture memory allocated for a foreground operation. Show the actual supported duration and stop at the known bound. |
| Network, playback and display budgets | Allocate large bounded payloads in PSRAM. Reserve suitable internal/DMA memory for the codec and driver. Stream base64/JSON and WAV uploads in chunks. Size maximum incoming events and handle fragmentation. Measure largest free block as well as total free memory at TLS, during double talk and on close. |

Keep separate policies for hands-free standby, an active voice operation and manual wake. With “Sofì” enabled the local recognizer and audio front end stay powered. The network session is closed. On a call, wake listeners, AFE, radio and playback have explicit ownership. Propose ending an unattended Live session after 20 seconds of mutual silence once output has drained. Tune this against natural pauses. Release the radio when other local functions permit it. PWR/Stop ends foreground audio deterministically. A user option can turn off hands-free activation, with touch for voice use. Measure energy per interaction and idle current on the specific cell at fixed volume, display brightness and Wi-Fi conditions. Current firmware already supports software standby and radio teardown. An autonomy gain in hours remains a measurement. [Power management](../bsp/services/power-management.md) · [Wake-word behavior](../bsp/services/wake-on-word.md)

## Failure and recovery

| Condition | Owner-visible result and firmware action |
|---|---|
| No Wi-Fi, captive portal, DNS, clock or TLS failure | Muse remains available locally. Show the specific connection problem and Wi-Fi or clock setup as appropriate. Offer retry for an intact RAM draft. Make fresh capture explicit after a failed Live handoff. |
| Invalid/revoked credential, disallowed model, quota or rate limit | Distinguish authentication, model access and quota. Allow key replacement or a later retry, honor provider backoff and avoid a background retry loop. |
| Network fails after sending audio | Mark delivery uncertain when the provider's outcome is unknown. Do not transparently resend a question or replay its answer. The owner can retry. Preserve completed local turns. |
| Microphone overrun, output underrun, insufficient contiguous memory | Publish the fault and finish the affected operation safely. Use bounded queues. Stop intelligibly when a complete draft cannot be preserved. Release resources for a fresh operation. |
| User interrupts, goes into standby or starts another action | First silence local playback, snapshot played progress and retire obsolete work. Never allow a late frame to speak after End. Any pending partial turn keeps its truthful status. |
| Muted voice, silence or uncertain recognition | Maintain visible microphone/playback status. Let a touch start listening immediately. If the assistant heard an unclear request, ask for repetition in the active language. |

## Measuring phase one on the device

Use the milestone table at the beginning for development order. At 1B, exercise low battery, charging, full, absent battery and stale samples as well as affection, motion, night and a care interruption. At 1C, start with no saved Wi-Fi, complete or cancel each supported setup route and power-cycle the named pet. At 1C.1, exercise physical approval from a phone, HTML-only browser setup, setup expiry and the return from the offline globe to Muse. At 1D, confirm that Transcribe and Send have distinct effects. At 1E, compare cold and warm Wi-Fi and talk over the speaker at three volumes. At 1F, repeat 50 wake/call/end cycles, lose Wi-Fi mid-call, try an invalid key and exercise a low-memory condition. Check for duplicated turns, stuck microphone or speaker ownership, leaked memory and words lost at onset. Confirm that the local voice still reads a saved phrase offline after those failures.

**Initial engineering targets for review.** Time Muse's visual reaction from the local wake mark (target under 200 ms when awake, with panel wake measured separately). Time first audible output from the end of the user's phrase (first targets P95 under 3 s with ready Wi-Fi and under 6 s from cold radio on a defined access point). For a confirmed interruption, target at most 150 ms from detection to silence through the speaker. Classify a miss separately from a truncated command. For the exact short form “Sofì”, start with at least 19 detections per 20 quiet-room attempts by the owner and check false activations during an hour of ordinary room audio and during playback. These small trials guide tuning. They do not establish field recognition rates or battery life. The first decision after the hands-free prototype is whether the stock model satisfies the real utterance and whether the measured memory/acoustic margins support release. [Current outstanding physical voice checks](../../TODO.md)

> **File name** `standalone-voice-design.md`<br>
> **Full path** `E:\Cody\worktrees\codi-standalone\docs\cody\standalone-voice-design.md`<br>
> **Path relative to the esp32-luna-shell repository root** `docs/cody/standalone-voice-design.md`
