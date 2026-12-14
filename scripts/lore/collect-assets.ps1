<#
.SYNOPSIS  Copies the binary assets an agent saved (newer than -Since) into -Out, keeping Content/ paths.
.DESCRIPTION
  Binaries live in Lore, not git, so a factory agent cannot deliver them as commits. This gathers
  every .uasset/.umap under Content/ written after the agent started, for a human to review and
  submit to Lore from the editor. Writes a manifest.txt of repo-relative paths.
.EXAMPLE   pwsh -NoProfile -File scripts/lore/collect-assets.ps1 -Since $start -Out out/assets
#>
param(
    [Parameter(Mandatory)][datetime]$Since,
    [Parameter(Mandatory)][string]$Out
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$content = Join-Path $root 'Content'
if (-not (Test-Path $content)) { Write-Host 'No Content folder.'; exit 0 }

$changed = Get-ChildItem $content -Recurse -File -Include *.uasset, *.umap |
    Where-Object { $_.LastWriteTimeUtc -gt $Since.ToUniversalTime() }
if (-not $changed) { Write-Host 'No binary assets changed.'; exit 0 }

New-Item -ItemType Directory -Force $Out | Out-Null
$manifest = foreach ($f in $changed) {
    $rel = [IO.Path]::GetRelativePath($root, $f.FullName).Replace('\', '/')
    $dest = Join-Path $Out $rel
    New-Item -ItemType Directory -Force (Split-Path $dest) | Out-Null
    Copy-Item $f.FullName $dest
    $rel
}
$manifest | Set-Content (Join-Path $Out 'manifest.txt')
Write-Host "Collected $($manifest.Count) asset(s) for Lore:"; $manifest | ForEach-Object { Write-Host "  $_" }
