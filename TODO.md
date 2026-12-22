> **File name** `TODO.md`<br>
> **Full path** `E:\Cody\worktrees\codi-standalone\TODO.md`<br>
> **Path relative to the repository root** `TODO.md`

# Active work

This file tracks open implementation and acceptance. See [planned-todo.md](planned-todo.md) for deferred work and development history. Apply [AGENTS.md](AGENTS.md) to each operation. An owner request authorizes relevant validation; physical device operations require separate authorization.

## Voice tools on the paired PC

- On a voice-enabled 1.75C, measure first audible response time for Ask Cody after Send. Verify Italian speech, transcription, playback and behavior on loss of the paired link.
- For Live, measure speaker and microphone under double talk at several levels. Check manual and voice interruption, stale-packet rejection, speaker drain and session closure after link loss.
- Check Ask Cody and Live on the physical speaker when Test voice was already playing. Confirm the speaker becomes available again after Finish, Cancel and transport failure. Keep ordinary Codex WAV attachment verification separate.

## Standalone 1A on the 1.75C

- Confirm complete lower dial, date, time zone and face changes on all four analog faces. Try both tilt directions with the device upright and with manual rotation at 270 degrees.
- Confirm Codex phone approval using the physical QR and a real account. Simulator codes only exercise presentation and routing.

- Check **Settings > Audio** on the physical 1.75C. Compare 24 and 30 dB input gain at the same distance and speaker level. Verify both microphone peaks, mute, individual trims and gain readback while wake detection is running.
- Try **Test sound** and **Rec / Stop / Play** on the physical unit. Check a short clip and the 10 second limit. Compare the same clip before and after a Listen filter change, then confirm standby clears it.
- Listen to the same local draft with each filter bypassed and enabled. Verify that Send and Transcribe keep the original, that Live interruption works with a low or muted speaker, and that Local voice respects Sounds and quiet hours. [Audio controls](docs/cody/layout.md#standalone-audio)

- With the PC and access point off, verify the first-boot floppy, melody, Muse greeting, release on the portrait, local Home and access to preferences through BOOT.
- Verify first boot after a Companion installation, retry on a failed meeting write, ordinary restart and explicit replay. Check the speaker with Sounds on and the silent path with Sounds off.
- Measure free internal RAM, largest internal block and available PSRAM after the first Home frame on the board. Keep runtime measurements separate from the executable and linker section sizes.

## Standalone 1B on the 1.75C

- Check the five portrait states, short and long speech pauses, and the Record portrait above the waveform. Verify automatic face-down silence and restoration during real speech and cues without interrupting capture or changing preferences.
- Check lift from a nap and standby, reversed tilt, a knock, landing, desk power-key-only mode, and standby current at the 10 Hz motion cadence. Confirm single-step paging in all rotations and shake-to-Home outside protected routes.

- Try the offline Home on battery. Stroke the head/cheek, tilt in each orientation, shake once and hold still. Check that a stroke calms a startled Muse and that each gesture earns only one reaction.
- Compare an abrupt nearby sound with steady room noise, a local effect and the spoken greeting. Adjust sensitivity and echo timing using the actual microphones and speaker.
- With and without a valid local clock, observe daytime rest, night rest, panel standby and a deliberate wake. Compare low charge, confirmed charging, recovered charge and an unavailable battery reading.
- With Wi-Fi off, use the local greeting. Exercise Sounds off, quiet hours, an occupied mixer and cancellation before judging the physical voice and character timing.

## Standalone 1C on the 1.75C

- Try a fresh profile and an upgrade from a completed 1A greeting. Accept the default or type a nickname, choose a tint and saturation, then toggle black and white. Check Muse in the preview, on Home and after restart.
- Interrupt power before and after each confirmation. Check the first unfinished step, retry a failed local write and verify that the owner name and wake cue stay separate from the pet nickname.
- With the access point and PC off, skip pairing and reach Home. Hear the chosen name with Sounds on and check quiet hours and mute. Later open the supported Wi-Fi and phone provisioning routes, including Back after an unsuccessful connection.
- Check [Wi-Fi progress](docs/cody/layout.md) on the 1.75C. Retry a rejected password, delay DHCP and test with automatic time both off and on. Keep the IP and Continue visible during an SNTP outage. Confirm a late reply updates only the time caption. Verify the Bluetooth provisioning path separately.
- Assess the actual rendering and pronunciation on the round display and speaker. Evaluate the Italian resource package separately from the current local English voice.

## Standalone 1C.1 on the 1.75C

**CODY-STANDALONE-1C.1 · Web setup** is implemented in source. The 1.75C Debug build, native offline route and mobile Edge layout at 390 × 844 CSS pixels are verified. Authenticated HTTP sessions, preference changes from a phone and board acceptance are pending. [Device and browser flow](docs/cody/standalone-voice-design.md#milestone-1c1--local-web-setup)

- From offline Muse Home open **BOOT → Preferences → Web setup**. With Wi-Fi unavailable, try the Wi-Fi setup or return to the pet. On a shared network, scan the QR from a phone, then tap the QR or **Details**. Repeat by typing the complete HTTP address without a camera and entering the displayed password.
- On the Italian **Il tuo Cody** page, apply brightness at 10% and 100%, volume at 0% and 100%, Sounds and Screensaver. Save and verify the date/time toggle and the delay at 5, 15 and 300 seconds. Check the values in device preferences. Try the three footer links. Confirm that settings are visible only after sign-in. Try the password once per browser session, first with JavaScript enabled, then in a fresh browser session using plain HTML forms with JavaScript disabled.
- Submit a project key and try both **Approve** and **Reject** on the device. Check that rejecting or cancelling a replacement preserves the previous key. After approval from the phone and display, power-cycle Cody and verify both voice modes can use the saved software-encrypted key. Check the message when storage fails.
- Exercise session expiry, the wrong-password limit, Wi-Fi loss and a network change between submission and physical approval. Confirm that stale passwords and pending confirmations cannot be reused, and that the pet is reachable after exiting setup.
- Enable the globe and return to Home offline. Verify inactivity activation with date and time shown and hidden. Try touch and shake to wake. With the globe disabled, observe the ordinary pet/standby cycle. Confirm that the configuration screen remains usable until its own session ends.

## Standalone 1E on the 1.75C

- Confirm foreground **Live**, **End**, the return to Muse and a fresh wake event with Sofia enabled. With wake disabled, a spoken phrase must leave the microphone upload closed until the owner taps **Live**. Try Home, the globe and Preferences.
- Compare first-syllable capture over warm Wi-Fi and cold reconnection. Check the local draft on a failure before upload and the terminal error after a transmitted turn. Confirm a new call starts with fresh audio.
- Speak over the reply at three volumes. Try short noise, a genuine correction, the Interrupt button, consecutive interruptions and End during reconnection. Compare the retained first syllable and verify no old answer returns. Measure the echo and the audible tail after interruption and End. Verify muted playback, inactivity closure, standby and a stable memory floor over repeated calls. Physical acceptance is pending. [Live interaction](docs/cody/standalone-voice-design.md#milestone-1e--live-on-cody)

## Standalone 1D on the 1.75C

**CODY-STANDALONE-1D · One recorded exchange** is implemented in source. Build, simulator, live API acceptance and board checks are pending. [Interaction and flow](docs/cody/standalone-voice-design.md#milestone-1d--one-recorded-exchange)

- With Codex paired and an approved OpenAI key on Cody, turn off the PC and tap **Record**. Speak after **Listening** appears. Try **Stop** and the 12-second limit, then confirm the draft waits for **Send**. After sending, confirm one submission, audible playback, **Stop**, and the return to Home. Check that a caress, a tap and a prolonged press on Muse all leave the recording idle.
- Tap **Record** and check that Muse speaks the saved name while showing **Speaking**. Say something after **Listening** appears, then tap **Stop** and **Listen**. The recording should start after Cody's phrase and speaker tail. Stop playback, check the same draft remains, and play it again. Repeat with the introduction muted. Check local **Listen** from the surviving draft after Wi-Fi drops.
- Try **Discard**, **Send** as audio and **Transcribe** on separate recordings. After **Transcribe** and before **Send**, check that **Listen** plays the same recording and that **Stop** returns to the same transcript. Check that Cody can show the complete transcript. Test direct ASCII editing and a non-ASCII draft with **Add note**, including pagination and the UTF-8 text sent to the provider.
- Exercise Wi-Fi off and lost mid-request, missing or rejected keys, a timed-out reply and retry from the surviving RAM draft. Confirm that only a deliberate new Send can repeat a request. Verify that a late reply cannot play after cancel or standby.
- Repeat with output volume zero, Sounds off and quiet hours. Confirm the reply text remains available. Record mixer drain, return to local sounds, allocated PSRAM and the largest free internal memory block during capture, transcription and a spoken answer.

## Standalone 1F on the 1.75C

- Run the Sofi, echo and autonomy cases using the [1F acceptance protocol](docs/cody/standalone-1f-validation.md). Keep physical acoustic, latency and battery measurements pending until the board run.

## Current owner queue

0. Complete the device-code simulator and native screen atlas under
   `CODY-NEXT-06`, keeping one Studio product and the production C/C++ renderers,
   display/input owners and host service adapters. Python owns scenarios,
   controls, orchestration and inspection. A-F have Linux host evidence for
   direct entry, atomic frame identity, comparison, immutable baselines, timeline
   inspection, firmware PCM, isolated atlas jobs and inventory-linked PDF export.
   Phase G now captures 104 source identities: 73 full-runtime cases and 31
   isolated presenters. The 125-entry source catalog also declares eight
   unsupported and 13 not applicable entries. Acquisitions map to 90 distinct
   document-local IDs, eleven secondary family states and three unmapped sources. The original PDF's 100 local IDs are a separate count.
   Direct Home/Muse, isolated screensaver, carousel About and four Codex-link
   observations extend Settings, guide, Wi-Fi, saved-PC, statistics and browsers.
   C06 keeps its original unavailable fixture and adds populated read-only native
   question previews under the same source identity. Variant selection preserves
   pending common inputs, the completed capture and the explicit baseline.
   Fifteen Codex event states use typed fixed synthetic inputs through
   DeviceSnapshotService and the isolated native presenter; actions and event
   audio are not replayed. Their texts and choices are fixed, not UI-editable.
   P19/P21 pending and P21 reset failure use isolated, read-only maintenance
   presenters; the failure holds synthetic ESP_ERR_TIMEOUT. The original reset
   failure caption says "Restart did not occur" and needs firmware wording review.
   Synthetic pairing codes retire with their owning case. No real radio,
   credential write, account request or physical-device operation is used.
   A prior 98-case suite repeated cases in reverse order and observed 42
   declared replay routes. ABI 3 binds question scope/IDs/count to the same frame;
   invalid question parents/duplicates preserve existing pixels and identity.
   Audio audition exposes 41 firmware cues with Sounds, volume and quiet hours
   in separate processes. Every PDF page reserves three blank handwriting lines
   at 7 mm spacing. See `done.md` for current validation and inspected artifacts.
   S06 remains deferred for its native character/title overlap. Wi-Fi operation
   replay, voucher expiry, microphone/heap availability and isolated Memory
   navigation retain explicit limits. Next add editable event fixtures, actual
   replay and signed replies, plus
   operation, maintenance, voice and sleep/wake lifecycles through
   their actual owners. Screensaver/Connected static inspection does not establish
   idle or authenticated-link replay. General worker/timer precision stays deferred
   under the owner's graphics/audio priority. Windows, human listening and
   physical Cody acceptance remain separate gates.
   N05 reply review, N11 event read failure, N01 unavailable Activity events
   and C07 current turn were captured and inspected on Linux. They do not replay
   reply, Retry, populated notification paging or live PC activity. The separate
   PDF suite passed with bundled Python; see `done.md`. Lost32 remains deferred
   because the current dashboard can mask its connection-lost scene.
   A compact three-frame PDF removes text appendices and retains handwriting space.
   Reply-ready detail, checks-passed, Debug provisioning and three static voice
   presenters have Linux captures and focused host checks. They do not replay
   audio capture, event actions or transport; touch and device acceptance remain
   open.

1. The reported black screen remains unresolved, including the later report that
   the device did not wake after Power. The report preceded the latest flash;
   recurrence on that firmware is unknown. The earlier flashed ELF, binary,
   map and configuration are retained under `artifacts/crash-reference-last-flash-20261113/`.
   The owner declined further device reads after the initial capture; do not
   infer a cause or claim a fix from the later flash.
2. Startup Connecting/Reconnecting is integrated in source: a single 30-second
   deadline, real Wi-Fi/retained PC phases, early authenticated READY, animated
   Cody and Use offline. No additional device reads are currently authorized.
3. Integrate the authorized Notifications and Activity refactor while preserving
   Counter and Cody modes: compact icon-and-label activity, one complete event
   detail, recoverable unread notices, exact originating chat and stable offline
   screens. Character reactions point to the retained event. Review source
   integration, then separately authorize builds and focused acceptance; do not
   infer physical behavior from this implementation.

## Simulator maintainability and acceptance

- Accept nondefault variant selection through the runner, dynamic forms and
  atlas selection before adding more variant fixtures; retain pending inputs
  and the explicit baseline across selection changes.
- Visually accept the persistent Studio preference warning in the real window,
  including narrow layouts and simultaneous baseline/capture status messages.
  Preference preservation and mocked-window save/close checks pass; see `done.md`.
- Extract job controllers from `cody_studio_window.py`; preference ownership
  and capture-result preparation are now separate. Recoverable result I/O and
  image-allocation failures preserve the prior capture and polling continues.
  Keep Tk operations on the main thread and native rendering unchanged.
- Measure repeated capture validation during evidence filtering before changing
  its per-refresh data reuse. Verify the Windows settings-error warning and
  native-library publication on Windows; Linux/shared-code checks are separate.

## Notifications and Activity acceptance

- Verify that questions keep their existing reply, acknowledgement and terminal
  lifecycle, while every informational kind remains recoverable until explicit
  authenticated read dismissal. Check newer notices, source changes, queue
  capacity, restarts, expiry and interrupted or lost acknowledgements.
- Check complete origin/body/project/status separation with missing and 255-byte
  origin titles, speech failure and different chats with identical captions.
  Exercise every detail page, Back without reading, read retry and offline
  controls. PC approval notices must never answer a native permission request.
- Check compact `...` activity/list labels, all event glyphs, three-row list
  gestures, empty/error/saved states and all rotations. Unavailable data must
  leave the selected page stable. Check deferred character cues, exact-event
  tap targets and unread recovery after the cue ends or is interrupted.
- Exercise the merged local and remote list across paging boundaries. Local
  messages must remain readable without a PC; verify exact-ID read state,
  32-record overflow, dropped counts and the explicit local-history reset at
  restart. These RAM semantics must not retire remote broker-owned unread items.
- Native regression fixture changes are source-only until separately authorized
  execution. Build, simulator and physical acceptance remain pending.

## First-run tour

- Build and physically verify the revised Welcome, connection choices, offline
  path, Wi-Fi result, guide, Codex choice, completion and character-led error
  views, including touch, resume, retries, QR and rendering performance. A
  serial capture of the previously installed firmware showed the first-boot
  Wi-Fi route and repeated microphone-gain contention, but no panic or watchdog;
  the reported apparent freeze remains unresolved until reproduced on device.
- With separate authorization, verify the built first-boot melody, normal
  restart ding, sound-off and quiet-hours suppression, interrupted playback,
  birth replay and one-shot persistence/readback failure. Measure flash and
  audio/memory headroom; the first-boot melody is 4.6 seconds at 16 kHz mono.
- Verify the indexed artwork's physical legibility, first-run page navigation and
  skip, button instructions in both voice configurations,
  Sofia availability, QR scanning, and navigation on the physical device.
- The Sofia screen explains availability; an interactive recognition exercise
  and explicit voice-preference choice are not yet implemented in the tour.
  The button and touch pages explain the controls but do not require a practice
  gesture or provide exercise-specific success feedback.

## Codex actions from Cody

- Continue the existing Codex interaction flows described in the
  [device action direction](docs/cody/runtime.md#the-road-ahead). Voice input
  changes remain separately scoped by the owner.
  Verify public Desktop capabilities before enabling chat input, work control
  or desktop focus; keep unsupported and unconfirmed outcomes explicit.
- Select and audition the owner's SFX. Complete static review and separately
  authorized platform and physical acceptance.

## CODY-NEXT - Multi-chat domain and Muse

Work is tracked on `feat/cody-vNext`. Keep the status below aligned with the [phase plan](planned-todo.md#cody-next---domain-model-and-muse-implementation-plan), its task markers and progress summary. Retain reusable screen sources and IDs. The vNext contracts may change without compatibility layers or automatic migration.

| Phase | State and remaining work |
| --- | --- |
| CODY-NEXT-00 | [Screen inventory](docs/cody/screen-catalog.md) accepted at G01/G02. Route and hardware acceptance remain in 09/11. |
| CODY-NEXT-01 | Domain contract reviewed at G01/G02; see the [domain types](cody-device/components/CODY_domain/include/CODY_domain_types.hpp) and [state protocol](docs/cody/protocol/CODY_STATE_V1.md). Compile headers and verify memory layout and runtime behavior. |
| CODY-NEXT-02 | [Protocol, schema and examples](docs/cody/protocol/CODY_STATE_V1.md) reviewed at G01/G02. Execute the schema, compile helpers and verify the live protocol. |
| CODY-NEXT-14 | Portable store, firmware/host composition, Muse frame boundary and Waveshare descriptor wired. Review current-target capacity, OS boundaries and scenario integration before G01. |
| CODY-NEXT-03 | Broker restores stable records and history under a new epoch and serves bounded state-v1 pages. Complete question correlation and executed acceptance. |
| CODY-NEXT-04 | Broker preserves exact question, answer and confirmation evidence. Signed CCP1 owns delivery. Complete native turn correlation, state-v1 question publication and restart/race acceptance. |
| CODY-NEXT-05 | DeviceSnapshotService serves generation-bound queries and the paired device restores counts, a bookmark and unresolved references. Verify storage and recovery. |
| CODY-NEXT-06 | Studio A-F and expanded G integrate 104 acquired native source cases, 42 observed replay routes, populated read-only question previews, editable statistics, 41 selectable firmware sounds and isolated atlas/PDF generation with handwriting space. See done.md for current acceptance. Extend unsupported lifecycles; Windows, human listening and physical acceptance remain pending. General worker/timer precision stays deferred. |
| CODY-NEXT-07 | Native CODY2D floppy-to-Muse showcase changes pose every ten visible seconds. Complete domain-driven direction and physical acceptance. |
| CODY-NEXT-09 | Native Codex browser exposes Chats, Turns, Tool calls, Active calls, Events and Statistics. Finish Home/Tools gestures, two-dot chrome and hardware acceptance. |

Phase 11 executable acceptance remains pending. Compile headers and run schema/examples, chunk/revision helpers and phase-05 reducer scenarios covering missing chunks, epoch changes, lost ACKs and capacity/clock failures. Check record and stack sizes and measure available device memory before enabling the 4,096-call candidate.

## Creamwork 3 Muse avatar

Verify the VibeWare-to-Muse handoff, wake/idle motion, tap reaction, rotation and Options access on the board. Listen for the Cody cue with sound enabled, muted and during quiet hours.

## Creamwork 3 audio menu

- The native Audio screen, playback volume, two microphone projections, shared
  gain controls and Close are implemented in source. They use snapshot data and
  owner-mediated requests; physical behavior and all failure cases remain open.
- Add Power off within Audio with confirmation and the power owner's transaction,
  preserving farewell, resource drain and visible errors. Keep Synth Voice separate.
- Verify applied volume and codec gain, persistence and failures across codec
  reconfiguration, active playback and capture. Verify AFE and diagnostic gain
  policy, acquisition ownership, stale/error states and independent zero/one/two
  input behavior, including release of this menu's request on Close. Confirm
  unavailable inputs disable the relevant controls, Close restores the prior
  route, and navigation, rotation, circular fit and bounded updates remain correct.
  Respect Sounds and quiet hours; never default failed setting reads or writes.

### Pending validation gates

After integration and static review, obtain fresh authorization per exact command to cover zero/one/two inputs and native layout. With separate physical-device authorization, verify channel independence, gain/volume, audible playback, AFE ownership, stale/errors, Close, and shutdown/cancel.

## Cody layout refinement

- Validate the shared flat menu and screen presenters, single-line settings labels,
  data-qualified statistics and swipe navigation on the device and in Studio.
- Verify bounded IMU-driven parallax on Home, Cody and the BOOT menu; measure
  readability, power and memory at each setting before enabling it by default.
- Verify the eight Cody character themes and their saved selection at every
  supported rotation; preserve room for future personalization options.
- Verify weekly alarm thresholds, frame acknowledgement, sound policy, pairing
  changes and reset behavior. A same-PC account change with the same reset cannot
  be distinguished until an authoritative account identity is available.
- Direct device refresh of the public OpenRouter reference catalog is implemented
  in source; verify live refresh, retry, freshness, errors and TLS resource use.
  OpenRouter prices are indicative and distinct from official OpenAI prices and
  Codex credits; retain source time, freshness and errors and do not infer fields.
- Check Options cards, Behavior rows, saved-PC icon actions and full SSIDs at every rotation, including missing, stale and unsupported network names. Check Connections action admission, passive Wi-Fi animation and provisioning at all rotations, with a 32-byte SSID or lost IP.
- Check Account and Token activity empty states. Exercise Credits with zero, one, equal-date and multiple-date vouchers, local midnight and vertical swipes.
- With Sophia and double tap, verify dictation countdowns and start/send/close sounds. Exercise cancellation, destination changes, unsupported titles and repeated LAN loss before START, during PCM and temporarily after END. Confirm a real Windows WAV queue receipt.

## CLOUD-01 - Private relay acceptance

- Keep the independently versioned proprietary server outside the public Git index. Limit public docs to architecture and integration limits.
- Exercise failed publication and explicit recovery via `device.ps1 relay`, preserving the single writer and SMB state. At the next release, exercise direct Aspire CLI deployment against the existing app. The AppHost pipeline is listable from the solution root.
- With authorization, verify account/device isolation, pairing races, DPoP replay, token rotation, lost responses, revocation, expiry and bounded queues. Test the actual SMB/Samba mount separately on Windows and Linux for cross-host exclusion, interrupted writes, reconnect, restrictive permissions and power-loss durability limits.
- Verify the portal, supported remote MCP client authentication in Dot, notification calls and ACKs. Recheck HTTPS after the DNS failure from Dot's cloud computer and record the source host.
- After publication, verify the Aspire dashboard, HTTPS, operator-only console and authenticated OTLP. Keep service state and durable logs on SMB. Aspire may keep its local working files.

## CLOUD-02 - Device relay integration

- Obtain the deployed hostname and validate the opt-in `-RelayHost` build and Connections check on the board. Cover absent Wi-Fi, invalid time, certificate/HTTPS/upgrade errors, missing or malformed WebSocket frames, normal close and success. Measure TLS worker stack headroom and free internal heap across both requests.
- Before enrollment, select protected key/token storage and credential-safe ESP-IDF 6.0.2 HTTPS/WebSocket clients. Verify failed requests in both build modes because HTTP Debug and WebSocket write errors can expose headers. Use valid UTC from the canonical clock for proof and surface time errors.
- Enroll from Connections using a device-owned P-256 key, short-lived per-request proof, a portal claim code and physical owner confirmation. Persist the key-bound token before reporting success. Keep agent/admin keys off-device.
- Keep network and rotation policy with the relay owner and expose state through DeviceSnapshotService. Validate bounded polling, retries and credential recovery before admitting notifications. Acknowledge receipt after owner admission and display after frame retirement.
- Authenticate the WebSocket wake signal and reconcile the queue on connect and each hint. Exercise reconnect, lost hints, concurrent devices, revocation, rotation and expiry. Treat hints as prompts to reconcile.

## CLOUD-03 - Shared chat waiting state

Confirm Dot's supported surface and stable chat/reply IDs. Persist unread state per reply in the relay, independently of delivery receipts. Show a red dot, offer explicit Mark as read on authorized surfaces and schedule quiet, rate-limited reminders. Verify new reply, device reminder and exact-reply clearance from either surface. A later reply stays unread after an earlier read or a display receipt.

## Offline statistics

- With the PC off, verify saved statistics, UTC timestamp and countdown. On reconnect, check that fresh data supersedes saved data. Cover cold boot with and without valid time, expiry, pairing changes, factory reset and storage failures.
- Confirm Restart preserves pairing, preferences and statistics and Factory reset requires confirmation.

## Device information, effects and idle presentation

- Validate assistant-reply speech end to end: confirm the installed Codex App
  Server supports exact completed-turn and final-message reads, refresh the
  desktop plugin, and verify encrypted segmented delivery, opt-out, expiry,
  cancellation and actual speaker completion on the paired device. Unsupported,
  ambiguous and oversized replies remain explicit rather than truncated.
- Validate the ported bounded four-voice synth renderer and its PCM buffer
  ownership, codec volume and microphone gain across playback, voice and standby;
  measure latency, stack headroom and memory on the device when authorized.
- Run authorized focused host checks. On the round display, verify System, Memory, Firmware, terminal project QR, CPU baseline after standby and unavailable/failed readings.
- Verify event sounds with Sounds on/off, quiet hours, microphone failure, voice capture, standby, battery thresholds and concurrent notices. Measure stack headroom and check for duplicate or late playback after navigation/reconnect.
- On the physical speaker, compare the three battery motifs and Wi-Fi versus PC edges. Listen for intelligible speech and smooth changes of level when a notice arrives over four effects. Verify that recording starts cleanly and that the queue acknowledgement sounds only after receipt.
- Check the optional 15-second globe, brightness pulse and pause at minimum, first-touch consumption, interruptions and dim/standby deadlines. Check Options during held touches and settings writes against idle display work and CPU.
- Reload the plugin and verify context across tool working directories and consecutive 15-minute account counters. Verify the Ready-gated floppy cycle and boot audio on cold boot and software restart, including quiet hours and ordinary standby wake.

## Codex reset countdown

On the board, exercise PWR standby/wake, BOOT Options, Options to Codex stats, enabled pages/Info children, lateral controls at each rotation, countdown flips, quota ring, reconnect and stale data. Observe consecutive 15-minute live-account samples at all three zooms, including zero, missing, interrupted and account-change intervals.

## WIDGET-STATE-01 - Widget state acceptance

Verify statistics pages appear only with available data and retain Device when none are available. Resume the selected page after standby or remote attention, checking touch cancellation on rotation/wake. Shake returns to the first available statistics page or Device. Verify Codex reconnect updates freshness and page availability.

## Companion source selection, typography and controls

- On the round display at all rotations, check Codex/local states, proportional Home typography, source changes, pending questions, finite footer pause/resume, touch and offline startup.
- Check both Setup rows, left icons, Options footer and Dictation persistence. Off blocks every trigger. Exercise double tap with Wi-Fi down, the paired PC disconnected and CCP on a LAN without Internet.
- Verify the Codex plugin and CCP broker on Windows and Linux for pairing, source freshness, protected credentials, process lifetime and rejected or unconfirmed settings writes.
- The 1.75C table reserves the upper 16 MiB for files/resources and preserves OTA. Installation requires the new table and fresh filesystem initialization. Repartitioning and formatting are pending.

## HARDWARE-PORT-01 - Waveshare 1.43C

- Integrate the 8 MB single-factory-slot board profile and validate application size. Use USB updates.
- Add CO5300 initialization, CST820 touch, 1.43C audio wiring, battery ADC/charging status and board power lifecycle. Expose IMU, GNSS, RTC, SD and expander as unavailable.
- Build from source and flash COM13 when authorized. Verify physical display, touch, power, audio and Wi-Fi.

## Waveshare 1.75C physical acceptance

- Verify prerequisite installation, reruns and first-failure reporting on Windows and Ubuntu. Build and flash from USB-booted Ubuntu and confirm Windows uses the same console and COM selection.
- Provisioning and Wi-Fi lease were confirmed. Verify the post-pairing Debug details and tap to continue.
- Verify display/touch at four rotations, speaker/mics, measured battery telemetry, PWR, standby and IMU INT1 wake. Check the 180-degree mounting correction upright and flat, including gravity/gyro transitions.
- Confirm the fitted RTC before enabling an external one. Keep SD and GNSS unavailable.

## Cody connectivity indicators and sounds

- Verify the terminal/disconnected plug for Codex absence and NoWifi/red crossed glyph for Wi-Fi loss. Exercise reconnect and unavailable data without stale artwork or repeated sounds.
- Check all three measured RSSI levels on the full snapshot cadence, plus unavailable, stale and failed reads. Connectivity validity stays independent of RSSI and reconnect errors.
- Listen for all four Wi-Fi/Codex transitions on the speaker. Check overlap, volume, Sounds, quiet hours, busy admission, navigation and standby cancellation.
- Review compiled frames and measure
  stack headroom after Wi-Fi/status schema growth. The new bitmap and three PCM
  clips add 130,432 source payload bytes before descriptors/alignment, with
  existing bitmap planes and stack allocations retained.

## Standby wake on the SD-equipped prototype

Verify touch and PWR wake, including a touch interrupt with rejected coordinates. Check retained reset diagnostics and current-image SD session identity. Keep the accepted SD/PCB workaround. If the fault recurs, capture onset and decode against the running ELF.

## Native approval notices

After the updated plugin loads, use a genuine new prompt to verify one advisory notice per physical recipient and native turn. Follow Back/expiry, resumed activity and Cody routing. Approval remains on the PC. Capture recurrence at onset and exclude replayed hooks.

## Compiler failure on recurrence

If an authorized build reproduces the ESP-DSP GCC internal segmentation fault in `dspi_conv_f32_ansi.c`, retain the invocation and diagnostic. Establish a reason beyond reproduction and obtain fresh authorization before any rerun.

> **File name** `TODO.md`<br>
> **Full path** `E:\Cody\worktrees\codi-standalone\TODO.md`<br>
> **Path relative to the repository root** `TODO.md`
