<#
.SYNOPSIS  Scripted screenshots and short GIFs for verify: run a capture request on a fixed seed and fixed 60 fps.
.DESCRIPTION
  -Preflight  Say whether the capture driver can run here. Exit 0 when it can; otherwise exit 2 with the last
              line "REASON: ...". The verify run asks this before it pays for a model call.
  -Capture    Check the request (out/verify/capture.json) against the contract (factory/cli.mjs capture-check),
              then run it. Writes out/verify/*.png, *.gif and manifest.json, with a sha256 for each file.

  Frame-indexed input replay and screenshots need a game-side capture hook (a module that steps the simulation
  at a fixed rate, replays the scripted inputs by frame, and writes each shot). That hook is not built yet, so
  both modes refuse with a reason. Until it is, verify reports "No evidence" and the ping says why. Building the
  hook is a decision for a human (docs/factory.md#verify).

  Exit codes: 0 done; 2 cannot run (the last line is "REASON: ..."); 1 bad request.
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/capture.ps1 -Preflight
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/capture.ps1 -Capture out/verify/capture.json -Out out/verify
#>
param(
    [switch]$Preflight,
    [string]$Capture,
    [string]$Out = 'out/verify'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)

# The game-side capture hook. Flip to $true only when the hook exists and is verified deterministic.
# Until then this refusal is the true state, not a bug: the factory does not call this script while
# VERIFY_ENABLED is false (factory/lib/config.mjs), so no run reaches the refusal and no model call is paid for.
$HookBuilt = $false
$refusal = 'frame-indexed input replay and capture need a game-side hook (not built yet; see docs/factory.md#verify)'

if ($Preflight) {
    if (-not $HookBuilt) { Write-Host "REASON: $refusal"; exit 2 }
    exit 0
}

if (-not $Capture) { Write-Host 'usage: capture.ps1 -Preflight | -Capture <capture.json> [-Out <dir>]'; exit 1 }

# The request must satisfy the contract before anything runs.
Push-Location $root
try {
    & node (Join-Path $root 'factory/cli.mjs') capture-check --file $Capture
    if ($LASTEXITCODE -ne 0) { Write-Host 'REASON: capture request is not valid (see the lines above)'; exit 1 }
} finally { Pop-Location }

if (-not $HookBuilt) { Write-Host "REASON: $refusal"; exit 2 }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
exit 2
