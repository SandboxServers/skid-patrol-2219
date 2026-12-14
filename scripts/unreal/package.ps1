<#
.SYNOPSIS  Build, cook, stage and package for a platform with RunUAT BuildCookRun.
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/package.ps1 -Platform Linux -Config Shipping   # also the Steam Deck build
#>
param(
    [Parameter(Mandatory)][ValidateSet('Win64', 'Linux', 'Mac')][string]$Platform,
    [ValidateSet('Development', 'Shipping')][string]$Config = 'Development'
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'UnrealCommon.psm1') -Force

if ($IsWindows -and $Platform -eq 'Mac') { Write-Error "$Platform packages need a Mac with Xcode; they cannot be built on Windows." -ErrorAction Continue; exit 2 }
if ($Platform -eq 'Linux' -and -not $env:LINUX_MULTIARCH_ROOT) { Write-Error "Linux cross-compile needs Epic's clang toolchain for UE 5.9 (LINUX_MULTIARCH_ROOT). See scripts/setup/check-workstation.ps1." -ErrorAction Continue; exit 2 }

$uproject = Exit-IfNoProject 'packaging'
$engine = Find-Engine $uproject
$archive = Join-Path (Get-RepoRoot) "Saved\Packages\$Platform"

$code = Invoke-Native (Get-RunUAT $engine) @(
    'BuildCookRun', "-project=$($uproject.FullName)", "-platform=$Platform", "-clientconfig=$Config",
    '-build', '-cook', '-stage', '-pak', '-iostore', '-compressed', '-prereqs', '-archive', "-archivedirectory=$archive",
    '-nop4', '-utf8output', '-unattended', '-NoCodeSign'
)
if ($code -ne 0) { Write-Error "Packaging failed ($code)." -ErrorAction Continue; exit $code }
Write-Host "Packaged $Platform $Config -> $archive"
