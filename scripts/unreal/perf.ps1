<#
.SYNOPSIS  Capture frame times on the reference scene and write Saved/Perf/latest.json.
           Budget and map come from factory/perf-budget.json.
           The capture starts with load and warm-up frames (shader, PSO and streaming work). scripts/unreal/perf-frames.mjs
           classifies them; the report's frame stats, hitch count and p95 gate use gameplay frames only.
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
$port = Get-McpPort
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
    "-csvCaptureFrames=$frames", '-ExitAfterCsvProfiling', '-ExecCmds=t.MaxFPS 0',
    "-ModelContextProtocolPort=$port"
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

# Classify the frames (load, warm-up, gameplay) and compute the stats in Node, so the rule is tested in one place.
# The thresholds come from factory/perf-budget.json; perf-frames.mjs refuses to run without them.
$framesIn = [ordered]@{
    thresholds = [ordered]@{
        load_frame_ms       = $budget.load_frame_ms
        warmup_min_seconds  = $budget.warmup_min_seconds
        warmup_median_factor = $budget.warmup_median_factor
        hitch_ms            = $budget.hitch_ms
        min_gameplay_frames = $budget.min_gameplay_frames
    }
    rows = @($rows | ForEach-Object {
        [ordered]@{
            FrameTime        = $_.FrameTime
            GameThreadTime   = $_.GameThreadTime
            RenderThreadTime = $_.RenderThreadTime
            GPUTime          = $_.GPUTime
        }
    })
}
$framesPath = Join-Path $outDir 'frames-input.json'
$framesIn | ConvertTo-Json -Depth 4 -Compress | Set-Content -LiteralPath $framesPath -Encoding utf8
try {
    $classified = & node (Join-Path $PSScriptRoot 'perf-frames.mjs') $framesPath
    if ($LASTEXITCODE -ne 0) { throw "perf-frames.mjs failed (exit $LASTEXITCODE): $($classified -join ' ')" }
    $result = ($classified -join "`n") | ConvertFrom-Json
} finally {
    Remove-Item -LiteralPath $framesPath -Force -ErrorAction SilentlyContinue
}

$report = [ordered]@{ status = $result.status }
if ($result.reason) { $report.reason = $result.reason }
$report.map                 = $Map
$report.resolution          = "${ResX}x${ResY}"
$report.frames              = $result.frames_total
$report.frames_total        = $result.frames_total
$report.frames_load         = $result.frames_load
$report.frames_warmup       = $result.frames_warmup
$report.load_ms             = $result.load_ms
$report.load_max_ms         = $result.load_max_ms
$report.frame_all_max_ms    = $result.frame_all_max_ms
$report.hitch_ms            = $result.hitch_ms
$report.min_gameplay_frames = $result.min_gameplay_frames
$report.gameplay            = $result.gameplay
$report.budget_ms           = $limit
$report.target_ms           = $budget.budget_ms
# frame, game, render and gpu are gameplay frames only. The gate is the gameplay p95.
$report.frame               = $result.frame
$report.game                = $result.game
$report.render              = $result.render
$report.gpu                 = $result.gpu
$report.csv                 = $csv.FullName
$p95 = $result.frame.p95
$report.within_budget = ($report.status -eq 'ok' -and $null -ne $p95 -and [double]$p95 -le $limit)
$report | ConvertTo-Json -Depth 4 | Set-Content $latest

if ($report.status -ne 'ok') {
    Write-Error "Perf capture failed: $($result.reason)" -ErrorAction Continue
    exit 1
}
$excluded = $result.frames_load + $result.frames_warmup
Write-Host ("Perf: gameplay p95 {0} ms / budget {1} ms ({2}); gameplay max {3} ms; excluded {4} load/warm-up frames" -f $p95, $limit, $(if ($report.within_budget) { 'OK' } else { 'OVER' }), $result.gameplay.max, $excluded)
