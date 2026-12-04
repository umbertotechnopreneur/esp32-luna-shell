> **File name** `studio.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\cody-device\simulator\windows\studio.md`<br>
> **Path relative to the repository root** `cody-device/simulator/windows/studio.md`

[Desktop simulators](README.md) / Controlled Studio

# Controlled Cody Studio

Studio opens a catalog screen with repeatable simulated inputs. Use it to
inspect a screen, save a capture or compare a change with a baseline. Use
[Live Codex](#live-codex-on-windows) for real Codex data.

## Open or capture a screen

From PowerShell 7 at the repository root, prepare the native runtime after a
source change, then open a case. `P04` opens Display settings. `S15` opens the
provisioning error case. Use `-StudioCapture` for a file instead of a window.

```powershell
./scripts/device.ps1 generate -Generator cody-simulator-graphics -ToolArguments '--device-runtime'
./scripts/device.ps1 simulator -StudioCase P04
./scripts/device.ps1 simulator -StudioCase P04 -StudioCapture
```

`-StudioCase`, `-StudioScenario` and `-StudioCapture` select the native
runner. Legacy options such as `-Screen`, `-AtMs` and `-OutputPath` belong to
the [preview tool](preview.md). After a rebuild, reopen Studio to load the new
library. You can also open a separate Studio session from the live window's
**Simulator** menu.

The window provides catalog search/availability filters, synthetic battery,
network, civil clock, settings and case-specific page/service inputs, scenario
load/save, a proportional
native frame, explicit baseline preservation, side-by-side/overlay/pixel
difference and capture-specific human reviews. Changed and Needs review filters
cover captures loaded in the current session; availability filters include the
declared profile-conditional and not-applicable states. The chosen preserved
baseline is restored on reopening; if it is unavailable, its reference is kept
until an explicit replacement or clearing and the error remains visible.
Expanders persist independently of native state; Catalog and Inspector can
collapse on smaller windows. If `artifacts/simulator/studio/ui-state.json` is
unreadable or invalid, Studio uses temporary host preferences and shows a
persistent warning with the original error. Automatic saves, baseline selection
and closing the window cannot replace that file. A file that becomes unreadable
after startup also blocks saving. Only a genuinely absent file enables first-use
defaults; missing optional fields in a valid file keep their normal defaults.

To recover, close Studio, explicitly repair or move the preference file, then
reopen Studio. Repairing or removing it while the window is open does not unlock
that session. No automatic reset, deletion or repair is performed. Saved capture
and baseline files are separate and remain intact. Failed writes retain their
original error and may leave a unique `.tmp` artifact for manual inspection.

Source actions resolve the current definition in
the checkout and report missing or ambiguous matches. Routes show declared
origins, destinations, events, conditions and source evidence; opening a
destination and replaying a route are distinct actions. The native
coverage check exercises 42 declared touch/swipe contracts: 20 Settings and
confirmation-return routes, nine About routes, ten adjacent guide transitions
S17–S22 and three Bluetooth/saved-PC returns. These describe the declared model, not a complete navigation extraction.
S19 requires the compiled wake-word profile. QR pages first receive a central
tap to reveal controls and retire that intermediate frame, before the guide
arrow or About swipe. The destination frame and route receipt retire together;
other declared paths remain source analysis.

## Live Codex on Windows

The live picker shows account limits, the weekly reset and today's tokens,
alongside the selected chat's Context, command, active tools and Cody now.
Open the **Combined** view from the Codex chat you want to inspect.

```powershell
./scripts/device.ps1 simulator -LiveCodex -LiveCodexSource Combined -StudioCase W03
```

| Source | What you see |
| --- | --- |
| **Combined** | Plugin connection, Context and activity from your selected chat, and current account limits and daily tokens. Studio asks the signed-in Codex account for missing account figures at most once a minute. |
| **Plugin** | What the running plugin reports. Choose **C07** for the command, **C05** for active tools or **C08** for Cody now. |
| **Session** | Measurements from the selected chat's local journal. Use `-LiveCodexThread $threadId` with Session or Combined to choose a chat explicitly. |

For Plugin mode, [review the CCP hooks](../../../cody-desktop/plugins/cody-codex-plugin/README.md#install-and-review-hooks)
in Codex and send a message in the chat you want Cody to follow. Review any
hook Codex marks **modified** in its `/hooks` menu.

Context needs a fresh measurement and a known context limit. After compaction,
Combined waits for a new measurement from the matching chat and turn. Chat
activity and Context expire after 120 seconds. Limits expire after 90 seconds
or at reset, whichever comes first. Today's tokens expire after 90 seconds
or at midnight UTC. A reported zero stays visible while current.

The window and capture manifest show the source and age of account figures.
Recognized shell actions can show their command and public arguments. Dynamic
or multi-command scripts show the tool name. Desktop image previews are
available in the labeled `cody-codex-replay` fixture.

Press **F12** to save the visible frame. To save all seven live picker pages
from one observation, use `-StudioCase All -StudioCapture`. The PNGs and
their freshness manifest go under `artifacts/simulator/studio/live-codex/`.
The capture succeeds when at least one selected page has current data.

### Check Credits and pinned Context

Run the live Counter check from a Codex chat with the plugin connected.

```powershell
./scripts/device.ps1 check -Check cody-connection-navigation -ToolArguments '--live-counters'
```

This check uses the native controls to browse Weekly limit reset, Context and
Model, then advances through **Counters** to Credits when Codex reports a balance
or vouchers. The simulator disconnects and reconnects its own feed while Context
stays pinned. The plugin stays running. The evidence folder includes frames
before, during and after the interruption, plus a receipt identifying the
plugin link and the selected chat's journal as separate sources.

For a repeatable countdown and quota expiry without a live account, use
`./scripts/device.ps1 check -Check cody-quota-expiry`.

## Animation and audio

Interactive Windows playback uses the firmware's C/C++ audio owner, mixer, eSpeak
NG synthesis engine and embedded English voice data. Cody's audio calls reach the
native WinMM output through the host codec adapter. Sounds, volume, quiet hours
and cancellation use the firmware policy. The current Windows build uses the
English flash speech profile.

Run the Read aloud journey with `./scripts/device.ps1 check -Check
cody-connection-navigation -ToolArguments '--test-voice'` to observe the native
speech state and the PCM delivered to the host codec boundary. Use
`--test-voice-host-output` to run the same journey through WinMM with an active
Windows playback device. The first run captures the actual firmware audio in a
WAV file when it fits in the probe buffer.

Run `./scripts/device.ps1 check -Check cody-connection-navigation
-ToolArguments '--event-playback'` to replay PC READY, an incoming notice and a
timed-out PC connection with Wi-Fi still up. The same native journey runs once
with a PCM probe to save one WAV per event and once through Windows playback.

Animation provides play, pause, step, speed and keyframe seek for S01 Branding
and S02 Birth. Source sampling uses frame boundaries from the compiled native
renderer; the display-worker mode also runs the real startup animation worker
in an isolated process. Backward seeks restart that isolated scenario. Worker
captures retain both the requested instant and the actual completed-frame time;
they do not claim deterministic replay of all services, network, audio or timers.
Playback speed is limited by preparation throughput.

**Boot replay** opens a separate live runtime for S01 or S02, with a progressing
monotonic clock and a dedicated simulated settings store. It uses the firmware
audio owner, source PCM clips, Sounds and volume policy, and the native host
ALSA/WinMM backend. The host voice input is explicitly unavailable and stopped.
This is a returning-device replay, not an actual first-boot sequence. The UI
shows each cue outcome; backend initialization and a completed cue do not prove
that sound was audible through the PC speakers. Pause stops the live process;
restarting begins again. Its live frames are previews, not captures or baselines.
To listen, open S01 or S02, expand Animation, enable Sounds and choose a volume
in Scenario, then press Boot replay. Turn Sounds off before Apply and capture
or before using the capture timeline.
Static and isolated captures do not open the host audio device or emit sound.
**Audition cue** selects one of 41 authored firmware sounds (34 event and seven
Pet cues), using the current unsaved Sounds, volume and civil-clock/quiet-hours
inputs. It starts an independent native process with its own settings owner and
a naturally advancing audio clock. Its display remains parked so no unrelated
boot or navigation cue enters the audition. Stop cue and closing Studio reap
that child. Actual admission, suppression, completion and original errors are
shown as text. Audition does not create a capture, synthesize an event or prove
that a route triggered its sound; the interactive frame, NVS, pending form,
baseline and review remain unchanged. To hear a cue, enable Sounds, select the
volume and press Audition cue without applying the static capture form.
The normal firmware output mixer uses 22050 Hz; authored clips keep their source
formats and pass through the same native conversion as device playback.
Up to 40 recent thumbnails are displayed; capture artifacts remain available.
All device pixels come from native C/C++.

## Supported destinations and limits

The extended native contracts cover Settings pages and children, quiet-hours
summary/editor, confirmation pages, first-run/connection choices, five About
pages, diagnostics, the Device counter and all six Codex browser destinations.
Only confirmation views are prepared; no restart or reset is executed. Browser
pages use the production presenter with synthetic query inputs. For C06, the atlas selects the populated variant with three read-only question previews. The default scenario exercises a source without question-list support. In both variants, **Notifications** opens the separate flow for reading the full question and sending a reply. Remaining pages retain their individual availability reasons. Retired, retained and planned entries
are classified separately as not applicable. Source-catalog counts include
families and historical identities, not only unique active device screens.
S06 opens the full native offline recovery screen directly with a simulated Wi-Fi
disconnection. The character and title have separate areas. This fixture covers
the resulting screen. A real Wi-Fi timeout and the transition into recovery
require a separate exercise. Project QR and guide captions retain their authored initial
viewport and any source layout limitations; acquisition alone is not approval.

To watch Cody greet a paired PC, use `./scripts/device.ps1 generate -Generator cody-pc-connection-replay` with a current native build. The replay starts on **Waiting for PC** with Wi-Fi connected. It supplies a simulated PC confirmation to the same running session and saves the frames through the return to the normal screen. The PNG files and their capture times are under `artifacts/simulator/pc-connection-replay/`.

Open **Preferences** (P01), **Device & help** (P02) and **Extras** (P03) to inspect
their centered headings and settings rows. **Notifications** (N01) also has a centered heading.
Its `populated` scenario supplies PC notices to the native list.
The `empty` scenario confirms both sources are empty and puts Cody in the
center. The default scenario shows what happens when inbox data is unavailable.

Run `./scripts/device.ps1 generate -Generator cody-notification-replay` with
a current native build to follow one notice from Home to its detail and back. The host
delivers **Sketch is ready** from **Design notes**. Cody reacts (N12), and one
tap on Cody opens the same notice (N02). Back returns to Home and leaves the
notice unread. Mark as read remains a separate action.
The generator uses FFmpeg from PATH to save a silent MP4 under
`artifacts/simulator/notification-replay/`. A ring marks the recorded touch
position in the video. The original frames and their native notice identities
are saved alongside it.
Open N12 or N02 in Studio to inspect either screen on its own.

Run `./scripts/device.ps1 check -Check cody-connection-navigation -ToolArguments '--notification-quiet-audio'`
to exercise the same notice with the real native audio owner inside and outside
quiet hours. The test sink measures PCM without playing sound through the PC.

S05 opens the saved-network reconnect screen while Cody looks for the PC. H04 opens the actual blank standby surface. Select `atlas-v1:35B` to see Home restored after a software wake. H09 uses the experimental WhatsApp setup presenter and a local demonstration QR. V04 and `ui-v1:voice-failed` show the two final dictation outcomes, confirmed by the PC or rejected by the PC. H03 shows the active globe above its local calendar and time.

Open **BOOT menu** (H02) to inspect Settings, Notifications, Counters, About and Codex. In Settings,
**Third party** (P22) shows component notices from the compiled profile.
**Model prices** (P23) demonstrates the state shown when the price service is
unavailable. Both Settings cases use Extras as their parent.

Statistics now includes Today, Last seven days, Token history, Credits, Account
and Context with explicit typed source observations. Validity masks distinguish
missing buckets from measured zero, and source age follows the native lease and
aging rules. Eight daily samples and 96 chronological quarter-hour samples are
editable as JSON integer arrays in Scenario. Array capacities, integer ranges
and printable captions are validated before the native request; no truncation
or padding repairs an invalid input. Voucher expiry dates remain unavailable.

Wi-Fi and pairing views use fixed synthetic scan, credential-entry, progress,
QR and saved-PC fixtures. Opening them starts no radio or credential operation.
Their declared input and route limits remain attached to each capture. Audio
uses the actual host-profile availability and errors; unavailable microphones
or playback observations are not replaced with PC measurements. Memory uses
the original isolated C++ diagnostic presenter, with unavailable heap data and
a graphical Back control whose input/navigation is not replayed.

An inventory family can refer to several distinct source states. Its primary
ID remains an unambiguous direct-entry alias; secondary members retain their
qualified source key and show the same document ID with `(family)`. For example,
`S08` opens Networks, while `ui-v1:wifi-scan-unavailable` opens its unavailable
scan member. Both keep their distinct capture/scenario identities and the
explicit family link in the atlas and PDF.

## Generate and export an atlas

The Atlas expander runs the pilot, all supported contracts or the currently
filtered catalog in a separate process with a separate native library and NVS.
Generate atlas reports progress and each captured, failed, unsupported or
not-applicable case. Cancel stops that child and retains the last published
atlas. Neither generation nor publication prepares the interactive scenario,
selects a different current frame, writes its settings or changes the chosen
baseline. Published captures appear as thumbnails; click one explicitly to
inspect or compare it. Each generation reruns its entire selection.

Automatic regeneration is opt-in for each window. It watches only the native
build manifest and library, validates the complete source/binary provenance,
and starts after a newly validated build. Atlas output cannot retrigger it.
An outdated build is rejected rather than rebuilt implicitly. Failed,
cancelled or stale jobs leave the previous valid publication intact. Historical
results keep their build identity and do not establish current-source coverage.

Export PDF uses the same validated, immutable atlas manifest as the window.
It includes the original inventory document revision and mapped IDs, stable
source identities, variants, rendering modes, source functions and reasons for
absent captures. The selected-suite count and complete source-catalog count
remain separate; neither is an assertion of physical acceptance. Exports and
intermediate artifacts stay under `artifacts/`. The [native atlas standard](../../../docs/cody/native-atlas-standard.md) specifies the three-screen layout, evidence and on-request annotation films. The documented Obsidian mirror is a separate delivery step.

```powershell
pwsh -NoProfile -Command '& ./scripts/device.ps1 generate -Generator cody-studio-atlas -ToolArguments @("--suite","supported")'
pwsh -NoProfile -Command '& ./scripts/device.ps1 generate -Generator cody-studio-atlas -ToolArguments @("--case","P04","--case","S15")'
pwsh -NoProfile -File ./scripts/device.ps1 generate -Generator cody-native-screen-atlas -ToolArguments '--render'
pwsh -NoProfile -Command '& ./scripts/device.ps1 check -Check cody-studio -ToolArguments @("--atlas","--atlas-pdf")'
```

The PDF generator defaults to the published atlas; `--manifest` selects a
retained result and `--output` selects a new PDF beneath `artifacts/`.
`--render` additionally produces retained PNG previews of every page for visual
review, using Poppler. Each export and preview prefix is unique.
PDF export loads ReportLab only when requested; ordinary Studio capture does
not require it. The PDF verification suite additionally uses pypdf and
Poppler to inspect extracted content, native image bytes and rendered pages.
Select an existing interpreter containing these packages with
`-PythonExecutable <python>` when the default host interpreter lacks them.
The phase-F Tk check runs in its own native process, so `--ui` and `--atlas-ui`
can be combined without attempting to reinitialize process-global audio owners.
Use `--suite all` to retain explicit absences for every source-catalog entry.
The suite exposes only declared native contracts, not an inferred complete
navigation graph. Windows and physical Cody remain separate acceptance gates.

## Scenarios, baselines and reviews

Saving scenarios and reviews writes under `artifacts/simulator/studio/`.
Scenario saves refuse replacement; captures and baseline copies use unique
directories and never overwrite existing evidence. A comparison requires the
same target, canonical scenario revision, variant, geometry, rendering mode,
fixed native dependencies, capture instant, worker-requested instant and navigation provenance. The full
route chain is recorded from the last direct preparation; a direct capture and
a route capture do not imply the same animation state. Historical route captures
without that chain remain readable but are not comparable. Acquisition, pixel difference and human review are independent;
changed pixels do not declare an error. Previously saved baselines are accepted
with their historical build hashes and source identity, including after a source
file is moved. Their scenario must still satisfy the current catalog schema;
historical schema versioning and independent validation of retired route contracts remain open.

## Replay and time contracts

Replay a saved scenario or capture without a window using the same runner:

```powershell
pwsh -NoProfile -File ./scripts/device.ps1 simulator -StudioScenario artifacts/simulator/studio/my-case.json -StudioCapture
pwsh -NoProfile -File ./scripts/device.ps1 simulator -StudioCase P04 -StudioCapture
```

The default time contract is a **settled static sample at t=0**: monotonic time
freezes before bootstrap and civil time comes from the scenario. S01 and S02
also support source-animation samples and an isolated display-worker replay;
neither establishes a controlled schedule for unrelated worker threads. The
display owner prepares each destination and its caller/return context before rendering.
Only orientation 0/180 is supported by this host profile. The capture is the
logical raster before hardware panel rotation; auto rotation has no simulated
gravity observation. No arbitrary delay or post-capture route query assigns
identity. General worker replay remains deferred under `CODY-NEXT-06`. The inventory is **Cody
screen map and static inventory**, 14 November 2026, baseline `e971b313` plus
local changes; its SHA-256 and repository-relative artifact location are in
`studio_catalog.json`. Its inventory section contains 100 document-local IDs,
verified separately from the wider source catalog and native acquisition coverage.
Declared links describe the document model. No physical acceptance
is claimed.

## Verification scope

Run checks from the repository root. The [working agreements](../../../AGENTS.md)
cover authorization. See [done.md](../../../done.md) for recorded evidence and
[TODO.md](../../../TODO.md) for open checks.

```powershell
./scripts/device.ps1 check -Check cody-studio
./scripts/device.ps1 check -Check cody-studio -ToolArguments '--native'
./scripts/device.ps1 check -Check cody-studio -ToolArguments '--pilot'
./scripts/device.ps1 check -Check cody-studio -ToolArguments '--phase-e'
./scripts/device.ps1 check -Check cody-studio -ToolArguments '--host-audio'
./scripts/device.ps1 check -Check cody-studio -ToolArguments @('--coverage','--statistics','--audio-cues')
```

Xvfb provides a display for the Tk window on a headless Linux host.

```bash
xvfb-run -a -s '-screen 0 1920x1200x24' pwsh -NoProfile -File ./scripts/device.ps1 check -Check cody-studio -ToolArguments '--ui'
xvfb-run -a -s '-screen 0 1920x1200x24' pwsh -NoProfile -Command '& ./scripts/device.ps1 check -Check cody-studio -ToolArguments @("--ui","--atlas-ui","--audio-cues-ui","--statistics-ui")'
```

The window checks cover input bounds, scenario save and load, baseline
preservation and recovery, capture history, notes, focus, filters and resizing.
They verify Studio on the host. Use the device to assess physical behavior.

The default suite checks contracts without loading the native library. Its
`--native` extension runs two fresh processes/settings stores and compares
exact RGB pixels plus same-frame identity; it does not establish device parity.
The `--pilot` extension captures every pilot case twice in fresh processes,
compares exact pixels/receipts, and exercises forward/reverse case order plus
error/recovery and changed C04 scopes in a shared native session. It rejects
invalid inputs and stale build provenance, preserves baseline bytes and writes
a labelled contact sheet only when every case succeeds. The pilot covers S01,
S02, S17, P01, P04, P12, W02, W04, S15 and C04. Nine use the full runtime.
C04 uses a native presenter with a synthetic query, and S15 uses a simulated
provisioning error. Use route replay to check navigation separately.
The `--audio-cues` extension checks all 41 authored cues through native PCM,
including Sounds, quiet hours, volume and cancellation. `--audio-cues-ui`
exercises the real Tk audition controls in a fresh native process and verifies
that the interactive frame, settings, pending form and baseline are retained.
The `--statistics` extension checks visible data edits on all six statistics
pages, prior-case retirement and invalid native request rejection with an
unchanged completed frame. `--statistics-ui` exercises JSON array editing and
family identity in the real Tk/native window.
The `--phase-e` extension checks source-frame samples, controlled display-worker
replay, owner-dispatched settings and guide routes, atomic receipts, invalid
inputs, logical orientation, a pending external contact and live firmware PCM
with Sounds on and off. It does not claim that every concurrent touch
interleaving or every asynchronous worker was observed. `--host-audio` sends
the two intro cues and one authored Pet tap cue to the selected PC output and
may make audible sound.
Generated artifacts are retained. Cleanup remains manual and requires an
explicit request.

> **File name** `studio.md`<br>
> **Full path** `E:\Cody\esp32-luna-shell\cody-device\simulator\windows\studio.md`<br>
> **Path relative to the repository root** `cody-device/simulator/windows/studio.md`
