<#
.SYNOPSIS  Run Unreal Automation tests headless. Fails unless the editor exits cleanly, at least one test
           ran, none failed, and none was skipped (not run) without being listed in -AllowNotRun.
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/test.ps1 -Filter SkidPatrol.Skid
.PARAMETER Filter      Test name prefix; join several with '+'.
.PARAMETER AllowNotRun Full test paths that may legitimately not run (a GPU-only test under -nullrhi, say).
#>
param(
    [string]$Filter = 'SkidPatrol',
    [switch]$WithRHI,
    [string[]]$AllowNotRun = @()
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'UnrealCommon.psm1') -Force

$uproject = Exit-IfNoProject 'tests'
$engine = Find-Engine $uproject
$report = Join-Path (Get-RepoRoot) 'Saved\Automation\Latest'
if (Test-Path $report) { Remove-Item $report -Recurse -Force }
$port = Get-McpPort

$editorArgs = @(
    $uproject.FullName,
    "-ExecCmds=Automation RunTests $Filter;Quit",
    '-TestExit=Automation Test Queue Empty',
    "-ReportExportPath=$report",
    '-unattended', '-nopause', '-nosplash', '-NoSound', '-stdout', '-FullStdOutLogOutput',
    "-ModelContextProtocolPort=$port"
)
if (-not $WithRHI) { $editorArgs += '-nullrhi' }

$code = Invoke-Native (Get-EditorCmd $engine) $editorArgs

$index = Join-Path $report 'index.json'
if (-not (Test-Path $index)) { Write-Error "No automation report at $index (editor exit $code). If no test matches '$Filter', the editor writes none." -ErrorAction Continue; exit ([Math]::Max(1, $code)) }
$r = Get-Content $index -Raw -Encoding utf8 | ConvertFrom-Json
$failed = @($r.tests | Where-Object state -eq 'Fail')
Write-Host ("Automation: {0} passed, {1} failed, {2} warnings, {3} not run" -f $r.succeeded, $r.failed, $r.succeededWithWarnings, $r.notRun)
foreach ($t in $failed) {
    Write-Host "FAIL $($t.fullTestPath)"
    foreach ($e in @($t.entries | Where-Object { $_.event.type -eq 'Error' } | Select-Object -First 5)) { Write-Host "    $($e.event.message)" }
}
$notRun = @($r.tests | Where-Object { $_.state -notin @('Success', 'Fail') } | Where-Object { $AllowNotRun -notcontains $_.fullTestPath })
foreach ($t in $notRun) { Write-Host "NOT RUN $($t.fullTestPath) ($($t.state))" }

# Each of these is a failure: a green run must prove that tests ran and the editor finished cleanly.
$problems = @()
if (($r.succeeded + $r.succeededWithWarnings + $r.failed) -eq 0) { $problems += "no tests matched '$Filter'" }
if ($failed.Count -gt 0 -or $r.failed -gt 0) { $problems += "$([Math]::Max($failed.Count, $r.failed)) test(s) failed" }
if ($notRun.Count -gt 0) { $problems += "$($notRun.Count) test(s) did not run (pass -AllowNotRun for ones that legitimately cannot)" }
if ($code -ne 0) { $problems += "the editor exited $code" }
if ($problems) { Write-Error ("Automation: " + ($problems -join '; ') + '.') -ErrorAction Continue; exit 1 }
