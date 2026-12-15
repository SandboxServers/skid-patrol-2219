<#
.SYNOPSIS  Capture frame times on the reference scene and write Saved/Perf/latest.json.
           Budget and map come from factory/perf-budget.json.
#>
param(
    [string]$Map,
    [int]$Seconds,
    [int]$ResX = 2560,
    [int]$ResY = 1440
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'UnrealCommon.psm1') -Force

$root = Get-RepoRoot
$budget = Get-Content (Join-Path $root 'factory\perf-budget.json') -Raw | ConvertFrom-Json
if (-not $Map) { $Map = $budget.reference_map }
if (-not $Seconds) { $Seconds = $budget.seconds }
# The design target is a mid-range GPU; this box is faster, so it is held to a tighter local budget.
$limit = if ($env:SKID_PERF_BUDGET_MS) { [double]$env:SKID_PERF_BUDGET_MS } elseif ($budget.workstation_budget_ms) { [double]$budget.workstation_budget_ms } else { [double]$budget.budget_ms }
$outDir = Join-Path $root 'Saved\Perf'
New-Item -ItemType Directory -Force $outDir | Out-Null
$latest = Join-Path $outDir 'latest.json'
Remove-Item $latest -Force -ErrorAction SilentlyContinue   # never leave an old report to be read as this run's

$uproject = Find-Uproject
if (-not $uproject) {
    @{ status = 'no-project'; budget_ms = $limit } | ConvertTo-Json | Set-Content $latest
    Write-Host 'skid-patrol: no .uproject yet; wrote a no-project perf report.'
    exit 0
}
# /Game/... maps live under Content/; with no reference scene there is nothing to measure yet.
if ($Map -like '/Game/*') {
    $mapFile = Join-Path (Split-Path $uproject.FullName) ('Content' + $Map.Substring(5) + '.umap')
    if (-not (Test-Path $mapFile)) {
        [ordered]@{ status = 'no-scene'; map = $Map; budget_ms = $limit } | ConvertTo-Json | Set-Content $latest
        Write-Host "skid-patrol: reference map $Map is not built yet; wrote a no-scene perf report."
        exit 0
    }
}
$engine = Find-Engine $uproject
# -game on this engine writes under %LOCALAPPDATA%\UnrealEngine\<ver>\Saved, not the project's Saved (-csvOutputFolder is ignored), so watch both.
$csvDirs = @(
    (Join-Path $root 'Saved\Profiling\CSV'),
    (Join-Path $env:LOCALAPPDATA 'UnrealEngine\*\Saved\Profiling\CSV')
) | Where-Object { $_ }
# (-Filter does not combine with a wildcard directory, so resolve the directories first.)
function Get-Csvs { Resolve-Path $csvDirs -ErrorAction SilentlyContinue | ForEach-Object { Get-ChildItem -LiteralPath $_.Path -Filter *.csv -ErrorAction SilentlyContinue } }
$before = @(Get-Csvs | ForEach-Object FullName)
$frames = $Seconds * 60

$code = Invoke-Native (Get-EditorCmd $engine) @(
    $uproject.FullName, $Map, '-game', '-windowed', "-ResX=$ResX", "-ResY=$ResY",
    '-unattended', '-nosplash', '-NoSound', '-NoVSync', '-csvGpuStats',
    "-csvCaptureFrames=$frames", '-ExitAfterCsvProfiling', '-ExecCmds=t.MaxFPS 0'
)

$csv = Get-Csvs | Where-Object { $before -notcontains $_.FullName -and $_.Length -gt 0 } | Sort-Object LastWriteTime | Select-Object -Last 1
if (-not $csv) {
    [ordered]@{ status = 'failed'; reason = "no CSV profile produced (editor exit $code)"; map = $Map; budget_ms = $limit } | ConvertTo-Json | Set-Content $latest
    Write-Error "No CSV profile produced (exit $code)." -ErrorAction Continue
    exit 1
}

# CSV profiles end with metadata rows; keep numeric FrameTime rows only.
# The engine repeats some column names (e.g. FMsgLogf/FMsgLogfCount), which Import-Csv rejects: give every header a unique name.
$lines = Get-Content $csv.FullName
$seen = @{}
$header = ($lines[0] -split ',') | ForEach-Object { if ($seen[$_]++) { "$_#$($seen[$_])" } else { $_ } }
$rows = $lines | Select-Object -Skip 1 | ConvertFrom-Csv -Header $header | Where-Object { $_.FrameTime -as [double] }
function Stat([string]$col) {
    $v = @($rows | ForEach-Object { $_.$col -as [double] } | Where-Object { $_ -ne $null } | Sort-Object)
    if (-not $v) { return $null }
    [pscustomobject]@{
        avg = [Math]::Round(($v | Measure-Object -Average).Average, 2)
        p95 = [Math]::Round($v[[Math]::Min($v.Count - 1, [int][Math]::Ceiling($v.Count * 0.95) - 1)], 2)
        max = [Math]::Round($v[-1], 2)
    }
}
$report = [ordered]@{
    status     = 'ok'
    map        = $Map
    resolution = "${ResX}x${ResY}"
    frames     = $rows.Count
    budget_ms  = $limit
    target_ms  = $budget.budget_ms
    frame      = Stat 'FrameTime'
    game       = Stat 'GameThreadTime'
    render     = Stat 'RenderThreadTime'
    gpu        = Stat 'GPUTime'
    csv        = $csv.FullName
}
$report.within_budget = ($report.frame.p95 -le $limit)
$report | ConvertTo-Json -Depth 4 | Set-Content $latest
Write-Host ("Perf: p95 {0} ms / budget {1} ms ({2})" -f $report.frame.p95, $limit, $(if ($report.within_budget) { 'OK' } else { 'OVER' }))
