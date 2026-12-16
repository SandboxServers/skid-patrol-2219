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
# Check ids map to infrastructure classes in factory/lib/infra.mjs (CHECK_CLASS): workspace, git, clock -> workspace_corrupt;
# disk -> disk_low; unreal_install, tools -> tooling_missing; stale_editor -> stale_process; mcp_port -> port_conflict;
# lore -> lore_behind.

[CmdletBinding()]
param(
    [string]$WorkRoot = $env:SKID_WORK_ROOT,
    [int]$DiskFloorGb = 40,
    [int]$McpPort = 0
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$repo = Resolve-Path (Join-Path $PSScriptRoot '..\..') | Select-Object -ExpandProperty Path
if (-not $WorkRoot) { $WorkRoot = $repo }
if ($McpPort -eq 0) { $McpPort = if ($env:SKID_MCP_PORT -match '^\d+$') { [int]$env:SKID_MCP_PORT } else { 8000 } }

$results = [System.Collections.Generic.List[object]]::new()

function Add-Check([string]$Id, [string]$Status, [string]$Detail) {
    # One line, no newlines or pipes that a reader could mistake for structure.
    $clean = ($Detail -replace '[\r\n]+', ' ').Trim()
    if ($clean.Length -gt 160) { $clean = $clean.Substring(0, 160) }
    $results.Add([pscustomobject]@{ id = $Id; status = $Status; detail = $clean })
    Write-Output "CHECK $Id $Status $clean"
}

function Test-Native([string]$Exe, [string[]]$Arguments) {
    $cmd = Get-Command $Exe -ErrorAction SilentlyContinue
    if (-not $cmd) { return $null }
    & $cmd.Source @Arguments 2>$null | Out-Null
    return $LASTEXITCODE
}

# workspace: the work root exists and accepts a write (probe file, removed at once).
try {
    if (-not (Test-Path -LiteralPath $WorkRoot -PathType Container)) { throw "the work root $WorkRoot is missing" }
    $probe = Join-Path $WorkRoot (".preflight-probe-" + [guid]::NewGuid().ToString('N'))
    try { [System.IO.File]::WriteAllText($probe, 'probe') } finally { Remove-Item -LiteralPath $probe -Force -ErrorAction SilentlyContinue }
    Add-Check 'workspace' 'ok' "writable: $WorkRoot"
} catch {
    Add-Check 'workspace' 'fail' "the work root is not writable: $($_.Exception.Message)"
}

# git: the checkout is a repository whose HEAD resolves.
$gitRc = Test-Native 'git' @('-C', $repo, 'rev-parse', '--verify', '--quiet', 'HEAD')
if ($null -eq $gitRc) { Add-Check 'git' 'fail' 'git is not on PATH, so the checkout cannot be verified' }
elseif ($gitRc -ne 0) { Add-Check 'git' 'fail' 'the checkout is not a repository with a HEAD' }
else { Add-Check 'git' 'ok' 'the checkout is a repository with a HEAD' }

# clock: the runner's clock is after the project's own history (a clock stuck at an epoch breaks signed and timed work).
$now = [DateTime]::UtcNow
if ($now.Year -ge 2025) { Add-Check 'clock' 'ok' "UTC $($now.ToString('yyyy-MM-ddTHH:mm:ssZ'))" }
else { Add-Check 'clock' 'fail' "the runner clock reads $($now.Year), which is before the project's history" }

# disk: free space on the work root's drive clears the floor (config: DISK_FLOOR_WORKSPACE_GB).
try {
    $root = [System.IO.Path]::GetPathRoot((Resolve-Path -LiteralPath $WorkRoot).Path)
    $free = [math]::Floor((New-Object System.IO.DriveInfo $root).AvailableFreeSpace / 1GB)
    if ($free -ge $DiskFloorGb) { Add-Check 'disk' 'ok' "$free GB free on $root (floor $DiskFloorGb GB)" }
    else { Add-Check 'disk' 'fail' "$free GB free on $root, below the $DiskFloorGb GB floor" }
} catch {
    Add-Check 'disk' 'fail' "free space could not be read: $($_.Exception.Message)"
}

# unreal_install: when a project exists, a UE 5.9 install must be found. No project yet is fine.
$uproject = Get-ChildItem -LiteralPath $repo -Filter '*.uproject' -File -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $uproject) { Add-Check 'unreal_install' 'ok' 'no .uproject yet, so no engine is needed' }
else {
    $engine = $env:UE_ROOT
    if (-not $engine -or -not (Test-Path -LiteralPath (Join-Path $engine 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe'))) {
        try {
            Import-Module (Join-Path $repo 'scripts\unreal\UnrealCommon.psm1') -Force -DisableNameChecking
            $engine = Find-Engine
        } catch { $engine = $null }
    }
    if ($engine) { Add-Check 'unreal_install' 'ok' "Unreal Engine found at $engine" }
    else { Add-Check 'unreal_install' 'fail' 'no Unreal Engine install found for the project (set UE_ROOT)' }
}

# stale_editor: no editor or build tool from an earlier run is holding this checkout. Never stopped here.
$stale = @(Get-Process -Name 'UnrealEditor', 'UnrealEditor-Cmd', 'UnrealBuildTool', 'ShaderCompileWorker' -ErrorAction SilentlyContinue)
if ($stale.Count -eq 0) { Add-Check 'stale_editor' 'ok' 'no editor or build process is running' }
else { Add-Check 'stale_editor' 'fail' "$($stale.Count) editor or build process(es) already running ($(($stale.ProcessName | Sort-Object -Unique) -join ', '))" }

# mcp_port: the editor's MCP port is free for this run to claim.
$listener = $null
try { $listener = Get-NetTCPConnection -State Listen -LocalPort $McpPort -ErrorAction SilentlyContinue | Select-Object -First 1 } catch { $listener = $null }
if (-not $listener) { Add-Check 'mcp_port' 'ok' "port $McpPort is free" }
else { Add-Check 'mcp_port' 'fail' "MCP port $McpPort is answered by another process (pid $($listener.OwningProcess))" }

# lore: when this runner has a Lore workspace, it exists. Unset means the runner does not use Lore.
if (-not $env:SKID_LORE_WORKSPACE) { Add-Check 'lore' 'ok' 'no Lore workspace configured on this runner' }
elseif (Test-Path -LiteralPath $env:SKID_LORE_WORKSPACE -PathType Container) { Add-Check 'lore' 'ok' "Lore workspace present: $($env:SKID_LORE_WORKSPACE)" }
else { Add-Check 'lore' 'fail' "the Lore workspace $($env:SKID_LORE_WORKSPACE) is missing" }

# tools: the commands the factory's own steps need.
$missing = @('node', 'git') | Where-Object { -not (Get-Command $_ -ErrorAction SilentlyContinue) }
if ($missing) { Add-Check 'tools' 'fail' "missing on PATH: $($missing -join ', ')" }
else { Add-Check 'tools' 'ok' 'node and git are on PATH' }

$failed = @($results | Where-Object { $_.status -eq 'fail' })
$ok = $failed.Count -eq 0
$summary = [ordered]@{
    ok = $ok
    checks = $results.Count
    failed = @($failed | ForEach-Object { $_.id })
    warned = @($results | Where-Object { $_.status -eq 'warn' } | ForEach-Object { $_.id })
    host = $env:COMPUTERNAME
    checked_at = $now.ToString('yyyy-MM-ddTHH:mm:ssZ')
}
Write-Output ($summary | ConvertTo-Json -Compress)

if ($ok) { exit 0 }
$first = $failed[0]
Write-Output "REASON: $($first.id) failed: $($first.detail)"
exit 2
