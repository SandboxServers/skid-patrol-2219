<#
.SYNOPSIS  Run Unreal Automation tests headless and fail if any fail.
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/test.ps1 -Filter SkidPatrol.Skid
.PARAMETER Filter  Test name prefix; join several with '+'.
#>
param(
    [string]$Filter = 'SkidPatrol',
    [switch]$WithRHI
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'UnrealCommon.psm1') -Force

$uproject = Exit-IfNoProject 'tests'
$engine = Find-Engine $uproject
$report = Join-Path (Get-RepoRoot) 'Saved\Automation\Latest'
if (Test-Path $report) { Remove-Item $report -Recurse -Force }

$editorArgs = @(
    $uproject.FullName,
    "-ExecCmds=Automation RunTests $Filter;Quit",
    '-TestExit=Automation Test Queue Empty',
    "-ReportExportPath=$report",
    '-unattended', '-nopause', '-nosplash', '-NoSound', '-stdout', '-FullStdOutLogOutput'
)
if (-not $WithRHI) { $editorArgs += '-nullrhi' }

$code = Invoke-Native (Get-EditorCmd $engine) $editorArgs

$index = Join-Path $report 'index.json'
if (-not (Test-Path $index)) { Write-Error "No automation report at $index (editor exit $code)." -ErrorAction Continue; exit ([Math]::Max(1, $code)) }
$r = Get-Content $index -Raw -Encoding utf8 | ConvertFrom-Json
$failed = @($r.tests | Where-Object state -eq 'Fail')
Write-Host ("Automation: {0} passed, {1} failed, {2} warnings, {3} not run" -f $r.succeeded, $r.failed, $r.succeededWithWarnings, $r.notRun)
foreach ($t in $failed) {
    Write-Host "FAIL $($t.fullTestPath)"
    foreach ($e in @($t.entries | Where-Object { $_.event.type -eq 'Error' } | Select-Object -First 5)) { Write-Host "    $($e.event.message)" }
}
if ($r.succeeded + $r.failed -eq 0) { Write-Warning "No tests matched '$Filter'." }
if ($failed.Count -gt 0 -or $r.failed -gt 0) { exit 1 }
