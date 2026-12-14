<#
.SYNOPSIS  Compile Skid Patrol 2219.
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/build.ps1
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/build.ps1 -Module SkidPatrolSkid -Fast
#>
param(
    [string]$Module,
    [switch]$Fast,
    [ValidateSet('Win64', 'Linux', 'Mac')][string]$Platform = 'Win64',
    [ValidateSet('Debug', 'DebugGame', 'Development', 'Test', 'Shipping')][string]$Config = 'Development',
    [string]$Target
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'UnrealCommon.psm1') -Force

$uproject = Exit-IfNoProject 'build'
$engine = Find-Engine $uproject
if (-not $Target) { $Target = if ($Platform -eq 'Win64') { "$($uproject.BaseName)Editor" } else { $uproject.BaseName } }

$ubtArgs = @($Target, $Platform, $Config, "-Project=$($uproject.FullName)", '-WaitMutex', '-NoHotReloadFromIDE', '-FromMsBuild')
if ($Fast -and $Module) { $ubtArgs += "-Module=$Module" }

$code = Invoke-Native (Get-BuildBat $engine) $ubtArgs
if ($code -ne 0) { Write-Error "Build failed ($code)." -ErrorAction Continue; exit $code }
Write-Host "Build OK: $Target $Platform $Config$(if ($Fast -and $Module) { " (module $Module)" })"
