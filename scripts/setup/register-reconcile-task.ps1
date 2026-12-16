<#
.SYNOPSIS
  Registers (or removes) a Windows Task Scheduler entry that starts the factory's reconcile sweep every 20 minutes.

.DESCRIPTION
  Layer 3 of the reconcile cadence (#135, docs/factory.md#reconcile). GitHub's `schedule` is best-effort and can
  skip runs, and a quiet repo gets no factory wake to start the watchdog. This task runs
  `gh workflow run factory-reconcile.yml` at :07, :27 and :47 of every hour (off the busy :00/:20/:40 minutes).

  It uses the `gh` login of the Windows user who runs this script. No token is written to the task, the script or
  the repo. Run it yourself, as the owner; no agent does. It needs `gh` to be logged in (gh auth login) with a
  credential that can dispatch workflows (actions: write on this repo).

  The task runs only while you are logged on (interactive logon, so gh can read your stored login). If the box is
  off, the sweeps stop; the watchdog in route still runs on every factory wake.

  Idempotent: running it again replaces the task. -Remove deletes it.

.EXAMPLE
  pwsh -NoProfile -File scripts/setup/register-reconcile-task.ps1
  pwsh -NoProfile -File scripts/setup/register-reconcile-task.ps1 -Remove
#>
[CmdletBinding()]
param(
    [string]$Repo = 'SandboxServers/skid-patrol-2219',
    [string]$TaskName = 'SkidPatrol Factory Reconcile',
    [switch]$Remove
)
$ErrorActionPreference = 'Stop'

$existing = Get-ScheduledTask -TaskName $TaskName -ErrorAction SilentlyContinue
if ($Remove) {
    if ($existing) {
        Unregister-ScheduledTask -TaskName $TaskName -Confirm:$false
        Write-Host "Removed scheduled task '$TaskName'."
    } else {
        Write-Host "No scheduled task '$TaskName' to remove."
    }
    return
}

$gh = Get-Command gh -ErrorAction SilentlyContinue
if (-not $gh) { throw 'gh CLI not found. Install it and run gh auth login as the user who will own this task.' }
& $gh.Source auth status *> $null
if ($LASTEXITCODE -ne 0) { throw 'gh is not logged in for this user. Run gh auth login first (the task uses that login; no token is stored here).' }

# Minute 7 of each hour, then every 20 minutes: :07, :27, :47. 60 is a multiple of 20, so the spacing holds across hours.
$now = Get-Date
$start = Get-Date -Hour $now.Hour -Minute 7 -Second 0
if ($start -le $now) { $start = $start.AddHours(1) }

$action = New-ScheduledTaskAction -Execute $gh.Source -Argument "workflow run factory-reconcile.yml --repo $Repo"
$trigger = New-ScheduledTaskTrigger -Once -At $start -RepetitionInterval (New-TimeSpan -Minutes 20) -RepetitionDuration (New-TimeSpan -Days 3650)
$user = "$env:USERDOMAIN\$env:USERNAME"
$principal = New-ScheduledTaskPrincipal -UserId $user -LogonType Interactive -RunLevel Limited
$settings = New-ScheduledTaskSettingsSet -StartWhenAvailable -MultipleInstances IgnoreNew -ExecutionTimeLimit (New-TimeSpan -Minutes 5) -AllowStartIfOnBatteries -DontStopIfGoingOnBatteries

Register-ScheduledTask -TaskName $TaskName -Action $action -Trigger $trigger -Principal $principal -Settings $settings `
    -Description "Starts the Skid Patrol factory reconcile sweep ($Repo) every 20 minutes at :07, :27, :47. Remove with -Remove." -Force | Out-Null

Write-Host "Registered '$TaskName' for ${user}: every 20 minutes from $($start.ToString('HH:mm')), running: gh workflow run factory-reconcile.yml --repo $Repo"
Write-Host "Check it with: Get-ScheduledTaskInfo -TaskName '$TaskName'"
