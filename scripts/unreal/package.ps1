<#
.SYNOPSIS  Build, cook, stage and package for a platform with RunUAT BuildCookRun.
           Fails before UAT when the editor or Live Coding is running, and after the cook when the cook log does not
           name the packaged default map or its courier route.
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/package.ps1 -Platform Linux -Config Shipping   # also the Steam Deck build
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/package.ps1 -Platform Win64 -Map /Game/Maps/L_E1M01
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/package.ps1 -Platform Win64 -CheckLog Saved/Packages/Win64.cook.log
.PARAMETER Map       Cook only this map (a /Game package path) plus its required packages. Default: the maps listed in
                     DefaultGame.ini MapsToCook, and the packaged default map is checked.
.PARAMETER CheckLog  Post-cook check only: fail unless this cook log names every required package, then exit.
#>
param(
    [Parameter(Mandatory)][ValidateSet('Win64', 'Linux', 'Mac')][string]$Platform,
    [ValidateSet('Development', 'Shipping')][string]$Config = 'Development',
    [string]$Map,
    [string]$CheckLog
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'UnrealCommon.psm1') -Force

if ($IsWindows -and $Platform -eq 'Mac') { Write-Error "$Platform packages need a Mac with Xcode; they cannot be built on Windows." -ErrorAction Continue; exit 2 }
if ($Platform -eq 'Linux' -and -not $env:LINUX_MULTIARCH_ROOT) { Write-Error "Linux cross-compile needs Epic's clang toolchain for UE 5.9 (LINUX_MULTIARCH_ROOT). See scripts/setup/check-workstation.ps1." -ErrorAction Continue; exit 2 }
if ($Map -and -not (Test-GamePackagePath $Map)) { Write-Error "-Map must be a /Game package path such as /Game/Maps/L_E1M01, not '$Map'." -ErrorAction Continue; exit 2 }

$uproject = Exit-IfNoProject 'packaging'
$root = Get-RepoRoot
$archive = Join-Path $root "Saved\Packages\$Platform"
$cookLog = Join-Path $root "Saved\Packages\$Platform.cook.log"

# The map the post-cook check requires: -Map, else the packaged default map from Config/Windows/WindowsEngine.ini.
function Get-CheckedMap {
    if ($Map) { return $Map }
    $default = Get-PackagedDefaultMap
    if (-not $default) { Write-Error 'Config/Windows/WindowsEngine.ini sets no GameDefaultMap, so there is no packaged map to check. Pass -Map.' -ErrorAction Continue; exit 2 }
    $default
}

if ($CheckLog) {
    if (-not (Test-Path -LiteralPath $CheckLog)) { Write-Error "Cook log $CheckLog does not exist." -ErrorAction Continue; exit 2 }
    $required = Get-RequiredCookedPackages (Get-CheckedMap)
    $missing = Get-MissingCookedPackages -LogPath $CheckLog -Packages $required
    if ($missing.Count -gt 0) { Write-Error "Cook log $CheckLog does not name: $($missing -join ', ')." -ErrorAction Continue; exit 1 }
    Write-Host "Cook log names every required package: $($required -join ', ')"
    exit 0
}

if ($Map) {
    $mapFile = Join-Path (Split-Path $uproject.FullName) ('Content' + ($Map.Substring(5) -replace '/', '\') + '.umap')
    if (-not (Test-Path -LiteralPath $mapFile)) { Write-Error "Map $Map is not built: $mapFile does not exist. Build it in the editor (Lore) first." -ErrorAction Continue; exit 2 }
}
# UBT cannot rebuild the project while the editor or Live Coding holds its binaries, and the failure comes late.
$open = @(Get-OpenEditorProcesses)
if ($open.Count -gt 0) {
    Write-Host "::error::Close the Unreal Editor and turn off Live Coding before packaging (open: $((@($open.ProcessName | Sort-Object -Unique)) -join ', '))."
    exit 2
}

$engine = Find-Engine $uproject
New-Item -ItemType Directory -Force (Split-Path $cookLog) | Out-Null
$uatArgs = @(
    'BuildCookRun', "-project=$($uproject.FullName)", "-platform=$Platform", "-clientconfig=$Config",
    '-build', '-cook', '-stage', '-pak', '-iostore', '-compressed', '-prereqs', '-archive', "-archivedirectory=$archive",
    '-nop4', '-utf8output', '-unattended', '-NoCodeSign'
)
if ($Map) { $uatArgs += "-map=$Map" }
$code = Invoke-Native (Get-RunUAT $engine) $uatArgs -LogPath $cookLog
if ($code -ne 0) { Write-Error "Packaging failed ($code)." -ErrorAction Continue; exit $code }

# Post-cook: the packaged exe must not ship without its map or the route the map reads.
$required = Get-RequiredCookedPackages (Get-CheckedMap)
$missing = Get-MissingCookedPackages -LogPath $cookLog -Packages $required
if ($missing.Count -gt 0) { Write-Error "Cook finished but $cookLog does not name: $($missing -join ', ')." -ErrorAction Continue; exit 1 }
Write-Host "Packaged $Platform $Config -> $archive"
