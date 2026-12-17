# Runner preflight (#93): is this runner fit to run an agent or a build, before any model call or compile?
#
# Read-only. It never starts, stops or kills a process, never starts an editor, never changes git state, and never
# writes outside a temporary probe file in the work root (removed at once). Output is line-oriented so
# `factory/cli.mjs infra` can classify it:
#   CHECK <id> ok|fail|warn <detail>     one line per check
#   {"ok":true|false,...}                one JSON summary line (the classifier reads `ok`)
#   REASON: <plain words>                only when a check failed
# Exit 0 when healthy (warnings do not block), 2 when a check failed.
#
# Check ids map to infrastructure classes in factory/lib/infra.mjs (CHECK_CLASS): tools, workspace, git, clock -> see there;
# disk -> disk_low; unreal_install, tools, lore_cli -> tooling_missing; stale_editor -> stale_process; mcp_port -> port_conflict;
# lore -> lore_behind. `budget` is a warning only (the whole run took longer than its 30 s budget).
#
# Two stages (#198). `-Stage tooling` (the default) runs before the Lore sync: every check above except the asset check,
# plus `lore_cli` (the Lore CLI is installed, when the runner has a Lore workspace or runs an editor job). `-Stage validate`
# runs after the sync and checks only the `lore` assets: every binary asset that -Manifest (or the checkout's
# lore-manifest.json) lists is present in the Lore workspace. A mirror that was behind is synced forward before this runs.
#
# Flags say which job this is. -EditorJob (content-builder, verify, perf-sentinel and build jobs that drive the editor)
# adds the MCP port check. -AgentJob adds the `claude` CLI check. CI and release jobs pass neither.
#
# Constants shared with factory/lib/config.mjs: the disk floors (40 GB workspace, 10 GB other drives) and the 30 s
# budget. Keep them in step.

[CmdletBinding()]
param(
    [string]$WorkRoot = $env:SKID_WORK_ROOT,
    [int]$DiskFloorGb = 40,
    [int]$DiskFloorOtherGb = 10,
    [int]$McpPort = 0,
    [switch]$EditorJob,
    [switch]$AgentJob,
    [string]$ExpectedSha = '',
    [string]$DefaultBranch = '',
    [string]$HeadRef = '',
    [ValidateSet('tooling', 'validate')][string]$Stage = 'tooling',
    [string]$Manifest = ''
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$clock = [System.Diagnostics.Stopwatch]::StartNew()

$repo = Resolve-Path (Join-Path $PSScriptRoot '..\..') | Select-Object -ExpandProperty Path
if (-not $WorkRoot) { $WorkRoot = $repo }
if ($McpPort -eq 0) { $McpPort = if ($env:SKID_MCP_PORT -match '^\d+$') { [int]$env:SKID_MCP_PORT } else { 8000 } }
$BudgetSeconds = 30

$results = [System.Collections.Generic.List[object]]::new()

function Add-Check([string]$Id, [string]$Status, [string]$Detail) {
    # One line, no newlines or pipes that a reader could mistake for structure.
    $clean = ($Detail -replace '[\r\n]+', ' ').Trim()
    if ($clean.Length -gt 160) { $clean = $clean.Substring(0, 160) }
    $results.Add([pscustomobject]@{ id = $Id; status = $Status; detail = $clean })
    Write-Output "CHECK $Id $Status $clean"
}

function Invoke-Git([string[]]$GitArgs) {
    $out = & git -C $WorkRoot @GitArgs 2>$null
    [pscustomobject]@{ Code = $LASTEXITCODE; Out = (@($out) -join "`n").Trim() }
}

# Finds the Lore CLI the way sync-content.ps1 does: on PATH, else in the user bin folder (docs/factory.md). Returns its path or $null.
function Find-LoreCli {
    $cmd = Get-Command lore -ErrorAction SilentlyContinue
    if ($cmd) { return [string]$cmd.Source }
    $homeDir = if ($env:USERPROFILE) { $env:USERPROFILE } elseif ($HOME) { $HOME } else { $null }
    if ($homeDir) {
        foreach ($name in @('lore.exe', 'lore')) {
            $candidate = Join-Path (Join-Path $homeDir 'bin') $name
            if (Test-Path -LiteralPath $candidate -PathType Leaf) { return $candidate }
        }
    }
    return $null
}

# lore (validate stage): every binary asset the manifest lists is present in this runner's Lore workspace, when one is
# configured. It runs after the sync. Presence is checked, not hashed; sync-content.ps1 hashes what it copies.
function Test-LoreAssets {
    $manifestPath = if ($Manifest) { $Manifest } else { Join-Path $repo 'lore-manifest.json' }
    $assets = @()
    if (Test-Path -LiteralPath $manifestPath -PathType Leaf) {
        try { $assets = @((Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json).assets) }
        catch { Add-Check 'lore' 'warn' "the manifest could not be read: $($_.Exception.Message)" }
    }
    $loreWorkspace = $env:SKID_LORE_WORKSPACE
    if (-not $loreWorkspace) {
        if ($EditorJob -and $assets.Count -gt 0) { Add-Check 'lore' 'fail' "no Lore workspace on this editor runner (SKID_LORE_WORKSPACE is unset) for $($assets.Count) binary asset(s)" }
        else { Add-Check 'lore' 'ok' 'no Lore workspace configured on this runner' }
    }
    elseif (-not (Test-Path -LiteralPath (Join-Path $loreWorkspace '.lore') -PathType Container)) {
        Add-Check 'lore' 'fail' "the Lore workspace $loreWorkspace has no .lore folder"
    }
    else {
        $missing = @($assets | Where-Object { -not (Test-Path -LiteralPath (Join-Path $loreWorkspace ([string]$_.path)) -PathType Leaf) })
        if ($missing.Count -eq 0) { Add-Check 'lore' 'ok' "Lore workspace present with all $($assets.Count) manifest asset(s)" }
        else { Add-Check 'lore' 'fail' "$($missing.Count) of $($assets.Count) manifest asset(s) are missing from the Lore workspace (first: $($missing[0].path))" }
    }
}

# Ends either stage: the budget warning, the JSON summary line and, on failure, the REASON line. Exits 0 when healthy, 2 when not.
function Complete-Preflight {
    if ($clock.Elapsed.TotalSeconds -gt $BudgetSeconds) {
        Add-Check 'budget' 'warn' "the preflight took $([math]::Round($clock.Elapsed.TotalSeconds, 1)) s, over its $BudgetSeconds s budget"
    }
    $failed = @($results | Where-Object { $_.status -eq 'fail' })
    $ok = $failed.Count -eq 0
    $summary = [ordered]@{
        ok = $ok
        checks = $results.Count
        failed = @($failed | ForEach-Object { $_.id })
        warned = @($results | Where-Object { $_.status -eq 'warn' } | ForEach-Object { $_.id })
        host = $env:COMPUTERNAME
        checked_at = (Get-Date).ToUniversalTime().ToString('o')
    }
    Write-Output ($summary | ConvertTo-Json -Compress)
    if ($ok) { exit 0 }
    Write-Output "REASON: $($failed[0].id) failed: $($failed[0].detail)"
    exit 2
}

if ($Stage -eq 'validate') {
    Test-LoreAssets
    Complete-Preflight
}

# The engine helpers live in UnrealCommon.psm1, shared with check-workstation.ps1 and the build scripts.
$uproject = Get-ChildItem -LiteralPath $repo -Filter '*.uproject' -File -ErrorAction SilentlyContinue | Select-Object -First 1
$unrealModule = Join-Path $repo 'scripts\unreal\UnrealCommon.psm1'
if (Test-Path -LiteralPath $unrealModule) { Import-Module $unrealModule -Force -DisableNameChecking }

# tools: the commands the factory's steps need. node 22+ and pwsh 7+ run this script and the harness; git is the checkout;
# claude (agent jobs only) must list --effort, which the agent's model settings need.
$toolProblems = [System.Collections.Generic.List[string]]::new()
if (-not (Get-Command git -ErrorAction SilentlyContinue)) { $toolProblems.Add('git is missing from PATH') }
if ($PSVersionTable.PSVersion.Major -lt 7) { $toolProblems.Add("pwsh is $($PSVersionTable.PSVersion), need 7+") }
$node = Get-Command node -ErrorAction SilentlyContinue
if (-not $node) { $toolProblems.Add('node is missing from PATH') }
else {
    $nodeVersion = (& node --version 2>$null | Out-String).Trim()
    $m = [regex]::Match($nodeVersion, '^v(\d+)\.')
    if (-not $m.Success -or [int]$m.Groups[1].Value -lt 22) { $toolProblems.Add("node is '$nodeVersion', need 22+") }
}
if ($AgentJob) {
    $claude = Get-Command claude -ErrorAction SilentlyContinue
    if (-not $claude) { $toolProblems.Add('claude is missing from PATH') }
    else {
        $help = ''
        try { $help = (& claude --help 2>&1 | Out-String) } catch { $help = '' }
        if ($help -notmatch '--effort') { $toolProblems.Add('claude --help does not list --effort') }
    }
}
if ($toolProblems.Count -eq 0) {
    $have = if ($AgentJob) { 'git, pwsh 7+, node 22+ and claude are present' } else { 'git, pwsh 7+ and node 22+ are present' }
    Add-Check 'tools' 'ok' $have
}
else { Add-Check 'tools' 'fail' ($toolProblems -join '; ') }

# workspace: the work root exists and accepts a write (probe file, removed at once).
try {
    if (-not (Test-Path -LiteralPath $WorkRoot -PathType Container)) { throw "the work root $WorkRoot is missing" }
    $probe = Join-Path $WorkRoot (".preflight-probe-" + [guid]::NewGuid().ToString('N'))
    try { [System.IO.File]::WriteAllText($probe, 'probe') } finally { Remove-Item -LiteralPath $probe -Force -ErrorAction SilentlyContinue }
    Add-Check 'workspace' 'ok' "writable: $WorkRoot"
} catch {
    Add-Check 'workspace' 'fail' "the work root is not writable: $($_.Exception.Message)"
}

# git: the work root is a repository whose HEAD resolves, has no stale index lock, passes a connectivity check, and
# sits on the pinned commit (or the default branch's tip when no commit is pinned). All reads, nothing is changed.
if (-not (Get-Command git -ErrorAction SilentlyContinue)) { Add-Check 'git' 'fail' 'git is not on PATH, so the checkout cannot be verified' }
else {
    $head = Invoke-Git @('rev-parse', '--verify', '--quiet', 'HEAD')
    if ($head.Code -ne 0) { Add-Check 'git' 'fail' "the work root $WorkRoot is not a repository with a HEAD" }
    else {
        $lockPath = (Invoke-Git @('rev-parse', '--git-path', 'index.lock')).Out
        if (-not [System.IO.Path]::IsPathRooted($lockPath)) { $lockPath = Join-Path $WorkRoot $lockPath }
        if (Test-Path -LiteralPath $lockPath) { Add-Check 'git' 'fail' "a stale git index lock is present ($lockPath)" }
        else {
            $fsck = Invoke-Git @('fsck', '--connectivity-only', '--no-dangling')
            if ($fsck.Code -ne 0) { Add-Check 'git' 'fail' 'git fsck found broken object connectivity in the checkout' }
            elseif ($ExpectedSha) {
                if ($head.Out -ieq $ExpectedSha) { Add-Check 'git' 'ok' "HEAD is the pinned commit $($head.Out.Substring(0, [math]::Min(12, $head.Out.Length)))" }
                else { Add-Check 'git' 'fail' "HEAD is $($head.Out), not the pinned commit $ExpectedSha" }
            }
            elseif ($DefaultBranch -and -not $HeadRef) {
                $tip = Invoke-Git @('rev-parse', '--verify', '--quiet', "origin/$DefaultBranch")
                if ($tip.Code -ne 0) { Add-Check 'git' 'warn' "origin/$DefaultBranch is not present, so HEAD was not compared" }
                elseif ($head.Out -ieq $tip.Out) { Add-Check 'git' 'ok' 'HEAD is the default branch tip' }
                else { Add-Check 'git' 'fail' "HEAD is not the default branch tip origin/$DefaultBranch" }
            }
            elseif ($HeadRef) { Add-Check 'git' 'warn' "a branch ($HeadRef) was named without a pinned commit, so HEAD was not compared" }
            else { Add-Check 'git' 'ok' 'the checkout is a repository with a HEAD, a clean index lock and connected objects' }
        }
    }
}

# clock: the runner's clock reads a parseable ISO-8601 UTC stamp after the project's history (a clock stuck at an epoch
# breaks signed and timed work). The same expression as the workflow's "Mark start" step.
$stamp = (Get-Date).ToUniversalTime().ToString('o')
$parsed = [DateTimeOffset]::MinValue
$parsedOk = [DateTimeOffset]::TryParseExact($stamp, 'o', [System.Globalization.CultureInfo]::InvariantCulture, [System.Globalization.DateTimeStyles]::None, [ref]$parsed)
if (-not $parsedOk) { Add-Check 'clock' 'fail' "the runner clock did not produce an ISO-8601 stamp ('$stamp')" }
elseif ($parsed.Year -lt 2025) { Add-Check 'clock' 'fail' "the runner clock reads $($parsed.Year), which is before the project's history" }
else { Add-Check 'clock' 'ok' "UTC $stamp" }

# disk: free space on the work root's drive clears the floor (config: DISK_FLOOR_WORKSPACE_GB). The engine's
# derived-data cache lives under LOCALAPPDATA (or UE_DDC_PATH when set). When that is another drive, it must clear
# the other-drive floor (config: DISK_FLOOR_OTHER_GB).
$workDriveRoot = $null
try {
    $root = [System.IO.Path]::GetPathRoot((Resolve-Path -LiteralPath $WorkRoot).Path)
    $workDriveRoot = $root
    $free = [math]::Floor((New-Object System.IO.DriveInfo $root).AvailableFreeSpace / 1GB)
    if ($free -ge $DiskFloorGb) { Add-Check 'disk' 'ok' "$free GB free on $root (floor $DiskFloorGb GB)" }
    else { Add-Check 'disk' 'fail' "$free GB free on $root, below the $DiskFloorGb GB floor" }
} catch {
    Add-Check 'disk' 'fail' "free space could not be read: $($_.Exception.Message)"
}
try {
    $ddcBase = if ($env:UE_DDC_PATH) { $env:UE_DDC_PATH } else { $env:LOCALAPPDATA }
    if ($ddcBase -and (Test-Path -LiteralPath $ddcBase)) {
        $ddcRoot = [System.IO.Path]::GetPathRoot((Resolve-Path -LiteralPath $ddcBase).Path)
        if ($ddcRoot -ne $workDriveRoot) {
            $ddcFree = [math]::Floor((New-Object System.IO.DriveInfo $ddcRoot).AvailableFreeSpace / 1GB)
            if ($ddcFree -ge $DiskFloorOtherGb) { Add-Check 'disk' 'ok' "$ddcFree GB free on $ddcRoot, the derived-data drive (floor $DiskFloorOtherGb GB)" }
            else { Add-Check 'disk' 'fail' "$ddcFree GB free on $ddcRoot, the derived-data drive, below the $DiskFloorOtherGb GB floor" }
        }
    }
} catch {
    Add-Check 'disk' 'fail' "derived-data drive free space could not be read: $($_.Exception.Message)"
}

# unreal_install: when a project exists, the UE 5.9 install must be complete (version, editor command, Build.bat).
# No project yet is fine.
if (-not $uproject) { Add-Check 'unreal_install' 'ok' 'no .uproject yet, so no engine is needed' }
else {
    $engineRoot = $env:UE_ROOT
    if (-not $engineRoot -and (Get-Command Find-Engine -ErrorAction SilentlyContinue)) {
        try { $engineRoot = Find-Engine -Uproject $uproject } catch { $engineRoot = $null }
    }
    $install = Test-EngineInstall -Root $engineRoot -Want '5.9'
    if ($install.Ok) { Add-Check 'unreal_install' 'ok' "Unreal Engine $($install.Version) at $engineRoot" }
    else { Add-Check 'unreal_install' 'fail' "Unreal Engine 5.9 is not usable: $($install.Problems -join '; ') (set UE_ROOT)" }
}

# stale_editor: no editor or build process from an earlier run is holding this checkout. Scoped to this checkout: a
# process counts when its executable or command line names the checkout, or when its parent does (its children, such as
# shader workers, are included). The editor that ensure-mcp.ps1 recorded for this checkout and its children are exempt.
# Nothing is stopped here; a stale process fails the check and the infra classifier decides what happens next.
$exempt = [System.Collections.Generic.HashSet[int]]::new()
$markerPath = [System.IO.Path]::Combine($repo, 'Saved', 'Factory', 'mcp-editor.json')
$recordedPid = 0
if (Test-Path -LiteralPath $markerPath) {
    try {
        $marker = Get-Content -LiteralPath $markerPath -Raw | ConvertFrom-Json
        if ($marker.pid) { $recordedPid = [int]$marker.pid }
    } catch { $recordedPid = 0 }
}
try {
    $watched = @('UnrealEditor.exe', 'UnrealEditor-Cmd.exe', 'UnrealBuildTool.exe', 'ShaderCompileWorker.exe', 'dotnet.exe')
    $all = @(Get-CimInstance -ClassName Win32_Process -ErrorAction Stop)
    $byParent = @{}
    foreach ($p in $all) { $byParent[[int]$p.ParentProcessId] = @($byParent[[int]$p.ParentProcessId]) + $p }
    if ($recordedPid -gt 0) {
        $queue = [System.Collections.Generic.Queue[int]]::new()
        $queue.Enqueue($recordedPid)
        while ($queue.Count -gt 0) {
            $current = $queue.Dequeue()
            if (-not $exempt.Add($current)) { continue }
            foreach ($child in @($byParent[$current])) { if ($child) { $queue.Enqueue([int]$child.ProcessId) } }
        }
    }
    $repoNeedle = $repo.TrimEnd('\')
    $ours = @{}
    foreach ($p in $all) {
        if ($p.Name -notin $watched) { continue }
        $path = [string]$p.ExecutablePath
        $line = [string]$p.CommandLine
        if (($path -and $path.IndexOf($repoNeedle, [System.StringComparison]::OrdinalIgnoreCase) -ge 0) -or
            ($line -and $line.IndexOf($repoNeedle, [System.StringComparison]::OrdinalIgnoreCase) -ge 0)) { $ours[[int]$p.ProcessId] = $p }
    }
    # Children of matched processes (a build's shader workers, for example) also belong to this checkout.
    $grown = $true
    while ($grown) {
        $grown = $false
        foreach ($id in @($ours.Keys)) {
            foreach ($child in @($byParent[[int]$id])) {
                if ($child -and $child.Name -in $watched -and -not $ours.ContainsKey([int]$child.ProcessId)) { $ours[[int]$child.ProcessId] = $child; $grown = $true }
            }
        }
    }
    $stale = @($ours.Values | Where-Object { -not $exempt.Contains([int]$_.ProcessId) })
    if ($stale.Count -eq 0) { Add-Check 'stale_editor' 'ok' 'no editor or build process from an earlier run is holding this checkout' }
    else { Add-Check 'stale_editor' 'fail' "$($stale.Count) editor or build process(es) from an earlier run hold this checkout ($((@($stale.Name) | Sort-Object -Unique) -join ', '))" }
} catch {
    Add-Check 'stale_editor' 'warn' "the process list could not be read: $($_.Exception.Message)"
}

# mcp_port (editor jobs only): the MCP port is free, or answered by the editor this checkout owns (the pid that
# ensure-mcp.ps1 recorded, or an UnrealEditor for this .uproject). Anything else is a foreign editor on the port.
if (-not $EditorJob) { Add-Check 'mcp_port' 'ok' 'not an editor job, so the MCP port is not used' }
else {
    try {
        $listener = Get-NetTCPConnection -State Listen -LocalPort $McpPort -ErrorAction SilentlyContinue | Select-Object -First 1
        if (-not $listener) { Add-Check 'mcp_port' 'ok' "port $McpPort is free" }
        else {
            $owner = [int]$listener.OwningProcess
            if ($recordedPid -gt 0 -and $owner -eq $recordedPid) { Add-Check 'mcp_port' 'ok' "port $McpPort is served by this checkout's editor (pid $owner)" }
            else {
                $ownerProc = Get-CimInstance -ClassName Win32_Process -Filter "ProcessId=$owner" -ErrorAction SilentlyContinue
                $projectPath = if ($uproject) { $uproject.FullName } else { '' }
                if ($ownerProc -and $ownerProc.Name -eq 'UnrealEditor.exe' -and $projectPath -and ([string]$ownerProc.CommandLine).IndexOf($projectPath, [System.StringComparison]::OrdinalIgnoreCase) -ge 0) {
                    Add-Check 'mcp_port' 'ok' "port $McpPort is served by the editor for this project (pid $owner)"
                }
                else { Add-Check 'mcp_port' 'fail' "MCP port $McpPort is answered by an editor this run does not own (pid $owner)" }
            }
        }
    } catch {
        Add-Check 'mcp_port' 'warn' "the listening ports could not be read: $($_.Exception.Message)"
    }
}

# lore_cli (tooling stage): the Lore CLI that sync-content.ps1 drives is installed when this runner has a Lore workspace or
# runs an editor job. The asset check runs in the validate stage, after the sync, so a mirror that is behind is not failed here.
if (-not $env:SKID_LORE_WORKSPACE -and -not $EditorJob) { Add-Check 'lore_cli' 'ok' 'no Lore workspace configured on this runner' }
else {
    $cli = Find-LoreCli
    if ($cli) { Add-Check 'lore_cli' 'ok' "the Lore CLI is at $cli" }
    else { Add-Check 'lore_cli' 'fail' 'the lore CLI is not on PATH or in the user bin folder, so the Lore content cannot be synced' }
}

Complete-Preflight
