# Repair of a corrupt checkout before an infrastructure retry (#93). Two modes:
#
#   clean (default)  reset the checkout to HEAD and remove untracked files, ignored files included (git clean -ffdx),
#                    then the workflow re-runs the preflight. Binaries Lore manages (*.uasset, *.umap) are excluded.
#   -Delete          remove the checkout itself. The workflow runs this only when the re-check still reports a corrupt
#                    workspace or git check. Only a checkout under the runner's _work directory is deleted.
#
# Runs only when the preflight text (preflight.ps1 / run-preflight.ps1) reported a failed `workspace` or `git` check.
# It never touches the Lore workspace (SKID_LORE_WORKSPACE, or any directory holding a .lore marker), never a
# filesystem root, and never a directory outside a runner's _work tree when deleting. Each guard refuses rather than
# guesses; every step is logged.
#
#   pwsh scripts/setup/clean-workspace.ps1 -WorkRoot <repo> -PreflightText <preflight.txt> [-Delete]
#
# Exit 0: nothing to do, or the repair ran. Exit 1: refused by a guard, or the repair failed (the reason is printed).

[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$WorkRoot,
    [Parameter(Mandatory)][string]$PreflightText,
    [switch]$Delete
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

# Guards, shared by both modes. Each one refuses rather than guesses.
$root = [IO.Path]::GetFullPath($WorkRoot)
if ([IO.Path]::GetPathRoot($root) -eq $root) { Write-Step "refused: the work root is a drive or filesystem root ($root)"; exit 1 }
if (Test-Path -LiteralPath (Join-Path $root '.lore')) {
    Write-Step 'refused: the work root holds a .lore marker, so it is a Lore workspace; Lore-managed files are never cleaned or deleted'
    exit 1
}
$lore = $env:SKID_LORE_WORKSPACE
if ($lore -and (Test-Overlap $root ([IO.Path]::GetFullPath($lore)))) {
    Write-Step 'refused: the work root overlaps SKID_LORE_WORKSPACE; Lore-managed files are never cleaned or deleted'
    exit 1
}

if ($Delete) {
    # Deleting is only for a runner's own checkout: a directory inside a _work tree.
    $segments = $root -split '[\\/]'
    if (-not ($segments -contains '_work')) {
        Write-Step "refused: the checkout is not under a runner _work directory, so it is not deleted ($root)"
        exit 1
    }
    Write-Step "deleting the checkout at $root (it stayed corrupt after the clean and re-check)"
    Remove-Item -LiteralPath $root -Recurse -Force
    Write-Step 'deleted; the job stops here and the next attempt checks out again'
    exit 0
}

if (-not (Test-Path -LiteralPath (Join-Path $root '.git') -PathType Container)) {
    Write-Step 'refused: the work root has no .git directory, so it is not a checkout this script may clean'
    exit 1
}

Write-Step "repairing the checkout at $root"

# A stale index lock blocks every git command; remove only that file.
$lock = Join-Path $root '.git/index.lock'
if (Test-Path -LiteralPath $lock) {
    Remove-Item -LiteralPath $lock -Force
    Write-Step 'removed .git/index.lock'
}

# Tracked files back to HEAD, then untracked and ignored files out. The binaries Lore manages are excluded from the
# clean, so a clean never removes an asset a Lore revision would have to fetch again.
& git -C $root reset --hard --quiet
if ($LASTEXITCODE -ne 0) { Write-Step "git reset --hard failed (exit $LASTEXITCODE); the workflow re-checks, then deletes the checkout if it is still corrupt"; exit 1 }
& git -C $root clean -ffdx -e '*.uasset' -e '*.umap' --quiet
if ($LASTEXITCODE -ne 0) { Write-Step "git clean failed (exit $LASTEXITCODE); the workflow re-checks, then deletes the checkout if it is still corrupt"; exit 1 }

Write-Step 'done; the preflight runs again on this checkout'
exit 0
