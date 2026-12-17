<#
.SYNOPSIS  Brings Lore's binary content into a git checkout, at the revision lore-manifest.json names.
.DESCRIPTION
  Git holds code and text; Lore holds Content/ binaries. The build box keeps a Lore workspace and names it in
  SKID_LORE_WORKSPACE. Each run does three steps, in this order, under one machine-wide mutex (every runner on the
  box shares the workspace):
    1. Sync: `lore sync <lore_revision> --repository <workspace> --reset` brings the workspace to the top-level
       lore_revision in lore-manifest.json. --reset makes local changes match the revision; the discarded files are
       logged. A workspace already at that revision with no local changes is left alone.
    2. Copy: the workspace's .uasset/.umap files are copied into the checkout's Content/, overwriting what is there.
    3. Verify: the SHA-256 of every manifest asset in the checkout is compared with the manifest. Every bad asset is listed.
  Without SKID_LORE_WORKSPACE it prints a notice and exits 0, unless -Require is set, which makes it exit 1. A manifest
  that is missing or has no lore_revision is handled the same way: nothing is copied without a revision to check it against.
  -Require is set for the runtime CI job, the release build and the Windows-lane agents that build or run the game:
  cpp-implementer, build-doctor, review-fixer, content-builder, verify, perf-sentinel and test-engineer (the list is
  LORE_STRICT_AGENTS in factory/lib/routes.mjs; release-captain and the hosted-lane agents are not strict).
  The git checkout is never synced. If it is the workspace, the script only verifies it.
.PARAMETER Require             Exit 1 where otherwise it would skip: no SKID_LORE_WORKSPACE, no manifest, no Content folder.
.PARAMETER Workspace           The Lore workspace. Defaults to SKID_LORE_WORKSPACE.
.PARAMETER Manifest            A manifest file to use in place of the checkout's lore-manifest.json (#188: an issue wake checks out main, but the work branch's manifest names the revision its assets are at).
.PARAMETER Checkout            The git checkout to fill. Defaults to this repository. Tests point it at a temporary folder.
.PARAMETER LockTimeoutSeconds  How long to wait for another job's sync or copy on this box (default 600).
.EXAMPLE   pwsh -NoProfile -File scripts/lore/sync-content.ps1 -Require
#>
param(
    [string]$Workspace = $env:SKID_LORE_WORKSPACE,
    [switch]$Require,
    [string]$Checkout,
    [string]$Manifest,
    [int]$LockTimeoutSeconds = 600
)
$ErrorActionPreference = 'Stop'
$root = if ($Checkout) { (Resolve-Path -LiteralPath $Checkout).Path } else { (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path }
$mutexName = 'Global\SkidPatrol.LoreWorkspace'

# One ::error:: line (GitHub Actions annotation), then exit 1. Kept on one line so the message reads whole in the log.
function Fail([string]$message) { Write-Host "::error::$message"; exit 1 }

# The first 64-hex revision named in lore output, or 'unknown' when the output names none.
function Get-RevisionFrom([string[]]$lines) {
    foreach ($line in $lines) { if ($line -match '\b([0-9a-f]{64})\b') { return $matches[1] } }
    return 'unknown'
}

# One entry per local change in `lore status` output: each non-empty line that names no revision.
# The status format is not in this repository; see docs/factory.md#lore-binary-assets.
function Get-LocalChanges([string[]]$lines) {
    @($lines | Where-Object { $_.Trim() -and $_ -notmatch '\b[0-9a-f]{64}\b' } | ForEach-Object { $_.Trim() })
}

# Takes the machine-wide mutex. An abandoned mutex (its owner died) is taken over. Timing out is a failure.
function Enter-WorkspaceLock {
    $mutex = [System.Threading.Mutex]::new($false, $mutexName)
    try { $got = $mutex.WaitOne([TimeSpan]::FromSeconds($LockTimeoutSeconds)) }
    catch [System.Threading.AbandonedMutexException] { $got = $true }
    if (-not $got) {
        $mutex.Dispose()
        Fail "Timed out after $LockTimeoutSeconds s waiting for another job on this box to finish with the Lore workspace ($mutexName)."
    }
    return $mutex
}

if (-not $Workspace) {
    if ($Require) { Fail 'SKID_LORE_WORKSPACE is not set; this job cannot build the Lore content.' }
    Write-Host '::notice::SKID_LORE_WORKSPACE is not set; building without Lore content.'
    exit 0
}
if (-not (Test-Path -LiteralPath (Join-Path $Workspace '.lore') -PathType Container)) { Fail "$Workspace is not a Lore workspace (no .lore folder)." }

# The manifest: its top-level lore_revision is the revision the workspace must be at.
$loreManifest = $null
$manifestProblem = $null
$manifestPath = if ($Manifest) { $Manifest } else { Join-Path $root 'lore-manifest.json' }
if (-not (Test-Path -LiteralPath $manifestPath -PathType Leaf)) { $manifestProblem = 'lore-manifest.json is missing' }
else {
    try { $loreManifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json }
    catch { $manifestProblem = "lore-manifest.json is not valid JSON: $($_.Exception.Message)" }
    if (-not $manifestProblem -and -not $loreManifest.lore_revision) { $manifestProblem = 'lore-manifest.json has no top-level lore_revision' }
}
if ($manifestProblem) {
    if ($Require) { Fail "$manifestProblem; the Lore content cannot be checked." }
    Write-Host "::notice::$manifestProblem; skipping Lore sync, copy and verify."
    exit 0
}
$target = [string]$loreManifest.lore_revision
$assetCount = @($loreManifest.assets).Count

$isCheckout = (Resolve-Path -LiteralPath $Workspace).Path -eq $root
$lock = $null
if ($isCheckout) {
    Write-Host 'Checkout is the Lore workspace; skipping sync and copy, verifying only.'
} else {
    # A runner started outside a login shell may not have the user bin folder on PATH; the CLI is installed there (docs/factory.md).
    if (-not (Get-Command lore -ErrorAction SilentlyContinue)) {
        # USERPROFILE is unset on Linux and macOS; fall back to HOME, and skip the lookup if neither is set so a missing CLI still reaches Fail.
        $homeDir = if ($env:USERPROFILE) { $env:USERPROFILE } elseif ($HOME) { $HOME } else { $null }
        if ($homeDir) {
            $userBin = Join-Path $homeDir 'bin'
            if ((Test-Path -LiteralPath (Join-Path $userBin 'lore.exe')) -or (Test-Path -LiteralPath (Join-Path $userBin 'lore'))) { $env:PATH = $userBin + [IO.Path]::PathSeparator + $env:PATH }
        }
    }
    if (-not (Get-Command lore -ErrorAction SilentlyContinue)) { Fail "the lore CLI is not on PATH on this runner; cannot sync $Workspace to revision $target." }
    $lock = Enter-WorkspaceLock
}

$workspaceRevision = $target
try {
    if (-not $isCheckout) {
        $status = @(& lore status --repository $Workspace 2>&1 | ForEach-Object { "$_" })
        if ($LASTEXITCODE -ne 0) { Fail "lore sync failed: wanted $target found unknown. lore status failed for $Workspace (exit $LASTEXITCODE): $($status -join ' ')" }
        $before = Get-RevisionFrom $status
        $changes = Get-LocalChanges $status
        if ($before -eq $target -and $changes.Count -eq 0) {
            Write-Host "Lore workspace is already at revision $target; no sync needed."
        } else {
            foreach ($change in $changes) { Write-Host "Discarding local change in the Lore workspace (--reset): $change" }
            $out = @(& lore sync $target --repository $Workspace --reset 2>&1 | ForEach-Object { "$_" })
            $code = $LASTEXITCODE
            $out | Out-Host
            if ($code -ne 0) {
                Fail "lore sync failed: wanted $target found $before. lore sync to revision $target failed (exit $code): the workspace $Workspace was at revision $before. The revision may be unreachable or unpushed, the Lore server may be down, or the sync reported conflicts. See the CLI output above."
            }
            Write-Host "Lore workspace: from $before to $target."
        }
        $workspaceRevision = $target

        $src = Join-Path $Workspace 'Content'
        if (Test-Path -LiteralPath $src -PathType Container) {
            # /E copies every subfolder; /IS and /IT overwrite a same-size or tweaked file, so a stale copy is replaced,
            # not kept. Robocopy exit codes below 8 mean success (1 = files copied).
            robocopy $src (Join-Path $root 'Content') *.uasset *.umap /E /IS /IT /NFL /NDL /NJH /NP | Out-Host
            if ($LASTEXITCODE -ge 8) { Fail "robocopy failed ($LASTEXITCODE) copying $src into the checkout." }
            Write-Host "Copied Lore content from $Workspace."
        }
    }

    $checkoutContent = Join-Path $root 'Content'
    if (-not (Test-Path -LiteralPath $checkoutContent -PathType Container)) {
        $msg = "the checkout has no Content folder, but lore-manifest.json lists $assetCount asset(s) at revision $target (workspace $Workspace, revision $workspaceRevision)."
        if ($Require) { Fail $msg }
        Write-Host "::notice::$msg Skipping the Lore content check."
        exit 0
    }

    # Every manifest asset must exist in the checkout with the manifest's SHA-256. Collect all problems before failing.
    $problems = @()
    foreach ($asset in $loreManifest.assets) {
        $file = Join-Path $root ($asset.path -replace '/', [IO.Path]::DirectorySeparatorChar)
        $expected = ([string]$asset.sha256).ToLowerInvariant()
        if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { $problems += "  $($asset.path): expected $expected, actual missing"; continue }
        $actual = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant()
        if ($actual -ne $expected) { $problems += "  $($asset.path): expected $expected, actual $actual" }
    }
    if ($problems.Count -gt 0) {
        Write-Host "Lore content check failed: $($problems.Count) of $assetCount asset(s) do not match lore-manifest.json."
        $problems | ForEach-Object { Write-Host $_ }
        Fail "Target revision $target; workspace revision $workspaceRevision. The copy overwrites every .uasset/.umap, so a mismatch means the workspace does not hold the manifest's content. Run lore status on $Workspace, or update lore-manifest.json if the content changed."
    }
    Write-Host "Verified $assetCount assets at revision $target"
}
finally {
    if ($lock) { try { $lock.ReleaseMutex() } catch { } ; $lock.Dispose() }
}
exit 0
