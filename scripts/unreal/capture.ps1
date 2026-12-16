<#
.SYNOPSIS  Scripted screenshots and short GIFs for verify, from the game-side capture hook (SkidPatrol module).
.DESCRIPTION
  -Preflight    Check the environment (project, engine, game binaries, the reference map), launch the game once with
                -SkidCaptureProbe to confirm the hook is in the build, then say whether capture can run.
  -Capture <f>  Check the request <f> against the contract (factory/cli.mjs capture-check), then run it on the fixed
                seed and fixed 60 fps at 1280x720 with a real RHI. Writes <Out>/*.png, *.gif and manifest.json, then
                checks the manifest against the request (factory/cli.mjs capture-manifest-check).
  -Determinism  Run factory/capture/harborline-course.json twice (<Out>/run-a and <Out>/run-b), check both manifests,
                and compare them: sim-state hashes must match exactly, shot pixels inside the tolerance
                (factory/cli.mjs capture-compare).

  Exit codes: 0 done. 1 the request or a check failed (the output says why). 2 cannot run; the last line is
  "REASON: ...". Every run has a 5-minute timeout. Nothing here uses the Unreal MCP server.

  The hook is built but not switched on: $HookBuilt stays $false until the tolerance is calibrated (#86).
  Screenshots need a GPU, so a -nullrhi machine can run -Preflight but never -Capture or -Determinism.
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/capture.ps1 -Preflight
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/capture.ps1 -Capture out/verify/capture.json -Out out/verify
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/capture.ps1 -Determinism
#>
param(
    [switch]$Preflight,
    [string]$Capture,
    [switch]$Determinism,
    [string]$Out = 'out/verify'
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'UnrealCommon.psm1') -Force
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
Push-Location $root

# The game-side capture hook. Flip to $true only after the tolerance is calibrated on the reference runner
# (BATTLESTATION-unreal, RTX 4090) and the determinism run passes (#86). Until then this refusal is the true
# state, not a bug: the factory does not call this script while VERIFY_ENABLED is false (factory/lib/config.mjs).
$HookBuilt = $false
$refusal = 'hook built, not yet calibrated and switched on (see #86)'

$TimeoutMs = 300000
$MapFile = 'Content/Maps/L_Harborline_Course.umap'
$Track = 'factory/capture/harborline-course.json'

function Stop-Run([string]$Reason, [int]$Code = 2) {
    Write-Host "REASON: $Reason"
    exit $Code
}

function Resolve-Path-Under-Root([string]$Path) {
    if ([IO.Path]::IsPathRooted($Path)) { return [IO.Path]::GetFullPath($Path) }
    return [IO.Path]::GetFullPath((Join-Path $root $Path))
}

# Project, engine, game binaries and the reference map. Each missing piece is a reason to refuse.
function Get-Setup {
    $uproject = Find-Uproject
    if (-not $uproject) { Stop-Run 'no .uproject in the repository yet' }
    try { $engine = Find-Engine $uproject } catch { Stop-Run "no Unreal Engine install found: $($_.Exception.Message)" }
    if (-not $engine) { Stop-Run 'no Unreal Engine install found' }
    $exe = Join-Path $engine 'Engine\Binaries\Win64\UnrealEditor.exe'
    if (-not (Test-Path $exe)) { Stop-Run "UnrealEditor.exe not found under $engine" }
    if (-not (Test-Path (Join-Path $root 'Binaries\Win64\UnrealEditor-SkidPatrol.dll'))) {
        Stop-Run 'the game modules are not built (run scripts/unreal/build.ps1)'
    }
    if (-not (Test-Path (Join-Path $root $MapFile))) { Stop-Run "the reference map $MapFile is missing" }
    [pscustomobject]@{ Uproject = $uproject.FullName; Exe = $exe }
}

# One editor run with the game's standalone launch. Output goes to files so a timeout still leaves a log.
function Invoke-Game([string]$Exe, [string]$Uproject, [string[]]$Switches) {
    $stem = Join-Path ([IO.Path]::GetTempPath()) ('skid-capture-' + [guid]::NewGuid().ToString('N'))
    $line = (@("`"$Uproject`"") + $Switches) -join ' '
    $p = Start-Process -FilePath $Exe -ArgumentList $line -PassThru -NoNewWindow `
        -RedirectStandardOutput "$stem.out" -RedirectStandardError "$stem.err"
    $done = $p.WaitForExit($TimeoutMs)
    if (-not $done) {
        try { $p.Kill() } catch { }
        $p.WaitForExit()
    }
    $text = ''
    foreach ($f in @("$stem.out", "$stem.err")) {
        if (Test-Path $f) {
            $text += (Get-Content $f -Raw -ErrorAction SilentlyContinue) + "`n"
            Remove-Item $f -ErrorAction SilentlyContinue
        }
    }
    [pscustomobject]@{ TimedOut = (-not $done); ExitCode = $(if ($done) { $p.ExitCode } else { -1 }); Output = $text }
}

# The last REASON line the hook printed, if any.
function Get-GameReason($Result) {
    $hits = @($Result.Output -split "`r?`n" | Where-Object { $_ -match 'REASON:\s*\S' })
    if ($hits.Count -eq 0) { return $null }
    return (($hits[-1] -replace '^.*?REASON:\s*', '').Trim())
}

# Runs the probe: the hook must be in the build and say so in the probe file.
function Invoke-Probe($Setup, [string]$OutDir) {
    New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
    $probe = Join-Path $OutDir 'probe.json'
    Remove-Item $probe -ErrorAction SilentlyContinue
    $r = Invoke-Game $Setup.Exe $Setup.Uproject @(
        '-game', "-SkidCaptureProbe=`"$probe`"", '-unattended', '-nopause', '-nosplash', '-NoSound',
        '-nullrhi', '-stdout', '-FullStdOutLogOutput')
    if ($r.TimedOut) { Stop-Run 'the probe launch timed out after 5 minutes' }
    if (-not (Test-Path $probe)) { Stop-Run "the probe wrote nothing (editor exit $($r.ExitCode)); the hook is not in this build" }
    $json = Get-Content $probe -Raw | ConvertFrom-Json
    if ($json.hook -ne 'skid-capture') { Stop-Run 'the probe file does not name the skid-capture hook' }
    Write-Host "probe: hook $($json.hook), schema $($json.schema), engine $($json.engine_version)"
}

# One capture run into $OutDir, then the manifest check. A failed run is a cannot-run, a bad manifest a failed check.
function Invoke-CaptureRun($Setup, [string]$RequestPath, [string]$OutDir) {
    New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
    Remove-Item (Join-Path $OutDir 'manifest.json') -ErrorAction SilentlyContinue
    $r = Invoke-Game $Setup.Exe $Setup.Uproject @(
        '-game', "-SkidCapture=`"$RequestPath`"", "-SkidCaptureOut=`"$OutDir`"",
        '-windowed', '-ResX=1280', '-ResY=720', '-unattended', '-nopause', '-nosplash', '-NoSound',
        '-stdout', '-FullStdOutLogOutput')
    if ($r.TimedOut) { Stop-Run 'the capture run timed out after 5 minutes' }
    $reason = Get-GameReason $r
    if ($r.ExitCode -ne 0 -or $r.Output -notmatch 'CAPTURE OK') {
        if ($reason) { Stop-Run $reason }
        Stop-Run "the capture run exited $($r.ExitCode) without CAPTURE OK"
    }
    & node (Join-Path $root 'factory/cli.mjs') capture-manifest-check --request $RequestPath --dir $OutDir
    if ($LASTEXITCODE -ne 0) { Write-Host 'REASON: the manifest does not match the request (see the lines above)'; exit 1 }
    Write-Host "capture: $OutDir"
}

function Test-Request([string]$RequestPath) {
    if (-not (Test-Path $RequestPath)) { Stop-Run "capture request not found: $RequestPath" 1 }
    & node (Join-Path $root 'factory/cli.mjs') capture-check --file $RequestPath
    if ($LASTEXITCODE -ne 0) { Stop-Run 'capture request is not valid (see the lines above)' 1 }
}

$OutDir = Resolve-Path-Under-Root $Out

if ($Preflight) {
    $setup = Get-Setup
    Invoke-Probe $setup $OutDir
    if (-not $HookBuilt) { Stop-Run $refusal }
    exit 0
}

if ($Capture) {
    $request = Resolve-Path-Under-Root $Capture
    Test-Request $request
    $setup = Get-Setup
    if (-not $HookBuilt) { Stop-Run $refusal }
    Invoke-CaptureRun $setup $request $OutDir
    exit 0
}

if ($Determinism) {
    $track = Resolve-Path-Under-Root $Track
    Test-Request $track
    $setup = Get-Setup
    if (-not $HookBuilt) { Stop-Run $refusal }
    $a = Join-Path $OutDir 'run-a'
    $b = Join-Path $OutDir 'run-b'
    Invoke-CaptureRun $setup $track $a
    Invoke-CaptureRun $setup $track $b
    & node (Join-Path $root 'factory/cli.mjs') capture-compare --a $a --b $b
    if ($LASTEXITCODE -ne 0) { Write-Host 'REASON: the two runs differ (determinism check failed; see above)'; exit 1 }
    exit 0
}

Write-Host 'usage: capture.ps1 -Preflight | -Capture <capture.json> [-Out <dir>] | -Determinism [-Out <dir>]'
exit 1
