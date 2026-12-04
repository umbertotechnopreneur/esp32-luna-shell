# VBWR B
#
# Project: ESP32 Luna Shell
# Repository: https://github.com/umbertotechnopreneur/esp32-luna-shell
# Creator: Umberto Giacobbi | https://umbertogiacobbi.biz
#
# VibeWare: Human intent, AI execution, and plenty of tokens
# Manifesto: https://umbertogiacobbi.biz/vibeware/manifesto
#
# Modified with AI: OpenAI Codex; added VibeWare branding on 2026-10-10.
# Human guidance: Umberto Giacobbi; requested VibeWare branding.
#
# Copyright (c) 2026 Umberto Giacobbi
#
# VBWR E

# Read-only command discovery. Only the selected operation may load tools or touch hardware.

# No parameters: print categorized commands and current catalogs without running any operation.
# Throws if a repository tool catalog cannot be read.
function Show-DeviceHelp {
    Import-Module (Join-Path $PSScriptRoot 'MenuManager/MenuManager.psd1') -ErrorAction Stop
    $width = Resolve-MenuConsoleWidth -Minimum 48 -Maximum 120 -Fallback 100
    $firmware = Get-DeviceFirmwarePresentation
    $examplePort = if ($IsLinux) { '/dev/ttyACM0' } else { 'COM8' }

    Write-Host ''
    Write-Host ('  ' + ('═' * ($width - 4))) -ForegroundColor DarkCyan
    Write-Host '  🌙  CODY COMPANION / DEVICE CONSOLE' -ForegroundColor Cyan
    Write-DeviceHelpText -Text 'Simulators · Firmware · Device · Checks · Assets' -Width $width
    Write-Host ('  ' + ('═' * ($width - 4))) -ForegroundColor DarkCyan
    Write-DeviceHelpText -Text 'Usage: Device.ps1 <command> [options]' -Width $width -Indent '  '
    Write-DeviceHelpText -Text 'Examples use the script name only. From the scripts folder in PowerShell, run ./device.ps1.' -Width $width -Indent '  '

    Write-DeviceHelpSection -Title 'START HERE' -Icon '🧭' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1' -Description 'Open the interactive menu; select an operation or edit session settings.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 help' -Description 'Show this guide, with examples and command descriptions.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 list' -Description 'Show the same guide, including the current check/generator catalogs.' -Width $width

    Write-DeviceHelpSection -Title 'SIMULATORS AND PREVIEWS' -Icon '🖥️' -Width $width -Color Magenta
    Write-DeviceHelpSection -Title 'Interactive Cody and boot screens' -Icon '🤖' -Width $width -Color Magenta -Subsection
    Write-DeviceHelpEntry -Syntax 'Device.ps1 simulator' -Description 'Open Cody Studio using the native device runtime and the default simulated scenario.' -Detail 'The window renders the device C/C++ framebuffer; its Simulator menu edits simulated inputs.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 simulator -DeviceScenario <json>' -Description 'Open the native device runtime with an explicit simulated scenario.' -Detail 'Requires snapshot, settings_path, initial_brightness, panel_enabled and reset_reason in the JSON.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 simulator -StudioCase P04' -Description 'Open a pilot catalog destination directly in controlled native Cody Studio.' -Detail 'Accepts a pilot inventory ID or qualified source ID. Build separately with generate -Generator cody-simulator-graphics -ToolArguments --device-runtime; no implicit rebuild or preview fallback.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 simulator -StudioScenario <json> [-StudioCapture]' -Description 'Load a versioned Studio scenario; optionally capture without opening a window.' -Detail 'The pilot uses fixed native samples with explicit rendering modes. Outputs use unique paths under artifacts/simulator/studio.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 generate -Generator cody-studio-atlas -ToolArguments @("--suite","supported")' -Description 'Regenerate a selected Studio suite in an isolated native process.' -Detail 'Requires a current native build; progress, per-case outcomes and retained results stay under artifacts/simulator/studio/atlas.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 generate -Generator cody-native-screen-atlas -ToolArguments @("--manifest","<atlas.json>")' -Description 'Export a validated Studio atlas to an inventory-linked PDF.' -Detail 'Outputs remain under artifacts; missing captures retain their reasons. Studio also provides Generate, Cancel, automatic build updates and Export PDF.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 simulator -Ccp' -Description 'Open the legacy SIMULATED CCP1 preview and pairing panel on loopback.' -Detail 'This preview is separate from the native device runtime and uses a separate persistent identity.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 simulator -Ccp -ActivityPreview -AtMs 6500' -Description 'Open the shared native activity renderer with visibly synthetic project, branch and long-description metadata.' -Detail 'No pairing is required. Save one annotated native frame after AtMs (default 1000) under artifacts/simulator; the visible panel can replay phases and save more frames.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 simulator -Skin assets/characters/example.yaml' -Description 'Preview an explicitly selected character skin YAML.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 simulator -Screen boot-ready -Rotation 180' -Description 'Preview a boot stage in the selected display orientation.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 simulator -Screen greeting' -Description 'Open the greeting scene with visibly synthetic host stimuli.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 simulator -Screen question-flow -OutputPath artifacts/simulator/cody-questions.png' -Description 'Save a PNG of the synthetic question, review and PC approval routes. No pairing is required.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 boot-screens' -Description 'Save sleeping, waking and ready PNG previews in artifacts/simulator/.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 simulator -OutputPath artifacts/simulator/rig.png' -Description 'Save a still preview instead of opening the interactive simulator.' -Width $width

    Write-DeviceHelpSection -Title 'Cloud material studies' -Icon '☁️' -Width $width -Color Magenta -Subsection
    Write-DeviceHelpEntry -Syntax 'Device.ps1 simulator -CloudMaterialStudy -OutputPath artifacts/simulator/cloud-study.png' -Description 'Render the cloud-volume material study to a still image.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 simulator -CloudPngMeshStudy -OutputPath artifacts/simulator/cloud-mesh.gif' -Description 'Capture the PNG mesh study as a synthetic motion loop; use .png for a still.' -Detail 'Add -MeshOverlay to show the triangle wireframe. This study requires -OutputPath and the rig screen.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 simulator -CloudJellyStudy' -Description 'Open the interactive pearlescent scanline study.' -Detail 'Add -OutputPath artifacts/simulator/cloud-jelly.gif to export a loop, or use .png for a still. Select only one cloud study at a time.' -Width $width

    Write-DeviceHelpSection -Title 'Luna reference tools' -Icon '🌙' -Width $width -Color Magenta -Subsection
    Write-DeviceHelpEntry -Syntax 'Device.ps1 simulator-luna' -Description 'Open the existing Luna reference UI simulator.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 package-simulator' -Description 'Prepare local Python dependencies and package the Luna simulator EXE.' -Detail 'This packages Luna; the Cody simulator remains source-based.' -Width $width

    Write-DeviceHelpSection -Title 'PRIVATE RELAY' -Icon '☁️' -Width $width
    Write-DeviceHelpEntry -Syntax 'device.ps1 relay -RelayOperation status -RelayConfig <private.json>' -Description 'Inspect the separate private relay deployment. Use RelayRoot for a non-sibling checkout.' -Width $width
    Write-DeviceHelpEntry -Syntax 'device.ps1 relay -RelayOperation deploy -RelayConfig <private.json> -Jobs 8' -Description 'Run Aspire CLI from the private solution directory on Windows. Deploy replaces the stopped writer with external ingress closed.' -Width $width
    Write-DeviceHelpEntry -Syntax 'device.ps1 relay -RelayOperation expose|close|check -RelayConfig <private.json>' -Description 'Explicitly open HTTPS, close ingress, or perform one authorized HTTPS check from this host.' -Width $width
    Write-DeviceHelpEntry -Syntax 'device.ps1 relay -RelayOperation recover -RelayConfig <private.json> -RelayRevision <name>' -Description 'Stop all writers before reactivating the selected existing revision. Ingress stays closed.' -Width $width
    Write-DeviceHelpSection -Title 'FIRMWARE' -Icon '🔨' -Width $width -Color Cyan
    Write-DeviceHelpEntry -Syntax 'device.ps1 preflight' -Description $firmware.preflight.Description -Detail 'Runs the host setup steps in order. A failure stops setup at that step and retains completed installations.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 voice [-PythonExecutable <path>]' -Description 'Open Cody Voice for note review and speech settings.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 codex-audio -EnableAudioQueue [-CodexExecutable <path>]' -Description 'Opt in to public experimental WAV queue delivery in the genuine followed chat. Uses the installed native CLI; no listener, API key or transcription service.' -Detail 'Without EnableAudioQueue, inspect the executable only. InstallAudioDependencies is explicit. The queue client never starts or resumes a model session. Queue admission is not transcription or understanding. Reload CCP after successful setup.' -Width $width
    Write-DeviceHelpSection -Title 'Build and configuration' -Icon '🎯' -Width $width -Subsection
    foreach ($name in @('set-target','build','reconfigure','update-lock','size')) {
        $syntax = switch ($name) {
            build { 'Device.ps1 build -Jobs 8' }
            size { 'Device.ps1 size -SizeOutputFormat json2' }
            default { "Device.ps1 $name" }
        }
        Write-DeviceHelpEntry -Syntax $syntax -Description $firmware[$name].Description -Width $width
    }
    Write-DeviceHelpEntry -Syntax 'Device.ps1 build -BuildMode Release -Jobs 8' -Description 'Compile Release explicitly; ordinary CLI calls default to Debug.' -Detail 'Use -BuildMode Release again for Release set-target, flash and size. Debug/Release keep separate generated configurations and build directories; menu mode selection lasts for that session.' -Width $width

    Write-DeviceHelpSection -Title 'Cleanup' -Icon '🧹' -Width $width -Subsection
    foreach ($name in @('clean','fullclean')) {
        Write-DeviceHelpEntry -Syntax "Device.ps1 $name" -Description $firmware[$name].Description -Width $width
    }
    Write-DeviceHelpEntry -Syntax 'Device.ps1 clean-artifacts' -Description 'Remove transient logs, captures, reports and previews; retain firmware builds, configuration and Python caches.' -Detail 'Cleanup is performed only for this explicitly requested action.' -Width $width

    Write-DeviceHelpSection -Title 'DEVICE AND SERIAL' -Icon '🔌' -Width $width -Color Yellow
    Write-DeviceHelpSection -Title 'Connection and serial output' -Icon '📟' -Width $width -Color Yellow -Subsection
    foreach ($name in @('discovery','ports','port-status','monitor','capture','sd-log')) {
        $syntax = switch ($name) {
            { $_ -in @('discovery','ports') } { "Device.ps1 $name" }
            monitor { 'Device.ps1 monitor' }
            capture { 'Device.ps1 capture -Port COM8 -DurationSeconds 30' }
            'sd-log' { 'Device.ps1 sd-log -Port COM10 -StoredLog current' }
            default { "Device.ps1 $name -Port $examplePort" }
        }
        Write-DeviceHelpEntry -Syntax $syntax -Description $firmware[$name].Description -Width $width
    }
    Write-DeviceHelpEntry -Syntax 'Device.ps1 monitor -Port COM10 -Baud 115200 -ResetBeforeMonitor' -Description 'Explicitly reset the device when the monitor starts so the new boot is visible.' -Detail 'Ordinary monitor attach uses --no-reset and opens the port only through ESP-IDF; it does not stop an existing monitor. Close the application using that port yourself before retrying a busy-port failure.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 sd-log -Port COM10 -StoredLog previous' -Description 'Download the retained previous SD log over native USB into artifacts/serial/sd-log-previous.log.' -Detail 'Requires the updated firmware, an awake device and a mounted SD. Close the monitor first. No reset or format is requested; each block is checked before replacing the local output file.' -Width $width
    Write-DeviceHelpEntry -Syntax 'Device.ps1 endurance-read -Port COM10' -Description 'Read canonical current and previous endurance records into artifacts/serial/endurance.json plus the checked .wire frame.' -Detail 'Works at Release WARN logging. Close the monitor first; requires matching firmware. No reset, sensor refresh or device write. An unavailable recorder saves its verified failure state and returns a failing command result; USB transfer success is separate. USB connection itself may end a battery-only session; elapsed time remains a lower bound, never a measured death time.' -Width $width
    Write-DeviceHelpSection -Title 'Programming and recovery' -Icon '⚡' -Width $width -Color Yellow -Subsection
    Write-DeviceHelpEntry -Syntax 'Device.ps1 inspect-flash -Port COM8 -BuildDir <build> -IdfPath <idf> -PythonExe <python>' -Description $firmware['inspect-flash'].Description -Detail 'Requires a completed source build and the paired identity in process environment CODY_INSPECT_DEVICE_ID. Reads table, OTA metadata and the WhatsApp gap into memory only; refuses occupied or ambiguous state. It may leave the device in download mode.' -Width $width
    foreach ($name in @('flash','reset','combo','recover','erase')) {
        Write-DeviceHelpEntry -Syntax "Device.ps1 $name -Port $examplePort" -Description $firmware[$name].Description -Width $width
    }

    Write-DeviceHelpSection -Title 'CHECKS' -Icon '🧪' -Width $width -Color Green
    Write-DeviceHelpEntry -Syntax 'Device.ps1 check -Check cody-alpha' -Description 'Run exactly the selected check. Default identifier: cody-alpha.' -Width $width
    Write-DeviceHelpEntry -Syntax "Device.ps1 check -Check cody-alpha -ToolArguments @('--previews')" -Description 'Pass literal tool-specific tokens from a PowerShell session.' -Width $width
    foreach ($category in (Get-DeviceToolCatalog 'checks' | Group-Object Category)) {
        Write-DeviceHelpSection -Title $category.Name -Icon '🧪' -Width $width -Color Green -Subsection
        foreach ($tool in $category.Group) {
            Write-DeviceHelpEntry -Syntax $tool.Name -Description $tool.Description -Width $width
        }
    }

    Write-DeviceHelpSection -Title 'ASSET GENERATORS' -Icon '🎨' -Width $width -Color Magenta
    Write-DeviceHelpEntry -Syntax 'Device.ps1 generate -Generator cody-rig' -Description 'Regenerate the selected canonical source assets. Default identifier: cody-rig.' -Width $width
    foreach ($category in (Get-DeviceToolCatalog 'generators' | Group-Object Category)) {
        Write-DeviceHelpSection -Title $category.Name -Icon '🎨' -Width $width -Color Magenta -Subsection
        foreach ($tool in $category.Group) {
            Write-DeviceHelpEntry -Syntax $tool.Name -Description $tool.Description -Width $width
        }
    }
    Write-DeviceHelpEntry -Syntax 'Device.ps1 banner' -Description 'Preview source-banner maintenance; forward tool options through -ToolArguments.' -Width $width

    Write-DeviceHelpSection -Title 'OPTIONS AND DEFAULTS' -Icon '⚙️' -Width $width
    Write-DeviceHelpSection -Title 'Firmware selection' -Icon '🎯' -Width $width -Subsection
    Write-DeviceHelpEntry -Syntax '-Board <board-id>' -Description 'Physical wiring and flash: waveshare-esp32s3-touch-amoled-1.75 (default, GPS/16 MB) or waveshare-esp32s3-touch-amoled-1.75c (32 MB). Independent of Profile, Feature and BuildMode.' -Width $width
    Write-DeviceHelpEntry -Syntax '-Profile <name> / -BoardConfig <path.yaml>' -Description 'Default profile: cody-companion. BoardConfig chooses its own board, profile and feature; an explicit Board must agree. Do not combine it with Profile or Feature.' -Width $width
    Write-DeviceHelpEntry -Syntax '-RelayHost <dns-name>' -Description 'Opt in to Connections > Check relay on Cody Companion. Use the deployed hostname for HTTPS and secure WebSocket checks.' -Width $width
    Write-DeviceHelpText -Text 'Profiles: cody-companion, full, connected, ui-minimal, display-touch, headless, leg-edition. Cody defaults to tts-flash; other profiles default to none. Explicit features include none, distance, wake-word, tts-sd and tts-flash. Cody wake-word includes English flash TTS. Synthesis uses core 0 and the renderer core 1.' -Width $width
    Write-DeviceHelpEntry -Syntax '-BuildMode Debug|Release / -Jobs 0..8' -Description 'Default mode: Debug. Jobs defaults to 0 (automatic, capped at 8).' -Width $width
    Write-DeviceHelpEntry -Syntax '-ActivityClassifier [-ActivityCapture]' -Description 'Opt-in pretrained HAR observer on cody-companion with wake-word retained. Requires the local activity-model generator output. Capture logs real labeled-export inputs; neither option trains a model or changes power policy.' -Width $width
    Write-DeviceHelpEntry -Syntax '-AudioAudition' -Description 'Use the isolated on-device audio test build. Requires the Cody Companion profile, wake-word feature and Debug mode. Repeat the option when configuring, building or flashing it.' -Width $width
    Write-DeviceHelpEntry -Syntax '-BuildDir / -IdfPath / -ToolsPath' -Description 'Override the selected build directory or the ESP-IDF installation/tool paths.' -Width $width

    Write-DeviceHelpSection -Title 'Preview and connection options' -Icon '📐' -Width $width -Subsection
    Write-DeviceHelpEntry -Syntax '-Screen / -Rotation / -AtMs / -SafeGuide' -Description 'Screens: rig, greeting, boot-vibeware, boot-sleep, boot-waking, boot-ready. Rotation: 0/90/180/270; AtMs: 1000 by default; SafeGuide shows the circular layout guide.' -Width $width
    Write-DeviceHelpEntry -Syntax '-Port / -Baud / -WaitSeconds' -Description 'Supply a COM name or number on Windows. On Linux, use /dev/ttyACM*, /dev/ttyUSB* or /dev/serial/by-id/<name>. Without Port, device actions ask you to select a detected port. Defaults are 115200 baud and a 30-second wait.' -Width $width
    Write-DeviceHelpEntry -Syntax '-ResetBeforeMonitor' -Description 'For monitor and combo only: opt in to the monitor startup reset. By default, monitor attachment uses --no-reset; Baud is passed explicitly through --monitor-baud.' -Width $width
    Write-DeviceHelpEntry -Syntax '-DurationSeconds / -ResetBeforeCapture' -Description 'Capture defaults to 30 seconds; opt in to a reset before capture.' -Width $width
    Write-DeviceHelpEntry -Syntax '-StoredLog current|previous' -Description 'sd-log defaults to current; OutputPath overrides artifacts/serial/sd-log-<name>.log and WaitSeconds bounds each USB response.' -Width $width

    Write-DeviceHelpSection -Title 'Output, Python and tool arguments' -Icon '📁' -Width $width -Subsection
    Write-DeviceHelpEntry -Syntax '-OutputPath / -LogPath / -SizeOutputFile' -Description 'Output, logs and build paths must stay inside artifacts/; relative paths start at the repository root.' -Width $width
    Write-DeviceHelpText -Text 'Defaults: artifacts/logs/<command>.log, artifacts/serial/capture.log, artifacts/reports/size.<format>. Size formats: default, text, csv, json2, tree, raw.' -Width $width
    Write-DeviceHelpEntry -Syntax '-PythonExecutable / -PythonExe' -Description 'PythonExecutable selects host-tool Python; PythonExe selects the ESP-IDF interpreter.' -Width $width
    Write-DeviceHelpEntry -Syntax '-ToolArguments <string[]>' -Description 'Literal tokens for checks, generators, Luna simulator and banner tools. The menu accepts a JSON string array such as ["--previews"].' -Detail "Tools with their own help accept '--help' (Python) or '-?' (PowerShell). Options are action-specific; invalid combinations are rejected." -Width $width

    Write-Host ''
    Write-Host ('  ' + ('═' * ($width - 4))) -ForegroundColor DarkCyan
    Write-DeviceHelpText -Text '💡  Tip: use the menu for everyday work; copy CLI examples for scripts.' -Width $width -Indent '  ' -Color Cyan
    Write-Host ''
}
