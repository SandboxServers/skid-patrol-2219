<#
.SYNOPSIS  Write BUILD.txt and SkidPatrol/playtest-stamp.json for a playtest build.
.DESCRIPTION
  Every source value is read first: the git SHA, the lore-manifest.json hash, the engine version, the tuning preset,
  the playtest question (factory/milestone.json) and the controls (docs/controls.json). A value that is missing or
  empty stops the script with exit 1, and nothing is written. -TuningPreset defaults to m1-default because no config
  source exists yet; the default is not a missing value, but an explicit empty value is.
.EXAMPLE
  pwsh -NoProfile -File scripts/unreal/write-build-info.ps1 -OutDir out/stage
#>
param(
    [Parameter(Mandatory)][string]$OutDir,
    [string]$RepoRoot = (Join-Path $PSScriptRoot '..\..'),
    [string]$GitSha,
    [string]$LoreManifestPath,
    [string]$EngineVersion,
    [string]$TuningPreset = 'm1-default',
    [string]$PlaytestQuestion,
    [string]$MilestonePath,
    [string]$ControlsPath
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'UnrealCommon.psm1') -Force

# The inspiration credit. CLAUDE.md requires it in every release. docs/originality/denylist.json allowlists this exact
# line for the originality check, and tests/playtest-build-info.test.mjs keeps the two equal.
$Credit = 'Inspired by TD2192 by P-Squared Productions.'
$FirewallNote = 'Windows Firewall asks to allow the packaged exe on first launch. Allow it on the playtest machine, or the first launch looks hung behind the dialog.'
$SchemeNames = @('classic', 'modern')
$Width = 78

function Stop-Build([string]$Message) {
    [Console]::Error.WriteLine("write-build-info: $Message")
    exit 1
}

function Get-Root {
    $resolved = Resolve-Path -LiteralPath $RepoRoot -ErrorAction SilentlyContinue
    if (-not $resolved) { Stop-Build "repo root not found: $RepoRoot" }
    $resolved.Path
}

# Words wrapped to Width columns. The first line starts with Indent, continuation lines with Hanging.
function Wrap-Text([string]$Text, [string]$Indent, [string]$Hanging) {
    $out = New-Object System.Collections.Generic.List[string]
    $line = $Indent
    $empty = $true
    foreach ($word in ($Text -split '\s+' | Where-Object { $_ -ne '' })) {
        if ($empty) { $line += $word; $empty = $false; continue }
        if (($line.Length + 1 + $word.Length) -le $Width) { $line += ' ' + $word }
        else { $out.Add($line); $line = $Hanging + $word }
    }
    if (-not $empty) { $out.Add($line) }
    return , $out.ToArray()
}

$root = Get-Root

# ---- source values ----

if (-not $PSBoundParameters.ContainsKey('GitSha')) {
    $GitSha = (& git -C $root rev-parse HEAD 2>$null | Select-Object -First 1)
}
if ($GitSha -notmatch '^[0-9a-f]{40}$') { Stop-Build 'missing source value: git SHA (40 hex digits)' }

if (-not $PSBoundParameters.ContainsKey('LoreManifestPath')) {
    $LoreManifestPath = Join-Path $root 'lore-manifest.json'
}
if (-not $LoreManifestPath -or -not (Test-Path -LiteralPath $LoreManifestPath -PathType Leaf)) {
    Stop-Build 'missing source value: lore-manifest.json'
}
$LoreHash = (Get-FileHash -LiteralPath $LoreManifestPath -Algorithm SHA256).Hash.ToLowerInvariant()

if (-not $PSBoundParameters.ContainsKey('EngineVersion')) {
    try {
        $uproject = Get-ChildItem -LiteralPath $root -Filter '*.uproject' | Select-Object -First 1
        if ($uproject) { $EngineVersion = Get-EngineVersion (Find-Engine $uproject) }
    } catch {
        $EngineVersion = $null
    }
}
if (-not $EngineVersion -or -not $EngineVersion.Trim()) { Stop-Build 'missing source value: engine version' }

if (-not $TuningPreset -or -not $TuningPreset.Trim()) { Stop-Build 'missing source value: tuning preset' }

if (-not $PSBoundParameters.ContainsKey('PlaytestQuestion')) {
    if (-not $PSBoundParameters.ContainsKey('MilestonePath')) {
        $MilestonePath = Join-Path $root 'factory/milestone.json'
    }
    if (-not $MilestonePath -or -not (Test-Path -LiteralPath $MilestonePath -PathType Leaf)) {
        Stop-Build 'missing source value: factory/milestone.json'
    }
    $PlaytestQuestion = (Get-Content -LiteralPath $MilestonePath -Raw | ConvertFrom-Json).playtest_question
}
if (-not $PlaytestQuestion -or -not $PlaytestQuestion.Trim()) { Stop-Build 'missing source value: playtest question' }

if (-not $PSBoundParameters.ContainsKey('ControlsPath')) {
    $ControlsPath = Join-Path $root 'docs/controls.json'
}
if (-not $ControlsPath -or -not (Test-Path -LiteralPath $ControlsPath -PathType Leaf)) {
    Stop-Build 'missing source value: docs/controls.json'
}
$controls = Get-Content -LiteralPath $ControlsPath -Raw | ConvertFrom-Json
$controlLines = New-Object System.Collections.Generic.List[string]
$controlSections = New-Object System.Collections.Generic.List[object]
foreach ($scheme in $SchemeNames) {
    $section = $controls.schemes.$scheme
    if (-not $section) { Stop-Build "missing source value: controls scheme $scheme" }
    $rows = New-Object System.Collections.Generic.List[object]
    foreach ($prop in $section.PSObject.Properties) {
        $label = [string]$prop.Value.label
        $displays = @($prop.Value.bindings | ForEach-Object { [string]$_.display } | Where-Object { $_ })
        if (-not $label.Trim() -or $displays.Count -eq 0) { Stop-Build "missing source value: controls $scheme $($prop.Name)" }
        $rows.Add([pscustomobject]@{ Label = $label; Keys = ($displays -join ', ') })
        $controlLines.Add("$scheme - $($label): $($displays -join ', ')")
    }
    $controlSections.Add([pscustomobject]@{ Name = $scheme; Rows = $rows })
}

# ---- BUILD.txt ----

$lines = New-Object System.Collections.Generic.List[string]
$lines.Add('Skid Patrol 2219: playtest build')
$lines.Add('=================================')
$lines.Add('')
$lines.Add('Build')
$lines.Add("  Git SHA:          $GitSha")
$lines.Add("  Engine:           Unreal Engine $($EngineVersion.Trim())")
$lines.Add("  Tuning preset:    $($TuningPreset.Trim())")
$lines.Add('  Lore manifest (lore-manifest.json, sha256):')
$lines.Add("    $LoreHash")
$lines.Add('')
$lines.Add('Playtest question')
foreach ($l in (Wrap-Text $PlaytestQuestion.Trim() '  ' '  ')) { $lines.Add($l) }
$lines.Add('')
$lines.Add('Controls')
foreach ($l in (Wrap-Text 'Classic and Modern are two control schemes. Tab switches between them during play.' '  ' '  ')) { $lines.Add($l) }
foreach ($section in $controlSections) {
    $lines.Add("  $($section.Name.Substring(0, 1).ToUpperInvariant() + $section.Name.Substring(1)):")
    foreach ($row in $section.Rows) {
        foreach ($l in (Wrap-Text "$($row.Label): $($row.Keys)" '    ' '      ')) { $lines.Add($l) }
    }
}
$lines.Add('')
$lines.Add('Windows Firewall')
foreach ($l in (Wrap-Text $FirewallNote '  ' '  ')) { $lines.Add($l) }
$lines.Add('')
$lines.Add('Credit')
$lines.Add($Credit)

$buildText = ($lines -join "`n") + "`n"

# ---- playtest-stamp.json ----

$stamp = [ordered]@{
    git_sha              = $GitSha
    lore_manifest_sha256 = $LoreHash
    engine_version       = $EngineVersion.Trim()
    tuning_preset        = $TuningPreset.Trim()
    controls             = @($controlLines)
    playtest_question    = $PlaytestQuestion.Trim()
    inspiration_credit   = $Credit
}
$stampText = (($stamp | ConvertTo-Json -Depth 4) -replace "`r`n", "`n") + "`n"

# ---- write (only after every source value is known) ----

$stampDir = Join-Path $OutDir 'SkidPatrol'
New-Item -ItemType Directory -Force -Path $stampDir | Out-Null
$utf8 = New-Object System.Text.UTF8Encoding($false)
[System.IO.File]::WriteAllText((Join-Path $OutDir 'BUILD.txt'), $buildText, $utf8)
[System.IO.File]::WriteAllText((Join-Path $stampDir 'playtest-stamp.json'), $stampText, $utf8)
Write-Host "Wrote $(Join-Path $OutDir 'BUILD.txt') and SkidPatrol/playtest-stamp.json"
