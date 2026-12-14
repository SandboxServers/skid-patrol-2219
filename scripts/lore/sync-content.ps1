<#
.SYNOPSIS  Brings Lore's binary content into a git checkout so CI and release builds have it.
.DESCRIPTION
  Git holds code and text; Lore holds Content/ binaries. The build box keeps a Lore workspace
  (synced from the editor or Lore client) and names it in SKID_LORE_WORKSPACE. This mirrors that
  workspace's .uasset/.umap files into this checkout's Content/. Without SKID_LORE_WORKSPACE it
  prints a notice and exits 0, which is fine while the project has no binary assets.
.EXAMPLE   pwsh -NoProfile -File scripts/lore/sync-content.ps1
#>
param([string]$Workspace = $env:SKID_LORE_WORKSPACE, [switch]$Require)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path

if (-not $Workspace) {
    $msg = 'SKID_LORE_WORKSPACE is not set; building without Lore content.'
    if ($Require) { Write-Error $msg -ErrorAction Continue; exit 1 }
    Write-Host "::notice::$msg"; exit 0
}
if (-not (Test-Path (Join-Path $Workspace '.lore'))) { Write-Error "$Workspace is not a Lore workspace (no .lore folder)." -ErrorAction Continue; exit 1 }
if ((Resolve-Path $Workspace).Path -eq $root) { Write-Host 'Checkout is the Lore workspace; nothing to sync.'; exit 0 }

$src = Join-Path $Workspace 'Content'
if (-not (Test-Path $src)) { Write-Host 'Lore workspace has no Content folder yet.'; exit 0 }
# /E all subfolders; /XO keep newer files already here (an agent's work); exit codes < 8 are success.
robocopy $src (Join-Path $root 'Content') *.uasset *.umap /E /XO /NFL /NDL /NJH /NP | Out-Host
if ($LASTEXITCODE -ge 8) { Write-Error "robocopy failed ($LASTEXITCODE)." -ErrorAction Continue; exit 1 }
Write-Host "Synced Lore content from $Workspace."
exit 0
