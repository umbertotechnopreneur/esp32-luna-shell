> **File name** `standalone-voice-design.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\docs\cody\standalone-voice-design.md`<br>
> **Path relative to the esp32-luna-shell repository root** `docs/cody/standalone-voice-design.md`

# Cody Standalone — from “Sofì” to a spoken reply

**Design for review · 5 December 2026 · Waveshare ESP32-S3 Touch AMOLED 1.75C · Personal device**

Cody is a small, Wi-Fi voice handset whose home screen is Muse. The owner says “Sofì, traducimi in inglese: arrivo tra dieci minuti” in one uninterrupted sentence. Muse wakes immediately, hears the complete sentence and speaks the English translation. The owner can correct “dieci” to “quindici” while Muse is speaking. An ordinary Wi-Fi access point or phone hotspot provides Internet access. The ESP32 connects directly to OpenAI. The design covers first setup, normal operation and recovery with the PC switched off and without an application server operated by us.

## The interaction

| Action | What the owner experiences | What Cody does |
|---|---|---|
| Say “Sofì” and continue, or tap Talk | Muse opens its eyes and visibly listens. The owner can continue speaking immediately. | Starts a Live conversation. Captures locally while Wi-Fi, TLS and the session start. |
| Hold Muse, speak, then release | The preview teaches push-to-talk. Slide away before releasing to cancel. | Capture locally during the hold. Release sends the recorded turn to Realtime mini for a spoken reply. |
| Choose Record & review | Muse listens until Stop or the recording limit. The owner can discard, send the recording or request a transcript. | Keeps one bounded volatile draft. Send asks the model for a spoken answer. Transcribe uploads the recording for review. |
| Review a transcript | The owner can read the whole draft, correct or dictate it again, and press Send. | Sends the approved text as the user message. No assistant answer is requested during transcription. |
| Select Read on a saved message | Muse reads it through the speaker. Stop ends playback immediately. | Sends the selected text for speech generation. Microphone upload stays off. |
| Tap End or leave a finished call idle | Muse returns Home. The radio can go back to sleep. | Stops capturing for the call, closes the session, releases audio buffers and applies the local idle policy. |

The existing Talk, Record and Read labels here describe actions. On Home the character gets the center of the round screen. Hold Muse for push-to-talk. Reveal Talk and Record & review with the small action layer. History and device settings belong one level down. Keep PWR for standby and shutdown and preserve the existing BOOT navigation. While idle and awake, retain the familiar mascot interactions. The panel may sleep on battery. Muse remains the first thing the owner sees on wake. [Cody layout](layout.md) · [Display geometry](../bsp/boards/waveshare-esp32s3-touch-amoled-1.75/display-geometry.md)

## Muse as the voice interface

The conversation takes place on Muse's face. Use the same character throughout setup, push-to-talk, Live and recovery. On the 466 × 466 panel, start the standalone scene with the native 64 × 64 artwork centered at integer 7× scale, a 448 × 448 viewport from (9,9). This occupies 96% of the panel diameter. The visible character silhouette is smaller than the viewport. Reserve the outer negative space for symbols and particles. Check ears, face, raised hands, symbol and Stop hit target against the actual circle at all four rotations. If a meaningful feature clips, move the symbol within the safe chord or evaluate 6× framing for that pose. The existing Home uses 5× (320 × 320). Keep the single native sprite and both retained palettes. A large second framebuffer would compete with the audio path. [Character artwork reference](muse-reference.png) · [Home sizing](../../cody-device/components/CODY_companion/src/runtime/CODY_device_ui.cpp) · [Native style controls](../../cody-device/components/CODY_companion/include/CODY_muse_style.hpp)

**First use and personal appearance.** Show Classic Muse first, with one optional Customize action. The owner can skip it and return through Settings. The personal choice changes Muse's colors, while keeping the same silhouette, face, gestures and voice. The existing Classic, Lavender and other character palettes give us a starting point for recoloring. For this product, expose one adjustment surface and a monochrome choice. A character selector and downloadable characters are outside this design. [Existing Muse palettes](../../cody-device/components/CODY_companion/include/CODY_muse_themes.hpp)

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
| Statistics and other optional services | Simplify | Show battery and network locally. An optional call detail can display API-reported usage. Leave Codex quotas, jobs, remote notifications, unrelated messaging and a dedicated statistics dashboard out of this profile. |
| English flash synthesizer and extra voice assets | Omit initially | OpenAI supplies spoken Italian and other requested languages. Keep local mascot cues for immediate feedback and offline errors. Revisit local synthesis only for an explicit offline use case. |
| New work | Add | Standalone voice lifecycle, direct TLS/WebSocket and HTTPS clients, a reviewed credential-entry path, local text turns and bounded audio buffering. Treat the existing desktop provider as protocol reference material. |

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
        STORE["Local storage<br/>settings, protected key and text history"]
        NET["Direct API client<br/>TLS, bounded frames and provider events"]
        MIC -->|"wake mark and enhanced mono PCM"| LIFE
        LIFE -->|"speaker samples for this generation"| MIX
        MIX -->|"final speaker reference"| MIC
        MIX -->|"playback position and drain"| LIFE
        LIFE -->|"listening, waiting, speaking or fault"| UI
        UI -->|"talk, send, stop or read"| LIFE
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

## Direct API contracts

| Mode | Device request | Completion and constraints |
|---|---|---|
| Live phone | Bearer-authenticated WSS to `wss://api.openai.com/v1/live/sessions` without query parameters. First event `session.start`, model `gpt-live-1.1`, signed little-endian mono PCM16 at 16 kHz, `store:false`. Initial instructions define short spoken answers, language and translation behavior. | After `session.started`, send `session.input_audio.append` as base64 raw PCM. Receive `session.output_audio.delta`. Live supplies no output-audio-done marker or playout timestamp. Use the local mixer for playout and a bounded close timeout. Settle elapsed use from the latest cumulative `usage.seconds`. |
| Record and send | Keep the recording local up to Send. Open `/v1/realtime?model=gpt-realtime-2.1-mini`, use manual turn detection, convert 16 to 24 kHz for PCM, append, commit the buffer and request a response. | Receive audio deltas, convert 24 to 16 kHz and drain the codec. On cancellation use Realtime's own cancellation/truncation events with the actual played offset. The separate Live protocol has different events. |
| Dictate and review | Explicit Transcribe sends a WAV over HTTPS to `POST /v1/audio/transcriptions` with `gpt-transcribe`. Keep the draft editable. Send creates the user text item and requests an audio answer via Realtime mini. | Cancellation before Transcribe clears local audio. After Transcribe, cancellation discards the local draft and prevents submission as a chat message. The recording has already been sent for transcription. |
| Read a message | Provide the selected UTF-8 text as quoted data to Realtime mini with an instruction to read it aloud. Start output with microphone upload closed. | Do not treat embedded text as new instructions. Accept Stop immediately. A generative voice can vary a reading. Evaluate names, units and numbers before offering it for verbatim reading. |

The Python plugin already has examples of the Live and Mini event dialects. Port their wire contracts and rate conversion separately from the CCP transport, session targeting and PC-only authentication environment. Pin initial model IDs and validate the selected schema and account access before release. Standard public WebSocket authentication can be implemented by a personal device acting as the trusted client. OpenAI documents long-lived keys for trusted server environments. Anyone who obtains this device's key could incur charges to the owner's project. [Desktop provider reference](../../cody-desktop/plugins/cody-codex-plugin/mcp/ccp_voice_providers.py) · [Live WebSocket reference](https://developers.openai.com/api/reference/resources/live/primary-websocket) · [Realtime conversations](https://developers.openai.com/api/docs/guides/realtime-conversations) · [File transcription](https://developers.openai.com/api/docs/guides/speech-to-text) · [Speech generation](https://developers.openai.com/api/docs/guides/text-to-speech) · [Key handling](https://help.openai.com/en/articles/5112595-best-practices-for-api-key-safety)

## Setup, history and privacy

1. On first boot Muse leads the owner through the existing on-device Wi-Fi scan, network selection and password flow. A 2.4 GHz phone hotspot works as Internet access. For an already issued personal project key, add a dedicated masked credential editor on Cody, with scrolling, correction, reveal-on-demand, replace and forget. Define its bound against the supported key formats at implementation time and report overlength before saving. The current 64-byte editor is unsuitable. A later local phone-assisted transfer could ease entry, but initial setup must work on Cody alone. [On-device Wi-Fi](navigation.md) · [Existing editor](../../cody-device/components/CODY_companion/include/CODY_text_entry.hpp)
2. OpenAI account, project and API billing must already be available to the owner. Use a dedicated revocable project key with the permissions needed for the selected operations. The checked Debug image has flash/NVS encryption disabled. Offer a RAM-only credential during development. Before shipping persistent credentials, validate protected NVS storage on this target, key replacement, erasure and power-cycle behavior. Keep secrets out of URLs, logs, crash exports, screenshots and committed firmware. Server certificate or clock failure blocks transmission and surfaces a clear recovery action. [Current verified build configuration](../../artifacts/build-cody-companion-wake-word-1.75c-debug-verified/config/sdkconfig.cmake) · [OpenAI credential guidance](https://help.openai.com/en/articles/5112595-best-practices-for-api-key-safety)
3. Give each local conversation and turn a stable ID. Store UTF-8 user and assistant text in LittleFS, with ordering, source mode and completion status. Commit a reviewed user message exactly as sent. For Live, collect role-tagged transcript fragments and preserve interruption or missing-text status. Mark an interrupted answer explicitly. Approximate transcript times cannot identify the exact last word heard. Track playback separately. Store bounded recent turns, support resume and delete, and write atomically so a reboot recovers either the previous record or the committed update. Use an explicit storage limit and eviction policy visible to the owner.
4. Give a fresh voice session a bounded selection of recent completed text turns from the chosen conversation. It can continue after a power cycle with the intended context. A local New conversation clears that context. Live `store:false` is a provider session-storage choice, not a promise of zero provider retention. No automatic entry is created in personal ChatGPT history. Keep raw recordings in volatile memory by default and release on completion or discard. Reuse the last draft only when the owner explicitly retries a failed request. For Italian review, extend the standalone transcript view and editor for UTF-8 accents, apostrophes and wrapping. Keep ordinary firmware labels within the current ASCII contract. [Live history and transcripts](https://developers.openai.com/api/docs/guides/live-conversations) · [Provider data controls](https://developers.openai.com/api/docs/guides/your-data) · [Current text renderer](../../cody-device/components/CODY2D/src/CODY2D_text.cpp)

## Resource budget and power

The inspected Debug application image was 7,015,280 bytes. Either OTA app slot in the wake-word layout holds 7,798,784 bytes, leaving 783,504 bytes (765.1 KiB) in that image. The board has 32 MB flash and 8 MB PSRAM. Upper flash includes 16 MiB for file data. It does not expand the executable slot. The linker map attributes about 46.8 KiB of flash to three Codex views, 85 KiB to ten removable cues and 68.4 KiB to the Codex link's code/constants. That last component also occupies about 16.5 KiB of static internal RAM and 22 KiB of static PSRAM. The roughly 200 KiB of candidate flash savings excludes 626,930 bytes of Muse samples in a shared asset object. These are attributable sizes in the existing build. The new TLS client, JSON framing, resampling, text and handoff code consume part of that budget. [1.75C partition layout](../../cody-device/config/partitions/amoled-1.75c-wake-word.csv) · [Inspected image](../../artifacts/build-cody-companion-wake-word-1.75c-debug-verified/esp32_luna_shell.bin) · [Inspected linker map](../../artifacts/build-cody-companion-wake-word-1.75c-debug-verified/esp32_luna_shell.map)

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

## Implementation and acceptance sequence

This is a design proposal. The sequence below describes future work and the evidence needed to accept it.

| Stage | Deliverable | Acceptance gate |
|---|---|---|
| 1. Standalone composition and Home | Independent 1.75C selection, real Muse, Wi-Fi setup, settings, board and audio diagnostics. | Cold boot goes to usable Muse Home with no paired PC and no CCP traffic. A build map confirms the intended modules and the retained Muse assets. Offline Home and power keys work. |
| 2. First direct spoken round trip | On-device key entry and TLS. Tap Record, Send, hear an Italian answer with mini, Stop, repeat. | With PC powered down, record a distinctive phrase through the physical microphones. The answer comes from the device speaker. Inspect the actual destination, latency, queue drain, memory low-water marks and cleanup after a failed request. |
| 3. Hands-free Live and true interruption | Capture at the wake boundary, concurrent network setup, 16 kHz direct session, double talk and local Stop. | On the physical device, perform 20 one-breath wake-plus-translation trials for both warm and cold Wi-Fi. Preserve first command syllables, transcribe missed or wrong wakes and record P50/P95. Speak over Muse at low, normal and high output volumes. Stale audio must never return after Stop. |
| 4. Text and reading | Review and correct Italian UTF-8, save and reopen a local chat, read a previous message, delete. | Transcription and Send have distinct observable effects. Check accents, names, numbers, a cut-off answer and power loss during a history update. Reading a stored message opens no microphone upload. |
| 5. Power, presentation and failure acceptance | Stable teardown, repeatable standby, credentials and device endurance. | Exercise 50 wake/call/end cycles, several mid-call Wi-Fi losses, an invalid key and a forced low-memory condition. Check mono and color state recognition with muted cues. Look for leaks, stack or DMA pressure, stale frames and duplicated turns. Compare equal workloads with local wake enabled and disabled. Measure battery current and charge used. |

**Initial engineering targets for review.** Time Muse's visual reaction from the local wake mark (target under 200 ms when awake, with panel wake measured separately). Time first audible output from the end of the user's phrase (first targets P95 under 3 s with ready Wi-Fi and under 6 s from cold radio on a defined access point). For a confirmed interruption, target at most 150 ms from detection to silence through the speaker. Classify a miss separately from a truncated command. For the exact short form “Sofì”, start with at least 19 detections per 20 quiet-room attempts by the owner and check false activations during an hour of ordinary room audio and during playback. These small trials guide tuning. They do not establish field recognition rates or battery life. The first decision after the hands-free prototype is whether the stock model satisfies the real utterance and whether the measured memory/acoustic margins support release. [Current outstanding physical voice checks](../../TODO.md)

> **File name** `standalone-voice-design.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\docs\cody\standalone-voice-design.md`<br>
> **Path relative to the esp32-luna-shell repository root** `docs/cody/standalone-voice-design.md`
