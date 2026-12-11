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

# Shared artifact ownership for scripts/device.ps1. The dispatcher supplies ProjectRoot.

# Path is the absolute target whose existing ancestors must be ordinary filesystem entries.
# Throws when an ancestor is a reparse point or cannot be inspected.
function Assert-DeviceArtifactAncestors {
    param([Parameter(Mandatory)][string]$Path)

    $current = [System.IO.Path]::GetFullPath($Path)
    while (-not [string]::IsNullOrEmpty($current)) {
        if (Test-Path -LiteralPath $current -ErrorAction Stop) {
            $entry = Get-Item -LiteralPath $current -Force -ErrorAction Stop
            if (($entry.Attributes -band [System.IO.FileAttributes]::ReparsePoint) -ne 0) {
                throw "Artifact path contains a reparse point: $current"
            }
        }
        $current = [System.IO.Path]::GetDirectoryName($current)
    }
}

# No parameters: resolve the dispatcher-owned repository artifact directory without creating it.
# Throws when ProjectRoot is absent, invalid, or passes through a reparse point.
function Get-DeviceArtifactsRoot {
    if ([string]::IsNullOrWhiteSpace($ProjectRoot)) {
        throw 'Artifact operations require the dispatcher ProjectRoot.'
    }
    $root = [System.IO.Path]::GetFullPath((Join-Path $ProjectRoot 'artifacts'))
    Assert-DeviceArtifactAncestors -Path $root
    return $root
}

# RequestedPath is an explicit repository-relative or absolute output path, or empty to use the default.
# DefaultRelativePath is the repository-relative artifact destination used when no path was supplied.
# Throws for an empty destination, artifact root, path escape, alternate stream, or reparse ancestor.
function Resolve-ArtifactPath {
    param(
        [AllowNull()][AllowEmptyString()][string]$RequestedPath,
        [AllowNull()][AllowEmptyString()][string]$DefaultRelativePath
    )

    $candidate = if ([string]::IsNullOrWhiteSpace($RequestedPath)) {
        if ([string]::IsNullOrWhiteSpace($DefaultRelativePath) -or
            [System.IO.Path]::IsPathRooted($DefaultRelativePath)) {
            throw 'An artifact destination requires an explicit path or a repository-relative default.'
        }
        $DefaultRelativePath
    } else {
        $RequestedPath
    }
    $root = Get-DeviceArtifactsRoot
    $resolved = if ([System.IO.Path]::IsPathRooted($candidate)) {
        [System.IO.Path]::GetFullPath($candidate)
    } else {
        [System.IO.Path]::GetFullPath((Join-Path $ProjectRoot $candidate))
    }
    $relative = [System.IO.Path]::GetRelativePath($root, $resolved)
    if ($relative -eq '.' -or $relative -eq '..' -or
        $relative.StartsWith('..\', [StringComparison]::Ordinal) -or
        $relative.StartsWith('../', [StringComparison]::Ordinal) -or
        [System.IO.Path]::IsPathRooted($relative)) {
        throw "Artifact destination must be below '$root': $resolved"
    }
    if ($relative.Contains(':')) {
        throw "Artifact destinations cannot use alternate data streams: $resolved"
    }
    Assert-DeviceArtifactAncestors -Path $resolved
    return $resolved
}

# Path is one owned artifact selected for deletion, including all of its descendants.
# Throws before deletion when the tree contains a reparse point or an unreadable entry.
function Assert-DeviceArtifactTree {
    param([Parameter(Mandatory)][string]$Path)

    Assert-DeviceArtifactAncestors -Path $Path
    $pending = [System.Collections.Generic.Stack[string]]::new()
    $pending.Push($Path)
    while ($pending.Count -gt 0) {
        $entry = Get-Item -LiteralPath ($pending.Pop()) -Force -ErrorAction Stop
        if (($entry.Attributes -band [System.IO.FileAttributes]::ReparsePoint) -ne 0) {
            throw "Refusing to delete an artifact tree containing a reparse point: $($entry.FullName)"
        }
        if ($entry.PSIsContainer) {
            foreach ($child in Get-ChildItem -LiteralPath $entry.FullName -Force -ErrorAction Stop) {
                $pending.Push($child.FullName)
            }
        }
    }
}

# ProtectedPaths contains active outputs whose whole top-level artifact directory must survive cleanup.
# Throws for invalid protection paths, unsafe trees, inspection failures, or failed deletions.
function Clear-DeviceArtifacts {
    param([string[]]$ProtectedPaths = @())

    $root = Get-DeviceArtifactsRoot
    $preserved = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    # Generated feature overlays remain CMake inputs across incremental builds.
    # Simulator paths can contain user-authored scenarios anywhere below their root.
    # Keep captures, reviews, baselines and imported document inputs together: their
    # references must survive even when a manifest is missing or unreadable.
    $persistentDirectories = @(
        'sdkconfig', 'board-config', 'feature-config', 'python', 'models',
        'managed_components', 'cody-simulator-state', 'cody-simulator-state-linux',
        'simulator', 'docs', '.device.lock', '.simulator.lock', '.output-locks'
    )
    foreach ($name in $persistentDirectories) {
        $null = $preserved.Add($name)
    }
    foreach ($path in $ProtectedPaths) {
        if ([string]::IsNullOrWhiteSpace($path)) {
            throw 'A protected artifact path cannot be empty.'
        }
        $resolved = Resolve-ArtifactPath -RequestedPath $path
        $relative = [System.IO.Path]::GetRelativePath($root, $resolved)
        $topLevelName = ($relative -split '[\\/]', 2)[0]
        $null = $preserved.Add($topLevelName)
    }
    if (-not (Test-Path -LiteralPath $root -ErrorAction Stop)) {
        return
    }
    if (-not (Test-Path -LiteralPath $root -PathType Container -ErrorAction Stop)) {
        throw "Artifact root is not a directory: $root"
    }

    $removals = @(
        Get-ChildItem -LiteralPath $root -Force -ErrorAction Stop |
            Where-Object {
                -not $preserved.Contains($_.Name) -and
                -not ($_.PSIsContainer -and $_.Name -like 'build-*')
            }
    )
    # Preflight every removable tree before the first mutation; never follow directory links.
    foreach ($entry in $removals) {
        $resolved = Resolve-ArtifactPath -RequestedPath $entry.FullName
        Assert-DeviceArtifactTree -Path $resolved
    }
    foreach ($entry in $removals) {
        $resolved = Resolve-ArtifactPath -RequestedPath $entry.FullName
        Remove-Item -LiteralPath $resolved -Recurse -Force -ErrorAction Stop
        Write-Host "Artifacts: removed $resolved"
    }
}

# Name selects the build/output writer gate or the interactive simulator lifetime.
# Throws when the artifact directory cannot be created or the operation lock cannot be acquired.
function Open-DeviceArtifactLock {
    param([ValidateSet('device', 'simulator')][string]$Name = 'device')
    $root = Get-DeviceArtifactsRoot
    if (-not (Test-Path -LiteralPath $root -ErrorAction Stop)) {
        $null = New-Item -ItemType Directory -Path $root -ErrorAction Stop
    }
    $lockPath = Resolve-ArtifactPath -RequestedPath (Join-Path $root ".$Name.lock")
    try {
        return [System.IO.File]::Open($lockPath, [System.IO.FileMode]::OpenOrCreate,
            [System.IO.FileAccess]::ReadWrite, [System.IO.FileShare]::None)
    } catch {
        throw [System.IO.IOException]::new(
            "Cannot acquire the exclusive artifact operation lock '$lockPath': $($_.Exception.Message)",
            $_.Exception)
    }
}

# Destination is the resolved log owned for the whole command, including live UI time.
# Throws on invalid paths or conflicting writers, without opening the log itself.
function Open-DeviceOutputLock([string]$Destination) {
    $resolved = Resolve-ArtifactPath -RequestedPath $Destination
    $key = if ($IsWindows) { $resolved.ToUpperInvariant() } else { $resolved }
    $hash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($key)))
    $directory = Resolve-ArtifactPath '' 'artifacts/.output-locks'
    $null = New-Item -ItemType Directory -Path $directory -Force
    $path = Resolve-ArtifactPath -RequestedPath (Join-Path $directory "$hash.lock")
    try {
        return [IO.File]::Open($path, [IO.FileMode]::OpenOrCreate,
            [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
    } catch {
        throw [IO.IOException]::new("Output is already owned or unavailable: $resolved. $($_.Exception.Message)", $_.Exception)
    }
}

# ProtectedPaths contains the current cleanup log, its lease, and any explicitly protected output.
# The public dispatcher owns both operation gates throughout pruning. A file held by another
# lease is preserved by the exclusive open, and ordinary files never become recursive targets.
# Throws on unsafe registry paths or failed inspection; busy or inaccessible reservations are retained.
function Clear-DeviceOutputLocks([string[]]$ProtectedPaths) {
    $directory = Resolve-ArtifactPath '' 'artifacts/.output-locks'
    if (-not (Test-Path -LiteralPath $directory -ErrorAction Stop)) {
        return
    }
    $comparison = if ($IsWindows) { [StringComparer]::OrdinalIgnoreCase } else { [StringComparer]::Ordinal }
    $protected = [System.Collections.Generic.HashSet[string]]::new($comparison)
    foreach ($path in $ProtectedPaths) {
        $null = $protected.Add((Resolve-ArtifactPath -RequestedPath $path))
    }

    $openOptions = [IO.FileStreamOptions]::new()
    $openOptions.Mode = [IO.FileMode]::Open
    $openOptions.Access = [IO.FileAccess]::ReadWrite
    $openOptions.Share = [IO.FileShare]::None
    $openOptions.Options = [IO.FileOptions]::DeleteOnClose
    $removed = 0
    foreach ($entry in Get-ChildItem -LiteralPath $directory -File -Force -ErrorAction Stop) {
        if ($entry.Name -cnotmatch '\A[0-9A-F]{64}\.lock\z' -or $protected.Contains($entry.FullName) -or
            ($entry.Attributes -band ([IO.FileAttributes]::ReparsePoint -bor [IO.FileAttributes]::Device)) -ne 0 -or
            (-not $IsWindows -and $entry.UnixStat.ItemType -ne 'File') -or $entry.Length -ne 0) {
            continue
        }
        $path = Resolve-ArtifactPath -RequestedPath $entry.FullName
        try {
            # Delete under the same exclusive lease used to detect an owner. On Unix .NET
            # unlinks before releasing the advisory lock; Windows uses delete-on-close.
            $lease = [IO.File]::Open($path, $openOptions)
        } catch [IO.IOException], [UnauthorizedAccessException] {
            continue
        }
        $lease.Dispose()
        if (-not (Test-Path -LiteralPath $path -ErrorAction Stop)) {
            ++$removed
        }
    }
    if ($removed -gt 0) {
        Write-Host "Artifacts: removed $removed unused output reservations."
    }
}

# Lease holds the mutable Writer stream; other lifetime/output locks remain owned.
# Throws a disposal error instead of launching a UI with uncertain writer ownership.
function Release-DeviceWriter([hashtable]$Lease) {
    if ($null -ne $Lease.Writer) {
        $Lease.Writer.Dispose()
        $Lease.Writer = $null
    }
}
