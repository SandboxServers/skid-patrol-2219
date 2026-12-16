# Best-effort repair of a corrupt checkout before an infrastructure retry (#93).
#
# Runs only when the preflight (preflight.ps1) reported a failed `workspace` or `git` check. It never runs
# `git clean -x`: that would delete ignored files, and the Lore-managed binaries are ignored. Nothing outside
# the work root is touched. Every step is logged; the workflow treats any failure here as non-fatal, because
# the preflight still decides the outcome.
#
#   pwsh scripts/setup/clean-workspace.ps1 -WorkRoot <repo> -PreflightText <preflight.txt>
#
# Exit 0: nothing to do, or the repair ran. Exit 1: refused by a guard (the reason is printed).

[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$WorkRoot,
    [Parameter(Mandatory)][string]$PreflightText
)

$ErrorActionPreference = 'Stop'

function Write-Step([string]$Message) { Write-Host "clean-workspace: $Message" }

function Test-CorruptCheckout {
    if (-not (Test-Path -LiteralPath $PreflightText)) { return $false }
    $lines = Get-Content -LiteralPath $PreflightText
    foreach ($line in $lines) {
        if ($line -match '^CHECK\s+(workspace|git)\s+fail\b') { return $true }
    }
    return $false
}

function Test-Overlap([string]$A, [string]$B) {
    $a = $A.TrimEnd('\', '/') + [IO.Path]::DirectorySeparatorChar
    $b = $B.TrimEnd('\', '/') + [IO.Path]::DirectorySeparatorChar
    return $a.StartsWith($b, [StringComparison]::OrdinalIgnoreCase) -or $b.StartsWith($a, [StringComparison]::OrdinalIgnoreCase)
}

if (-not (Test-CorruptCheckout)) {
    Write-Step 'the preflight reports no corrupt workspace or git check; nothing to clean'
    exit 0
}

# Guards. Each one refuses rather than guesses.
$root = [IO.Path]::GetFullPath($WorkRoot)
if ([IO.Path]::GetPathRoot($root) -eq $root) { Write-Step "refused: the work root is a drive or filesystem root ($root)"; exit 1 }
if (-not (Test-Path -LiteralPath (Join-Path $root '.git') -PathType Container)) {
    Write-Step 'refused: the work root has no .git directory, so it is not a checkout this script may clean'
    exit 1
}
$lore = $env:SKID_LORE_WORKSPACE
if ($lore) {
    $loreFull = [IO.Path]::GetFullPath($lore)
    if (Test-Overlap $root $loreFull) {
        Write-Step 'refused: the work root overlaps SKID_LORE_WORKSPACE; Lore-managed files are never cleaned'
        exit 1
    }
}

Write-Step "repairing the checkout at $root"

# A stale index lock blocks every git command; remove only that file.
$lock = Join-Path $root '.git/index.lock'
if (Test-Path -LiteralPath $lock) {
    Remove-Item -LiteralPath $lock -Force
    Write-Step 'removed .git/index.lock'
}

# Tracked files back to HEAD, then untracked and not-ignored files out. No -x: ignored files stay.
& git -C $root reset --hard --quiet
if ($LASTEXITCODE -ne 0) { Write-Step "git reset --hard failed (exit $LASTEXITCODE); the preflight decides the outcome"; exit 1 }
& git -C $root clean -ffd --quiet
if ($LASTEXITCODE -ne 0) { Write-Step "git clean failed (exit $LASTEXITCODE)"; exit 1 }

Write-Step 'done; the preflight runs again on this checkout'
exit 0
