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

# Private command routing. The firmware engine keeps the existing profile/lock gates.

# No parameters: return the explicitly supported firmware/device operations.
function Get-FirmwareActions {
    return @('build','clean','fullclean','flash','reset','monitor','capture','erase',
        'reconfigure','set-target','update-lock','size','combo','ports','discovery','port-status','recover','preflight')
}

# No parameters: describe public options once for CLI rejection and menu forwarding.
# Throws no exceptions.
function Get-DeviceActionParameters {
    $idf = @('Board','Profile','Feature','BoardConfig','BuildMode','BuildDir','IdfPath','ToolsPath','PythonExe','ActivityClassifier','ActivityCapture')
    $configuredFirmware = $idf + @('RelayHost','AudioAudition','EncryptedStorage')
    $serial = @('Port','Baud','WaitSeconds')
    $inventory = @(if (-not $IsLinux) { $idf })
    return @{
        menu = $idf + $serial + @('Jobs','PythonExecutable','Rotation')
        help = @(); list = @(); 'clean-artifacts' = @('BuildDir')
        preflight = @('IdfPath','ToolsPath','PythonExe')
        relay = @('RelayRoot','RelayOperation','RelayConfig','RelayRevision','BuildMode','Jobs','WaitSeconds')
        simulator = @('DeviceRuntime','DeviceScenario','StudioCase','StudioScenario','StudioCapture','LiveCodex','LiveCodexSource','LiveCodexThread','PythonExecutable')
        'simulator-preview' = @('Screen','Rotation','AtMs','SafeGuide','OutputPath','Ccp','PythonExecutable')
        'boot-screens' = @('Rotation','AtMs','SafeGuide','PythonExecutable')
        'simulator-luna' = @('PythonExecutable','ToolArguments')
        'package-simulator' = @()
        'codex-audio' = @('CodexExecutable','EnableAudioQueue','InstallAudioDependencies','PythonExecutable')
        check = @('Check','PythonExecutable','ToolArguments')
        generate = @('Generator','PythonExecutable','ToolArguments')
        banner = @('ToolArguments')
        build = $configuredFirmware + @('Jobs'); clean = $configuredFirmware; fullclean = $configuredFirmware
        flash = $configuredFirmware + $serial + @('Jobs'); reset = $idf + $serial
        'inspect-flash' = @('Port','Baud','BuildDir','IdfPath','PythonExe')
        monitor = $configuredFirmware + $serial + @('ResetBeforeMonitor')
        capture = $configuredFirmware + $serial + @('DurationSeconds','OutputPath','ResetBeforeCapture')
        'sd-log' = $serial + @('StoredLog','OutputPath')
        'endurance-read' = $serial + @('OutputPath')
        erase = $idf + $serial; reconfigure = $configuredFirmware; 'set-target' = $configuredFirmware; 'update-lock' = $configuredFirmware
        size = $configuredFirmware + @('SizeOutputFormat','SizeOutputFile')
        combo = $configuredFirmware + $serial + @('Jobs','ResetBeforeMonitor'); recover = $configuredFirmware + $serial + @('Jobs')
        ports = $inventory; discovery = @(); 'port-status' = $inventory + @('Port')
    }
}

# RequestedAction names the selected public route.
# BoundParameters contains only explicitly supplied caller options.
# Contract contains the allowed options for each action.
# Throws for ignored, contradictory or action-inappropriate options before any side effect.
function Assert-DeviceActionParameters($RequestedAction, $BoundParameters, $Contract) {
    $common = @('Action','Verbose','Debug','ErrorAction','WarningAction','InformationAction',
        'ProgressAction','ErrorVariable','WarningVariable','InformationVariable','OutVariable','OutBuffer','PipelineVariable')
    if ($RequestedAction -notin @('menu','help','list','relay')) { $common += 'LogPath' }
    foreach ($key in $BoundParameters.Keys) {
        if ($key -notin ($common + $Contract[$RequestedAction])) {
            if ($RequestedAction -eq 'simulator' -and $key -in $Contract['simulator-preview']) {
                throw "-$key belongs to simulator-preview. For a native screenshot press F12 in the simulator, or use device.ps1 simulator -StudioCase <id> -StudioCapture."
            }
            throw "-$key is not valid for '$RequestedAction'. Use device.ps1 help."
        }
    }
    if ($BoundParameters.ContainsKey('BoardConfig') -and
        ($BoundParameters.ContainsKey('Profile') -or $BoundParameters.ContainsKey('Feature'))) {
        throw 'BoardConfig selects its own Profile and Feature; do not combine these options.'
    }
    if ($BoundParameters.ContainsKey('RelayHost')) {
        $relayHost = $BoundParameters.RelayHost
        $label = '[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?'
        if ($relayHost.Length -gt 253 -or $relayHost -cnotmatch "\A$label(?:\.$label)+\z") {
            throw '-RelayHost requires a DNS hostname without a scheme, port, path or credentials.'
        }
        if ($BoundParameters.ContainsKey('Profile') -and $BoundParameters.Profile -ne 'cody-companion') {
            throw '-RelayHost requires the Cody Companion profile.'
        }
    }
    if ($BoundParameters.Ccp -and ($BoundParameters.OutputPath -or
            ($BoundParameters.ContainsKey('Screen') -and $BoundParameters.Screen -ne 'rig'))) {
        throw '-Ccp requires simulator-preview on the rig screen without an output capture.'
    }
    $studioRequested = $BoundParameters.ContainsKey('StudioCase') -or
        $BoundParameters.ContainsKey('StudioScenario') -or $BoundParameters.StudioCapture
    if ($BoundParameters.LiveCodex) {
        if ($BoundParameters.DeviceRuntime -or $BoundParameters.DeviceScenario -or $BoundParameters.StudioScenario) {
            throw 'Live Codex reads the selected PC source and cannot use a device or controlled Studio scenario.'
        }
        if ($BoundParameters.LiveCodexThread -and $BoundParameters.LiveCodexSource -notin @('Session','Combined')) {
            throw '-LiveCodexThread requires -LiveCodexSource Session or Combined.'
        }
    } elseif ($BoundParameters.LiveCodexSource -or $BoundParameters.LiveCodexThread) {
        throw '-LiveCodexSource and -LiveCodexThread require -LiveCodex.'
    }
    if ($studioRequested -and -not $BoundParameters.LiveCodex) {
        foreach ($liveOption in @('DeviceRuntime','DeviceScenario')) {
            if ($BoundParameters.ContainsKey($liveOption)) {
                throw "-$liveOption cannot be combined with controlled Studio scenarios."
            }
        }
        if (-not $BoundParameters.StudioCase -and -not $BoundParameters.StudioScenario) {
            throw '-StudioCapture requires -StudioCase or -StudioScenario.'
        }
    }
    if ($BoundParameters.Screen -eq 'question-flow' -and
        (-not $BoundParameters.OutputPath -or [IO.Path]::GetExtension($BoundParameters.OutputPath) -ne '.png' -or
            $BoundParameters.SafeGuide)) {
        throw '-Screen question-flow requires a PNG output and does not accept the layout guide.'
    }
    if ($BoundParameters.ActivityCapture -and -not $BoundParameters.ActivityClassifier) {
        throw '-ActivityCapture requires -ActivityClassifier.'
    }
}

# Group selects the checks or generators directory, never a caller-provided path.
# Only public entrypoints are discoverable; imported helpers never become commands.
# Throws the directory inspection error if the owned tool directory is unreadable.
function Get-DeviceTools([ValidateSet('checks','generators')][string]$Group) {
    $prefix = if ($Group -eq 'checks') { '^verify_' } else { '^generate[_-]' }
    $explicitTools = if ($Group -eq 'checks') {
        @('check_resource_budgets', 'test_resource_budgets', 'decode_core_dump',
          'cody_studio_activity_checks', 'cody_studio_coverage_checks', 'cody_studio_event_checks',
          'cody_studio_inspection_checks', 'cody_studio_maintenance_checks',
          'cody_studio_statistics_checks', 'cody_studio_voice_checks')
    } else { @('minify_json_tree', 'package_cody_boot') }
    Get-ChildItem -LiteralPath (Join-Path $ProjectRoot "scripts/$Group") -File |
        Where-Object { $_.Extension -in @('.py','.ps1') -and
            ($_.BaseName -cmatch $prefix -or $_.BaseName -cin $explicitTools) } |
        ForEach-Object {
            $name = $_.BaseName -replace '^(verify_|generate_|generate-)', '' -replace '_','-'
            [pscustomobject]@{ Name = $name; Path = $_.FullName; Extension = $_.Extension }
        } | Sort-Object Name
}

# Group selects one of the two owned tool directories.
# Name is an exact catalog identifier, not executable text or a path.
# Throws when a tool is missing or its normalized identifier is ambiguous.
function Find-DeviceTool([string]$Group, [string]$Name) {
    $matches = @(Get-DeviceTools $Group | Where-Object Name -eq $Name)
    if ($matches.Count -ne 1) { throw "Unknown or ambiguous $Group tool '$Name'. Use device.ps1 list." }
    return $matches[0]
}

# RequestedExecutable optionally selects an existing host Python environment.
# Throws if the explicit executable or every documented host Python candidate is unavailable.
function Resolve-HostPython([string]$RequestedExecutable) {
    if ($RequestedExecutable) {
        return (Get-Command $RequestedExecutable -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
    }
    $localPython = Resolve-ArtifactPath '' 'artifacts/python/simulator/Scripts/python.exe'
    if (Test-Path -LiteralPath $localPython -PathType Leaf) { return $localPython }
    foreach ($candidate in @('python','python3','py')) {
        $command = Get-Command $candidate -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($command) { return $command.Source }
    }
    throw 'Host Python is unavailable. Supply -PythonExecutable with Pillow and PyYAML installed.'
}

# Path is a repository-owned script already resolved by the dispatcher.
# Arguments contains literal CLI tokens; no string is evaluated as PowerShell code.
# PythonExecutable selects host Python for Python tools only.
# Throws when the invoked tool reports a failure.
function Invoke-HostTool([string]$Path, [string[]]$Arguments, [string]$PythonExecutable) {
    if ([IO.Path]::GetExtension($Path) -eq '.py') {
        $python = Resolve-HostPython $PythonExecutable
        & $python -B $Path @Arguments
    } else {
        $powerShellName = if ($IsWindows) { 'pwsh.exe' } else { 'pwsh' }
        & (Join-Path $PSHOME $powerShellName) -NoProfile -File $Path @Arguments
    }
    if ($LASTEXITCODE -ne 0) { throw "Tool '$Path' failed with exit code $LASTEXITCODE." }
}

# RequestedAction names the already-validated public route.
# Options carries explicit parameters plus resolved output paths.
# BeforeInteractiveLaunch releases the build writer after preparation, retaining UI/log ownership.
# Throws the underlying command error; a failed operation never becomes success.
function Invoke-DeviceCommand([string]$RequestedAction, [hashtable]$Options, [scriptblock]$BeforeInteractiveLaunch) {
    # Native firmware and host previews share this source-generated palette.
    # Synchronize before either compiler or the host cache fingerprints headers.
    if ($RequestedAction -in @('build','combo','recover','simulator','simulator-preview','package-simulator','check') -or
        ($RequestedAction -eq 'generate' -and $Options.Generator -eq 'cody-simulator-graphics')) {
        $themeGenerator = Find-DeviceTool 'generators' 'cody-theme'
        $themePython = if ($Options.PythonExecutable) { $Options.PythonExecutable } else { $Options.PythonExe }
        Invoke-HostTool $themeGenerator.Path @() $themePython
    }
    if ($RequestedAction -in (Get-FirmwareActions)) {
        $firmwareOptions = @{ Action = $RequestedAction }
        foreach ($key in (Get-DeviceActionParameters)[$RequestedAction]) {
            if ($Options.ContainsKey($key)) { $firmwareOptions[$key] = $Options[$key] }
        }
        & (Join-Path $ProjectRoot 'scripts/commands/firmware.ps1') @firmwareOptions
        return
    }
    switch ($RequestedAction) {
        'inspect-flash' {
            foreach ($required in @('Port','BuildDir','IdfPath','PythonExe')) {
                if (-not $Options.ContainsKey($required) -or [string]::IsNullOrWhiteSpace([string]$Options[$required])) {
                    throw "inspect-flash requires -$required."
                }
            }
            $python = Resolve-HostPython $Options.PythonExe
            $baud = if ($Options.ContainsKey('Baud')) { $Options.Baud } else { 115200 }
            $arguments = @('--port', $Options.Port, '--baud', [string]$baud,
                '--build-dir', $Options.BuildDir, '--idf-path', $Options.IdfPath)
            Invoke-HostTool (Join-Path $ProjectRoot 'scripts/commands/inspect_flash.py') $arguments $python
        }
        'relay' {
            $relayOptions = @{}
            foreach ($key in (Get-DeviceActionParameters).relay) {
                if ($Options.ContainsKey($key)) { $relayOptions[$key] = $Options[$key] }
            }
            & (Join-Path $ProjectRoot 'scripts/commands/relay.ps1') @relayOptions
        }
        'endurance-read' {
            . (Join-Path $ProjectRoot 'scripts/common/StoredLogs.ps1')
            . (Join-Path $ProjectRoot 'scripts/common/EnduranceReadback.ps1')
            $serialBaud = if ($Options.ContainsKey('Baud')) { $Options.Baud } else { 115200 }
            $responseTimeout = if ($Options.ContainsKey('WaitSeconds')) { $Options.WaitSeconds } else { 30 }
            Invoke-DeviceEnduranceReadback -RequestedPort $Options.Port -RequestedBaud $serialBaud `
                -Destination $Options.OutputPath -ResponseTimeoutSeconds $responseTimeout
        }
        'sd-log' {
            . (Join-Path $ProjectRoot 'scripts/common/StoredLogs.ps1')
            $storedLog = if ($Options.ContainsKey('StoredLog')) { $Options.StoredLog } else { 'current' }
            $serialBaud = if ($Options.ContainsKey('Baud')) { $Options.Baud } else { 115200 }
            $responseTimeout = if ($Options.ContainsKey('WaitSeconds')) { $Options.WaitSeconds } else { 30 }
            Invoke-DeviceStoredLog -RequestedPort $Options.Port -RequestedBaud $serialBaud `
                -StoredLog $storedLog -Destination $Options.OutputPath -ResponseTimeoutSeconds $responseTimeout
        }
        'simulator' {
            if ($Options.LiveCodex) {
                $arguments = @()
                if ($Options.LiveCodexSource) { $arguments += @('--source',$Options.LiveCodexSource.ToLowerInvariant()) }
                if ($Options.LiveCodexThread) { $arguments += @('--thread',$Options.LiveCodexThread) }
                if ($Options.StudioCase) { $arguments += @('--page',$Options.StudioCase) }
                if ($Options.StudioCapture) { $arguments += '--capture' }
                if (-not $Options.StudioCapture -and $BeforeInteractiveLaunch) { & $BeforeInteractiveLaunch }
                Invoke-HostTool (Join-Path $ProjectRoot 'cody-device/simulator/windows/cody_studio_plugin_live.py') $arguments $Options.PythonExecutable
                break
            }
            if ($Options.ContainsKey('StudioCase') -or $Options.ContainsKey('StudioScenario') -or $Options.StudioCapture) {
                # Build separately so a stale runtime cannot silently become current.
                $arguments = @()
                if ($Options.StudioCase) { $arguments += @('--studio-case',$Options.StudioCase) }
                if ($Options.StudioScenario) { $arguments += @('--studio-scenario',$Options.StudioScenario) }
                if ($Options.StudioCapture) { $arguments += '--studio-capture' }
                if (-not $Options.StudioCapture -and $BeforeInteractiveLaunch) { & $BeforeInteractiveLaunch }
                Invoke-HostTool (Join-Path $ProjectRoot 'cody-device/simulator/windows/cody_simulator.py') `
                    $arguments $Options.PythonExecutable
                break
            }
            $scenario = if ($Options.DeviceScenario) { $Options.DeviceScenario } else {
                Join-Path $ProjectRoot 'cody-device/simulator/windows/scenarios/cody-native-first-boot.json'
            }
            $graphicsTool = Find-DeviceTool 'generators' 'cody-simulator-graphics'
            Invoke-HostTool $graphicsTool.Path @('--device-runtime') $Options.PythonExecutable
            if ($BeforeInteractiveLaunch) { & $BeforeInteractiveLaunch }
            Invoke-HostTool (Join-Path $ProjectRoot 'cody-device/simulator/windows/cody_simulator.py') `
                @('--device-runtime','--device-scenario',$scenario) $Options.PythonExecutable
        }
        { $_ -in @('simulator-preview','boot-screens') } {
            # Both the Muse avatar and VibeWare use the current native graphics driver.
            $graphicsTool = Find-DeviceTool 'generators' 'cody-simulator-graphics'
            Invoke-HostTool $graphicsTool.Path @() $Options.PythonExecutable
            if ($RequestedAction -eq 'simulator-preview' -and -not $Options.OutputPath) {
                # Compile only the host output owner; captures never initialize or play audio.
                $audioTool = Find-DeviceTool 'generators' 'cody-simulator-audio'
                Invoke-HostTool $audioTool.Path @() $Options.PythonExecutable
            }
            $screens = if ($RequestedAction -eq 'boot-screens') { @('boot-vibeware','boot-sleep','boot-waking','boot-ready') }
                elseif ($Options.ContainsKey('Screen')) { @($Options.Screen) } else { @('rig') }
            foreach ($screenName in $screens) {
                $arguments = @('--screen',$screenName)
                if ($Options.ContainsKey('Rotation')) { $arguments += @('--rotation',[string]$Options.Rotation) }
                if ($Options.ContainsKey('AtMs')) { $arguments += @('--at-ms',[string]$Options.AtMs) }
                if ($Options.SafeGuide) { $arguments += '--safe-guide' }
                if ($Options.Ccp) { $arguments += '--ccp' }
                $capture = if ($RequestedAction -eq 'boot-screens') {
                    Resolve-ArtifactPath '' "artifacts/simulator/$screenName.png"
                } else { $Options.OutputPath }
                if ($capture) { $arguments += @('--capture',$capture) }
                if (-not $capture -and $BeforeInteractiveLaunch) {
                    & $BeforeInteractiveLaunch
                }
                Invoke-HostTool (Join-Path $ProjectRoot 'cody-device/simulator/windows/cody_simulator.py') $arguments $Options.PythonExecutable
            }
        }
        'simulator-luna' { Invoke-HostTool (Join-Path $ProjectRoot 'cody-device/simulator/windows/lunashell_simulator.py') $Options.ToolArguments $Options.PythonExecutable }
        'package-simulator' { Invoke-HostTool (Join-Path $ProjectRoot 'scripts/commands/package-simulator.ps1') @() '' }
        'codex-audio' {
            $audioOptions = @{}
            foreach ($key in (Get-DeviceActionParameters)['codex-audio']) {
                if ($Options.ContainsKey($key)) { $audioOptions[$key] = $Options[$key] }
            }
            & (Join-Path $ProjectRoot 'scripts/commands/codex-audio.ps1') @audioOptions
        }
        'check' {
            $name = if ($Options.Check) { $Options.Check } else { 'cody-alpha' }
            $tool = Find-DeviceTool 'checks' $name
            Invoke-HostTool $tool.Path $Options.ToolArguments $Options.PythonExecutable
        }
        'generate' {
            $name = if ($Options.Generator) { $Options.Generator } else { 'cody-rig' }
            $tool = Find-DeviceTool 'generators' $name
            Invoke-HostTool $tool.Path $Options.ToolArguments $Options.PythonExecutable
            # Document regeneration must also refresh contents and the identical Obsidian copy.
            if ($name -in @('cody-connection-atlas','cody-navigation-atlas','cody-planning-atlas',
                    'cody-security-atlases','cody-pdf-english','cody-pairing-flyer')) {
                $publisher = Find-DeviceTool 'generators' 'cody-pdf-frontmatter'
                $publicationArguments = if ($name -eq 'cody-connection-atlas') {
                    @('--file', 'cody-ccp-connection-atlas-v1.pdf')
                } else { @() }
                Invoke-HostTool $publisher.Path $publicationArguments $Options.PythonExecutable
            }
        }
        'banner' { Invoke-HostTool (Join-Path $ProjectRoot 'scripts/commands/add-source-banner.ps1') $Options.ToolArguments '' }
        'clean-artifacts' { Write-Host 'Transient artifacts removed; firmware, configuration and Python caches retained.' }
        default { throw "No command implementation for '$RequestedAction'." }
    }
}

