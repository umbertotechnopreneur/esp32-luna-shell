> **File name** `README.md`<br>
> **Full path** `E:\Cody\worktrees\codi-standalone\scripts\README.md`<br>
> **Path relative to the repository root** `scripts/README.md`

<img src="https://raw.githubusercontent.com/umbertotechnopreneur/VibeWare/main/Branding/vibeware-logo.png" alt="VibeWare floppy logo" width="72">

# Development console

Use `scripts/device.ps1` from PowerShell at the repository root for firmware,
simulators, generators and checks. The menu, `help` and `list` do not load
ESP-IDF, start a simulator or access serial hardware. Execution authorization is
defined in [AGENTS.md](../AGENTS.md).

## Firmware prerequisites on Windows and Ubuntu

Install a current PowerShell 7 (`pwsh`) release using Microsoft's instructions for [Windows](https://learn.microsoft.com/en-us/powershell/scripting/install/install-powershell-on-windows)
or [Ubuntu](https://learn.microsoft.com/en-us/powershell/scripting/install/install-ubuntu).
PowerShell is the prerequisite for starting the console itself.

Run the preflight from the checkout on either host.

```powershell
pwsh -NoProfile -File ./scripts/device.ps1 preflight
```

Preflight checks installed prerequisites and installs the missing ones in
sequence, including the pinned **ESP-IDF 6.0.2** toolchain for ESP32-S3 and its
**Python 3.13.x** environment. Installing missing tools requires Internet access.
Preflight stops at the first failed step and reports the step and cause. Earlier
successful steps stay installed, so rerun the same command after fixing the
failure. Preflight prepares the host outside the checkout. Verify the official
source and version of new imported dependencies before using them.
Firmware configuration, build and serial operations are separate console commands.

On Windows, preflight keeps an existing `E:\Espressif` installation. For a
new setup, it uses the system drive's `Espressif` directory, usually
`C:\Espressif`. It uses WinGet for missing Git and Python 3.13, then installs
the pinned SDK from Espressif's repository with its official tools utility.
Open a new terminal after WinGet changes the Windows PATH.

On Ubuntu booted from USB, keep the checkout and tools on writable Linux storage
with space-free paths, such as `~/src/esp32-luna-shell`. Preflight can prompt
for `sudo` to install missing Ubuntu packages. It keeps the default SDK and
tools under `~/.local/share/luna-shell/esp-idf/`. Subsequent console commands
can use that installation directly. If Ubuntu has no usable Python 3.13 package,
preflight can compile the verified CPython 3.13.18 source into the user's home
directory. It adds the current account to `dialout` when needed and reports
when a new login is required for USB access. If you already have an ESP-IDF 6.0.2 EIM
installation, you can activate it in Bash before starting `pwsh`. See
[Espressif's activation instructions](https://docs.espressif.com/projects/esp-idf/en/v6.0.2/esp32s3/get-started/linux-macos-start-project.html#activate-the-environment).

For a custom installation on either host, pass `-IdfPath`, `-ToolsPath` and
`-PythonExe` or set the corresponding `LUNASHELL_IDF_*` overrides. The
[toolchain guide](../docs/bsp/toolchain-and-profiles.md#selected-toolchain-and-framework)
lists the exact names.

## Choose an operation

```powershell
.\scripts\device.ps1 help
.\scripts\device.ps1 list
.\scripts\device.ps1 build -Jobs 8
.\scripts\device.ps1 build -BuildMode Release -Jobs 8
.\scripts\device.ps1 flash -Port COM10 -BuildMode Release -Jobs 8
.\scripts\device.ps1 simulator
.\scripts\device.ps1 simulator -StudioCase P04 -StudioCapture
.\scripts\device.ps1 check -Check cody-native
.\scripts\device.ps1 generate -Generator cody-rig
.\scripts\device.ps1 size -SizeOutputFormat json2
.\scripts\device.ps1 endurance-read -Port COM10
.\scripts\device.ps1 clean-artifacts
```

These are command examples, not permission to execute them. Each invocation
defaults to `Debug` and `cody-companion`. Select `-BuildMode Release` on each
corresponding command; the menu keeps a selection for its session.
`-BoardConfig` owns its profile and cannot combine with `-Profile`/`-Feature`.
Read [toolchain and profiles](../docs/bsp/toolchain-and-profiles.md) for composition,
configuration guards and dependency-lock review. Confirm device identity and
port before authorized serial operations.

Physical board selection is independent of the interface, feature and build mode.
The default remains `waveshare-esp32s3-touch-amoled-1.75` (GPS, 16 MB).
Select the enclosed 32 MB board explicitly with
`-Board waveshare-esp32s3-touch-amoled-1.75c` on **every** configure/build/flash
command. Its generated configuration and build directory are isolated by the
`-1.75c` suffix; the old board's build state is not reused.

```powershell
.\scripts\device.ps1 set-target -Board waveshare-esp32s3-touch-amoled-1.75c -Profile cody-companion -Feature wake-word -BuildMode Debug
.\scripts\device.ps1 flash -Board waveshare-esp32s3-touch-amoled-1.75c -Profile cody-companion -Feature wake-word -BuildMode Debug -Port COM8 -Jobs 8
```

On Ubuntu, use the same selectors after preflight. Plug in Cody and
use `ports` to identify its path. Prefer the device's `/dev/serial/by-id/` alias
when available and replace `/dev/ttyACM0` below with the selected path. A USB
serial bridge may appear as `/dev/ttyUSB0`. Sign out and back in if preflight
reports that the current session lacks `dialout`. Close any monitor using the
port before flashing. See the
[ESP-IDF serial permissions guide](https://docs.espressif.com/projects/esp-idf/en/v6.0.2/esp32s3/get-started/linux-macos-start-project.html#permission-denied-issue).

```bash
pwsh -NoProfile -File ./scripts/device.ps1 ports
pwsh -NoProfile -File ./scripts/device.ps1 set-target -Board waveshare-esp32s3-touch-amoled-1.75c -Profile cody-companion -Feature wake-word -BuildMode Debug
pwsh -NoProfile -File ./scripts/device.ps1 build -Board waveshare-esp32s3-touch-amoled-1.75c -Profile cody-companion -Feature wake-word -BuildMode Debug -Jobs 8
pwsh -NoProfile -File ./scripts/device.ps1 flash -Board waveshare-esp32s3-touch-amoled-1.75c -Profile cody-companion -Feature wake-word -BuildMode Debug -Port /dev/ttyACM0 -Jobs 8
```

Use `build` when you want binaries alone. `flash` includes the build step.
Linux uses a `-linux` suffix for default build and generated configuration
paths, keeping Windows CMake state separate. Use separate custom `-BuildDir`
paths for each host too.

Both 1.75C OTA slots and the optional Sophia model fit entirely below `0x1000000`
(16 MiB), within the firmware's 24-bit flash cache mapping range. The upper
16 MiB, starting at `0x1000000`, are reserved for LittleFS files and resources.

The 1.75C uses its own reset/MCLK wiring and IMU INT1 wake output.
Its PMU owner verifies the DCDC1/ALDO1 rails and uses the vendor's 4.10 V
charge target. SD, GNSS, PCF85063 RTC and TCA9554 acquisition are unavailable on
this board. System time can synchronize over SNTP without an external RTC.
The `tts-sd`, distance and Leg Edition compositions are rejected on 1.75C.
The shared BSP keeps Cody/display-only rendering native, without LVGL.
Physical acceptance is tracked in [TODO.md](../TODO.md); a build or flash does
not establish display, touch, audio, battery or wake behavior.

The `cody-companion` profile now builds a native device panel with counters,
connection/pairing controls and options. Its default `-Feature none` omits the
character renderer, character boot audio, microphone capture, Sophia and activity
models; speaker notifications remain enabled. IMU orientation and the existing
power, radio and storage owners remain available.

`-Feature wake-word` enables the dual microphones, ESP-SR and Sophia model for
software-standby wake. The separate Codex voice-input flow is disabled in this
configuration. This feature retains continuous standby listening and its
software-standby power cost. Use the same explicit feature selection for
configuration, build, flash and size. Cody's TTS and activity-classification
compositions are rejected on this branch.

```powershell
.\scripts\device.ps1 set-target -Profile cody-companion -Feature wake-word -BuildMode Release
.\scripts\device.ps1 build -Profile cody-companion -Feature wake-word -BuildMode Release -Jobs 8
.\scripts\device.ps1 flash -Profile cody-companion -Feature wake-word -BuildMode Release -Port COM10 -Jobs 8
.\scripts\device.ps1 size -Profile cody-companion -Feature wake-word -BuildMode Release -SizeOutputFormat json2
```

The first `set-target` prepares that mode's isolated build with the reviewed
canonical dependency lock. Repeat it when the public CLI requests configuration;
ordinary subsequent builds are incremental. `endurance-read` does not need these
profile selectors because it reads the connected firmware's canonical record.

Use `list` for current check and generator identifiers. Additional arguments
are literal string values, never shell code:

```powershell
.\scripts\device.ps1 check -Check cody-alpha -ToolArguments @('--previews')
.\scripts\device.ps1 check -Check changed-secrets -ToolArguments @('--base-ref=origin/main')
.\scripts\device.ps1 simulator-luna -ToolArguments @('--screen', 'battery', '--capture', 'battery.png')
```

The secret check with `--base-ref` includes local checkpoints without fetching;
without that option it inspects dirty/untracked files only. Menu arguments use
a JSON array of strings. CLI errors propagate to the caller; the menu retains
the failed result before offering another operation.

## Simulator and CCP

Use `simulator` to interact with the native firmware UI. Press F12 to capture a live frame. Use `simulator -StudioCase P04 -StudioCapture` for a controlled native capture of Display settings. [Native runtime preparation and controls](../cody-device/simulator/windows/README.md#use-the-simulator)

With an external Companion plugin selected through `CODY_CCP_PLUGIN_ROOT`, `simulator-preview -Ccp` opens the legacy CCP panel and loopback CCP1 endpoint
at `127.0.0.1:42117`. Discovery includes it only through explicit
`include_simulator:true`; the default targets physical devices. Host network,
pairing and activity remain labelled `SIMULATED` and do not reproduce every
native onboarding gesture. Protected state survives transient cleanup in
`artifacts/cody-simulator-state/` on Windows and
`artifacts/cody-simulator-state-linux/` on Linux.

See the [simulator guide](../cody-device/simulator/windows/README.md) for preview controls and the [CCP specification](../docs/cody/protocol/CCP1.md) for Companion protocol details.

## Optional speech assets

Ordinary firmware leaves TTS disabled. `-Feature tts-sd` selects English,
Italian, Mandarin and Cantonese on microSD; `-Feature tts-flash` embeds English.
Both remain available for `full` with isolated configuration, build output and
dependencies. The Cody `-Feature wake-word` configuration combines Sophia,
English flash speech and voice capture for handoff to the paired PC.

`tts-sd` enables the diagnostic `CONFIG_LUNASHELL_TTS_BOOT_TEST_ITALIAN`: after
mandatory startup, it queues one fixed Italian phrase dated 5 October 2026.
`tts-flash` starts silently; the diagnostic flag can be disabled separately.
Synthesis uses core 0 and Cody/LVGL rendering uses core 1. Scenes do not request
speech automatically. The boot diagnostic requires a verified SD package,
active power and nonzero saved volume; it bypasses clock/quiet-hours policy.

The explicit `tts-assets` generator requires `-ToolArguments @('--backend', 'sd')`
or `@('--backend', 'flash')`. It writes under `artifacts/`, never prepares a
physical card or flashes firmware, and ordinary builds do not invoke it.
See [TTS](../docs/bsp/services/text-to-speech.md) for API, packages, memory and
outstanding evidence.

## Serial capture and stored logs

```powershell
.\scripts\device.ps1 capture -Port COM10 -DurationSeconds 45 -ResetBeforeCapture -OutputPath artifacts/serial/boot.log
.\scripts\device.ps1 sd-log -Port COM10 -StoredLog current
.\scripts\device.ps1 sd-log -Port COM10 -StoredLog previous
```

`-ResetBeforeCapture` explicitly requests a reset. Stored-log download does not
reset or format: it requires current firmware, an awake device and mounted SD.
Close other monitors first. The default download path is
`artifacts/serial/sd-log-<name>.log`; verified blocks precede replacement of the
local file. `-WaitSeconds` bounds each USB response.
[Storage and logging](../docs/bsp/services/storage-and-logging.md) owns the protocol.

`endurance-read` reads one CRC-checked canonical battery journal projection in
Debug or Release, independent of INFO log output and SD availability. It writes
`artifacts/serial/endurance.json` and its 128-byte `.wire` evidence. It never
resets, flashes, samples sensors or writes device storage. A recorder failure
returns a command error after retaining the verified JSON for inspection;
`source_current=false` is valid when USB powers the device. Use `-OutputPath`
for another artifact destination and `-WaitSeconds` for the response deadline.
The firmware must include the explicit reader; see
[battery runtime recording](../docs/bsp/services/power-management.md#battery-only-runtime-recording).

## Private relay through Aspire

The `relay` command runs the Aspire CLI from the separate private `cody-cloud`
solution directory. `aspire.config.json` selects the AppHost, which defines
the existing Azure target and its service configuration.
Select **Private relay** in the menu or use the same public CLI.

```powershell
./scripts/device.ps1 relay -RelayOperation status -RelayConfig '<private deployment JSON>'
./scripts/device.ps1 relay -RelayOperation deploy -RelayConfig '<private deployment JSON>'
./scripts/device.ps1 relay -RelayOperation expose -RelayConfig '<private deployment JSON>'
./scripts/device.ps1 relay -RelayOperation check -RelayConfig '<private deployment JSON>'
```

Use `-RelayRoot` if the private checkout is not a sibling directory. The private
example config supplies the target fields. `deploy` runs `aspire deploy` once
through the existing AppHost to build and release current source from Windows.
The separate azd operations remain available for existing operator workflows.

Every Azure transition runs on one configured deployment host under a named
mutex. The command closes ingress, deactivates old revisions and waits until
their replica lists are empty before starting a replacement. The script
enforces this precondition for Aspire and the separate azd operations. Successful deploys
leave ingress closed. `expose` selects the healthy revision and enables the
approved HTTPS hostname. `close` restricts ingress to the Azure environment.
An explicit
`recover -RelayRevision <existing-name>` stops current writers before activating
the selected revision and keeps external ingress closed.

The relay command writes console output without a persistent operation log in
this public repository. Tool failures retain their nonzero status. Generated
build files use a private per-operation directory and are removed at exit.
Verify the official source and version of new external build inputs before use.
The release workflow and actual Azure runtime and SMB behavior still need
acceptance. An HTTP check requires separate authorization and reports its
execution host. [Remote integration](../docs/cody/runtime.md#remote-connections)

## PDF authoring

For a current screen atlas, capture the supported cases in native Studio and export the captured frames. Missing entries keep their reason in the export. [Native atlas export](../cody-device/simulator/windows/studio.md#generate-and-export-an-atlas)

The older editorial documents have their own authoring command.

```powershell
.\scripts\device.ps1 generate -Generator cody-current-docs -PythonExecutable '<installed-python>' -ToolArguments @('--pdftoppm', '<installed-pdftoppm>')
```

`cody-current-docs` authors all five maintained Cody PDFs from the current
reference content, including the one-page navigation map and four-page A5
quickstart. It copies each final PDF byte for byte to the configured Obsidian
atlas directory and renders pages with the selected existing Poppler executable.
Review images stay temporarily under `artifacts/docs/current/`; remove them after
handoff. The current generator authors the maintained set directly.

The historical `cody-navigation-review` generator combines Python-drawn dashboard and setup illustrations with native question presenters. Its output under `artifacts/docs/navigation-review/` preserves the editorial route references. Use Studio's native atlas for current visual comparisons.

Maintain the current behavior in the PDF body and keep code history in Git.
When needed, the final register preserves the dates, page and screen IDs, and
evidence for errata, addenda and security corrections. See [AGENTS.md](../AGENTS.md).
The pairing flyer remains exactly four A5 pages with current instructions;
it has no appended register or technical appendix. Current source references,
retained correction evidence and design artwork have separate roles. Private
cloud implementation belongs in a separate private service repository. Its PDF
overview describes one ASP.NET Core service instance with bounded JSON state,
cookie protection keys and bounded operational logs on an OS-mounted SMB/Samba
share. The OS handles mount authentication outside the repository; storage uses
no Azure SDK or provider API. Local `.env.local` is configuration only; relay
persistence has no local fallback. Normal Aspire AppHost orchestration and its
dashboard remain enabled. Ordinary local tooling, temporary files and dashboard
telemetry storage are permitted. OpenTelemetry feeds the dashboard or a
configured OTLP endpoint; bounded service logs persist on the share. Mount locking,
durable flush, atomic replacement and disconnect/crash recovery require native
Windows and Linux validation. Mount, TLS and owner identity-provider configuration
remain pending. This overview does not establish builds, deployment, Dot
integration or firmware support.

## Host tools and output ownership

`-PythonExecutable` chooses host Python; `-PythonExe` chooses ESP-IDF Python.
Host discovery prefers `artifacts/python/simulator/Scripts/python.exe`, then
PATH. Cody's host tools require Pillow and PyYAML. Interactive windows also require Tk and Pillow ImageTk. [Native prerequisites on Windows and Linux](../cody-device/simulator/windows/README.md#host-requirements) `package-simulator` explicitly prepares/packages Luna; Cody runs from source.

| Path | Responsibility |
| --- | --- |
| `device.ps1` | Public dispatcher |
| `commands/` | Firmware, menu, packaging and banner maintenance |
| `common/` | Shared routing, console/help, artifact policy and source contracts |
| `generators/` | Authored-resource transformations |
| `checks/`, `tests/` | Explicit runners and native fixtures |

CMake may invoke internal generator/check inputs; manual operations use the
dispatcher. Bundled MenuManager has no runtime dependency on `E:\tools`.

Disposable output belongs under this checkout's `artifacts/`, including explicit
`-BuildDir`, `-LogPath`, `-OutputPath` and `-SizeOutputFile`. Relative public paths
resolve from the checkout; simple Python capture names go to `artifacts/simulator/`.
Build, flash, combo and recovery retain generated artifacts. Cleanup is manual:
only an explicitly requested `clean-artifacts` removes eligible transient logs,
serial captures, reports, check output and temporary files.
It preserves firmware builds, locks, board configuration/overlays, Python caches
and the entire `artifacts/simulator/` and `artifacts/docs/` trees. Saved scenarios,
baselines, notes and referenced captures are durable user data; remove unwanted
simulator files explicitly. `fullclean` affects only the selected firmware build.
Cody's interactive window releases the build writer after preparation, allowing
new native builds while it remains open. Its session and output paths stay
reserved; cleanup requires closing the window. Other operations retain the
writer lock. Cleanup bounds targets and rejects reparse points.
Loaded native builds use verified immutable copies under
`artifacts/simulator/runtime-libraries/`, deduplicated by driver and library hash.
These copies survive rebuilds and manual general cleanup; remove unused
generations explicitly after closing all simulator processes.

Tool discovery exposes public `verify_*` and `generate_*` entrypoints plus the
explicitly registered standalone tools. Import-only helpers are not commands.

Versioned `assets/**/generated` and downloaded `managed_components/` are inputs.
Default outputs are `artifacts/logs/<action>.log`, `artifacts/serial/capture.log`
and `artifacts/reports/size.<format>`.

---

**VibeWare** · Created by Umberto Giacobbi · [Cody on GitHub](https://github.com/umbertotechnopreneur/esp32-luna-shell) · [VibeWare](https://github.com/umbertotechnopreneur/VibeWare)

> **File name** `README.md`<br>
> **Full path** `E:\Cody\worktrees\codi-standalone\scripts\README.md`<br>
> **Path relative to the repository root** `scripts/README.md`
