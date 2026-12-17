# Runs scripts/setup/preflight.ps1 under a hard time limit (#93) and writes its output to -OutFile.
#
# The preflight itself is read-only and budgeted at 30 s. This wrapper is the backstop: when the preflight has not
# exited after -HangSeconds (60 s), it stops that one child process tree and reports a `workspace` failure, which the
# infra classifier reads as workspace_corrupt. Only this wrapper stops anything; the preflight never does.
#
# Output contract is the preflight's (CHECK lines, one JSON summary line, REASON on failure), echoed to the console and
# written to -OutFile for `factory/cli.mjs infra --text <OutFile>`. Exit code is the preflight's (0 healthy, 2 failed).
#
# -Stage tooling (default) runs before the Lore sync; -Stage validate runs after it and checks the Lore assets listed in
# -Manifest (#198). A hang in the validate stage is reported as a `lore` failure, not a workspace one.

[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$OutFile,
    [string]$WorkRoot = $env:SKID_WORK_ROOT,
    [int]$DiskFloorGb = 40,
    [switch]$EditorJob,
    [switch]$AgentJob,
    [string]$ExpectedSha = '',
    [string]$DefaultBranch = '',
    [string]$HeadRef = '',
    [int]$HangSeconds = 60,
    [ValidateSet('tooling', 'validate')][string]$Stage = 'tooling',
    [string]$Manifest = ''
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$script = Join-Path $PSScriptRoot 'preflight.ps1'
$childArgs = [System.Collections.Generic.List[string]]::new()
$childArgs.AddRange([string[]]@('-NoProfile', '-File', $script))
if ($WorkRoot) { $childArgs.AddRange([string[]]@('-WorkRoot', $WorkRoot)) }
$childArgs.AddRange([string[]]@('-DiskFloorGb', "$DiskFloorGb", '-ExpectedSha', $ExpectedSha, '-DefaultBranch', $DefaultBranch, '-HeadRef', $HeadRef))
if ($EditorJob) { $childArgs.Add('-EditorJob') }
if ($AgentJob) { $childArgs.Add('-AgentJob') }
$childArgs.AddRange([string[]]@('-Stage', $Stage))
if ($Manifest) { $childArgs.AddRange([string[]]@('-Manifest', $Manifest)) }
$hungCheck = if ($Stage -eq 'validate') { 'lore' } else { 'workspace' }

$psi = [System.Diagnostics.ProcessStartInfo]::new()
$psi.FileName = [System.Environment]::ProcessPath
foreach ($a in $childArgs) { $psi.ArgumentList.Add($a) }
$psi.RedirectStandardOutput = $true
$psi.RedirectStandardError = $true
$psi.UseShellExecute = $false

$proc = [System.Diagnostics.Process]::new()
$proc.StartInfo = $psi
[void]$proc.Start()
$stdoutTask = $proc.StandardOutput.ReadToEndAsync()
$stderrTask = $proc.StandardError.ReadToEndAsync()

if (-not $proc.WaitForExit($HangSeconds * 1000)) {
    try { $proc.Kill($true) } catch { }
    $stamp = (Get-Date).ToUniversalTime().ToString('o')
    $summary = [ordered]@{ ok = $false; checks = 1; failed = @($hungCheck); warned = @(); host = $env:COMPUTERNAME; checked_at = $stamp }
    $text = @(
        "CHECK $hungCheck fail the preflight hung past $HangSeconds s and was stopped"
        ($summary | ConvertTo-Json -Compress)
        "REASON: $hungCheck failed: the preflight hung past $HangSeconds s and was stopped"
    ) -join [Environment]::NewLine
    Set-Content -LiteralPath $OutFile -Value $text -Encoding utf8
    Write-Output $text
    exit 2
}
$proc.WaitForExit()
$text = $stdoutTask.Result
Set-Content -LiteralPath $OutFile -Value $text -Encoding utf8
Write-Output $text
$err = $stderrTask.Result
if ($err) { [Console]::Error.Write($err) }
exit $proc.ExitCode
