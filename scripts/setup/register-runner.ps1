<#
.SYNOPSIS
  Registers this workstation as the factory's self-hosted runner ([self-hosted, windows, unreal]).

.DESCRIPTION
  Downloads the latest actions/runner for win-x64, checks its SHA-256 against the digest GitHub
  publishes for the release asset, registers it with labels "windows,unreal" (self-hosted is
  implicit), and starts it.

  Without -AsService (needs an elevated shell) the runner starts now and at each logon from a
  shortcut in your Startup folder, running as you, so it sees UE_ROOT and your toolchains.

  Also requires approval for workflow runs from every outside contributor, because the repo is
  public. The workflows already keep fork code off this machine; this is a second lock.

.EXAMPLE
  pwsh -NoProfile -File scripts/setup/register-runner.ps1
  pwsh -NoProfile -File scripts/setup/register-runner.ps1 -AsService   # elevated shell
#>
[CmdletBinding()]
param(
    [string]$Repo = 'SandboxServers/skid-patrol-2219',
    [string]$Dir = 'C:\actions-runner\skid-patrol',
    [string]$Name = "$env:COMPUTERNAME-unreal",
    # editor: the one runner that drives the editor and measures perf (label unreal). build: compile and test
    # only (label unreal-build); register as many as the machine can take, each with its own -Dir and -Name.
    [ValidateSet('editor', 'build')][string]$Role = 'editor',
    # Editor runners are numbered. Slot N serves Unreal MCP on port 8000+N (yours keeps 8000), and only slot 1
    # carries the perf label, so frame-time captures never land on a second editor's runner.
    [ValidateRange(1, 9)][int]$Slot = 1,
    [switch]$AsService,
    [switch]$Replace
)
$ErrorActionPreference = 'Stop'

if (-not (Get-Command gh -ErrorAction SilentlyContinue)) { throw 'gh CLI not found. Install it and run gh auth login.' }

if ($AsService) {
    $admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
    if (-not $admin) { throw '-AsService needs an elevated (Run as administrator) PowerShell.' }
}

if ((Test-Path (Join-Path $Dir '.runner')) -and -not $Replace) {
    Write-Host "A runner is already configured in $Dir. Pass -Replace to re-register." -ForegroundColor Yellow
} else {
    New-Item -ItemType Directory -Force $Dir | Out-Null

    Write-Host 'Finding the latest actions/runner release...'
    $release = gh api repos/actions/runner/releases/latest | ConvertFrom-Json
    $asset = $release.assets | Where-Object { $_.name -match '^actions-runner-win-x64-[\d.]+\.zip$' } | Select-Object -First 1
    if (-not $asset) { throw 'No win-x64 asset in the latest actions/runner release.' }
    if (-not $asset.digest -or $asset.digest -notmatch '^sha256:([0-9a-f]{64})$') { throw "Release asset $($asset.name) has no sha256 digest; refusing to install unverified." }
    $expected = $Matches[1]

    $zip = Join-Path $env:TEMP $asset.name
    Write-Host "Downloading $($asset.name)..."
    Invoke-WebRequest -Uri $asset.browser_download_url -OutFile $zip
    $actual = (Get-FileHash -Algorithm SHA256 $zip).Hash.ToLowerInvariant()
    if ($actual -ne $expected) { Remove-Item $zip; throw "SHA-256 mismatch for $($asset.name): expected $expected, got $actual." }
    Write-Host "SHA-256 verified ($expected)." -ForegroundColor Green

    Expand-Archive -Path $zip -DestinationPath $Dir -Force
    Remove-Item $zip

    $token = gh api -X POST "repos/$Repo/actions/runners/registration-token" -q .token
    if (-not $token) { throw 'Could not get a registration token (are you a repo admin?).' }

    $labels = if ($Role -eq 'build') { 'windows,unreal-build' } else { 'windows,unreal-editor,unreal-build' + $(if ($Slot -eq 1) { ',unreal' } else { '' }) }
    $envLines = @()
    # The slot is recorded for the scorecard's runner health (#93). A build runner has no slot: -Slot means nothing there.
    if ($Role -eq 'editor') { $envLines += "SKID_MCP_PORT=$(8000 + $Slot)"; $envLines += "SKID_RUNNER_SLOT=$Slot" }
    # A runner reads only its own .env, not the shell it was started from, so CI jobs would otherwise miss the Lore workspace.
    $lore = [Environment]::GetEnvironmentVariable('SKID_LORE_WORKSPACE', 'User')
    if ($lore) { $envLines += "SKID_LORE_WORKSPACE=$lore" }
    if ($envLines) { Set-Content -Path (Join-Path $Dir '.env') -Value $envLines -Encoding ascii }
    $configArgs = @('--unattended', '--url', "https://github.com/$Repo", '--token', $token,
        '--name', $Name, '--labels', $labels, '--work', '_work')
    if ($Replace) { $configArgs += '--replace' }
    if ($AsService) { $configArgs += '--runasservice' }
    Push-Location $Dir
    try { & .\config.cmd @configArgs; if ($LASTEXITCODE) { throw "config.cmd failed ($LASTEXITCODE)." } }
    finally { Pop-Location }
}

if (-not $AsService) {
    $startup = [Environment]::GetFolderPath('Startup')
    $lnk = Join-Path $startup "skid-patrol-runner-$(Split-Path $Dir -Leaf).lnk"   # one per runner folder
    $shell = New-Object -ComObject WScript.Shell
    $sc = $shell.CreateShortcut($lnk)
    $sc.TargetPath = Join-Path $Dir 'run.cmd'
    $sc.WorkingDirectory = $Dir
    $sc.WindowStyle = 7 # minimized
    $sc.Description = 'Skid Patrol factory runner'
    $sc.Save()
    Write-Host "Autostart: $lnk"

    $running = Get-CimInstance Win32_Process -Filter "Name = 'Runner.Listener.exe'" -ErrorAction SilentlyContinue |
        Where-Object { $_.ExecutablePath -like "$Dir*" }
    if (-not $running) {
        Start-Process -FilePath (Join-Path $Dir 'run.cmd') -WorkingDirectory $Dir -WindowStyle Minimized
        Write-Host 'Runner started (minimized window).' -ForegroundColor Green
    } else {
        Write-Host 'Runner already running.'
    }
}

Write-Host 'Requiring approval for workflow runs from all outside contributors...'
'{"approval_policy":"all_external_contributors"}' | gh api -X PUT "repos/$Repo/actions/permissions/fork-pr-contributor-approval" --input - | Out-Null

gh api "repos/$Repo/actions/runners" -q '.runners[] | "\(.name)  \(.status)  [\(.labels | map(.name) | join(", "))]"'
