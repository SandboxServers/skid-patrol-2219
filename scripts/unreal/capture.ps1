<#
.SYNOPSIS  Scripted screenshots and short GIFs for verify, from the game-side capture hook (SkidPatrol module).
.DESCRIPTION
  -Preflight    Check the environment (project, engine, game binaries, the reference map), launch the game once with
                -SkidCaptureProbe to confirm the hook is in the build, then say whether capture can run.
  -Capture <f>  Check the request <f> against the contract (factory/cli.mjs capture-check), then run it on the fixed
                seed and fixed 60 fps at 1280x720 with a real RHI. Writes <Out>/*.png, *.gif and manifest.json, then
                checks the manifest against the request (factory/cli.mjs capture-manifest-check).
  -Determinism [-Request <json>] [-Runs N] [-Out <dir>]
                Runs the request (default factory/capture/harborline-course.json) N times (default 2, at least 2)
                into <Out>/run-1 .. run-N (default out/verify/determinism). It does the preflight checks itself and
                runs the hook whatever $HookBuilt says: this is how the hook is proven before #86. Each run's
                manifest is checked, then every pair is compared (factory/cli.mjs capture-compare): sim-state
                hashes must match exactly and shot pixels must sit inside the provisional tolerance. It prints each
                shot's largest mean difference and the fraction of pixels over 8/255. With -Runs 10 or more it also
                prints capture-calibrate (a measurement for #86; it does not set the tolerance).

  Exit codes: 0 done. 1 the request, a check or a determinism comparison failed (the output names the shot and the
  measured difference). 2 cannot run; the last line is "REASON: ...". Every run has a 5-minute timeout. Nothing
  here uses the Unreal MCP server.

  The hook is built but not switched on: $HookBuilt stays $false, so -Capture and -Preflight still refuse until the
  tolerance is calibrated (#86). Screenshots need a GPU, so a -nullrhi machine can run -Preflight but never -Capture
  or -Determinism.
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/capture.ps1 -Preflight
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/capture.ps1 -Capture out/verify/capture.json -Out out/verify
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/capture.ps1 -Determinism -Runs 2
#>
param(
    [switch]$Preflight,
    [string]$Capture,
    [switch]$Determinism,
    [string]$Request,
    [int]$Runs = 2,
    [string]$Out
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

function ConvertTo-Number([string]$Text) {
    $n = 0.0
    if ([double]::TryParse($Text, [Globalization.NumberStyles]::Float, [Globalization.CultureInfo]::InvariantCulture, [ref]$n)) { return $n }
    return $null
}

function Format-Number($Value) {
    if ($null -eq $Value) { return 'n/a' }
    return ([double]$Value).ToString([Globalization.CultureInfo]::InvariantCulture)
}

# Compares every pair of runs with factory/cli.mjs capture-compare (sim-state hashes exact, pixels inside the
# tolerance). Prints, per shot, the largest mean difference and the largest fraction over 8/255 across all pairs.
# Returns the failures, one line each, naming the shot or the sim state and the pair it came from.
function Compare-Runs([string[]]$Dirs) {
    $failures = New-Object System.Collections.Generic.List[string]
    $shots = [ordered]@{}
    for ($i = 0; $i -lt $Dirs.Count; $i++) {
        for ($j = $i + 1; $j -lt $Dirs.Count; $j++) {
            $pair = "$(Split-Path -Leaf $Dirs[$i]) vs $(Split-Path -Leaf $Dirs[$j])"
            $output = @(& node (Join-Path $root 'factory/cli.mjs') capture-compare --a $Dirs[$i] --b $Dirs[$j] 2>&1 | ForEach-Object { "$_" })
            $code = $LASTEXITCODE
            $pairFailed = $false
            foreach ($line in $output) {
                if ($line -match '^(?<name>[a-z0-9-]+): (?<verdict>match|DIFFERS) meanDiff=(?<mean>\S+) fracOver=(?<frac>\S+)') {
                    $name = $Matches['name']
                    $mean = ConvertTo-Number $Matches['mean']
                    $frac = ConvertTo-Number $Matches['frac']
                    $differs = $Matches['verdict'] -eq 'DIFFERS'
                    if (-not $shots.Contains($name)) {
                        $shots[$name] = [pscustomobject]@{ Mean = $null; Frac = $null; Pair = $pair }
                    }
                    $row = $shots[$name]
                    if ($null -ne $mean -and ($null -eq $row.Mean -or $mean -gt $row.Mean)) { $row.Mean = $mean; $row.Pair = $pair }
                    if ($null -ne $frac -and ($null -eq $row.Frac -or $frac -gt $row.Frac)) { $row.Frac = $frac }
                    if ($differs) {
                        $pairFailed = $true
                        $failures.Add("shot $name differs ($pair): $($line.Trim())")
                    }
                } elseif ($line -match 'sim state differs') {
                    $pairFailed = $true
                    $failures.Add("sim state differs ($pair): $(($line -replace '^sim state differs:\s*', '').Trim())")
                }
            }
            if ($code -ne 0 -and -not $pairFailed) {
                $failures.Add("capture-compare failed for ${pair}: $(@($output)[-1])")
            }
        }
    }

    Write-Host 'per shot, over every pair (meanDiff = mean absolute difference; fracOver = fraction of pixels over 8/255):'
    foreach ($name in $shots.Keys) {
        $row = $shots[$name]
        Write-Host ("  {0}: meanDiff={1} fracOver={2} (largest mean in {3})" -f $name, (Format-Number $row.Mean), (Format-Number $row.Frac), $row.Pair)
    }
    return [pscustomobject]@{ Failures = $failures; Shots = $shots }
}

# -Determinism: the preflight checks, N runs into run-<i>, each manifest checked, every pair compared.
# It ignores $HookBuilt: this is the one mode that proves the hook before #86 switches it on.
function Invoke-Determinism {
    $requestPath = if ($Request) { Resolve-Path-Under-Root $Request } else { Resolve-Path-Under-Root $Track }
    if ($Runs -lt 2) { Stop-Run "-Runs must be at least 2 (got $Runs)" 2 }
    Test-Request $requestPath
    $setup = Get-Setup
    Invoke-Probe $setup $OutDir

    $dirs = @()
    for ($i = 1; $i -le $Runs; $i++) {
        $dir = Join-Path $OutDir "run-$i"
        Invoke-CaptureRun $setup $requestPath $dir
        $dirs += $dir
    }

    $result = Compare-Runs $dirs
    if ($Runs -ge 10) {
        Write-Host 'capture-calibrate (a measurement for #86; it does not set the tolerance):'
        & node (Join-Path $root 'factory/cli.mjs') capture-calibrate --dirs ($dirs -join ',')
    }
    if ($result.Failures.Count -gt 0) {
        foreach ($failure in $result.Failures) { Write-Host "FAIL: $failure" }
        Write-Host "REASON: determinism failed: $($result.Failures[0])"
        exit 1
    }
    Write-Host "determinism: $($result.Shots.Count) shots inside tolerance across $Runs runs; sim state identical"
    exit 0
}

$OutDir = Resolve-Path-Under-Root $(if ($Out) { $Out } elseif ($Determinism) { 'out/verify/determinism' } else { 'out/verify' })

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
    Invoke-Determinism
}

Write-Host 'usage: capture.ps1 -Preflight | -Capture <capture.json> [-Out <dir>] | -Determinism [-Request <json>] [-Runs N] [-Out <dir>]'
exit 1
