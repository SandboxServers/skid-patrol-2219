#requires -Version 7
<#
.SYNOPSIS
  Idempotent workstation setup for Skid Patrol 2219. Installs missing command-line tools with winget,
  puts LLVM on the user PATH, wires git-lfs, and prints the steps that need a GUI (Unreal 5.9, Visual Studio).
.PARAMETER SkipInstall  Only configure; do not run winget.
#>
[CmdletBinding()] param([switch]$SkipInstall)
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..\..')

function Has([string]$Name) { [bool](Get-Command $Name -ErrorAction SilentlyContinue) }
function Install([string]$Id, [string]$Cmd) {
    if (Has $Cmd) { Write-Host "  $Cmd present"; return }
    if ($SkipInstall) { Write-Host "  $Cmd missing (skipped install of $Id)" -ForegroundColor Yellow; return }
    Write-Host "  installing $Id" -ForegroundColor Cyan
    winget install --id $Id --exact --silent --accept-source-agreements --accept-package-agreements | Out-Host
}
function Add-UserPath([string]$Dir) {
    if (-not (Test-Path $Dir)) { return }
    $user = [Environment]::GetEnvironmentVariable('Path', 'User')
    if (($user -split ';') -notcontains $Dir) {
        [Environment]::SetEnvironmentVariable('Path', ($user.TrimEnd(';') + ";$Dir"), 'User')
        Write-Host "  added $Dir to your user PATH (new terminals pick it up)" -ForegroundColor Cyan
    }
    if (($env:Path -split ';') -notcontains $Dir) { $env:Path += ";$Dir" }
}

Write-Host 'Command-line tools'
Install 'OpenJS.NodeJS.LTS' 'node'
Install 'Git.Git' 'git'
Install 'GitHub.GitLFS' 'git-lfs'
Install 'GitHub.cli' 'gh'
Install 'LLVM.LLVM' 'clang-format'
Install 'rhysd.actionlint' 'actionlint'
Install 'koalaman.shellcheck' 'shellcheck'
if (-not (Has claude) -and -not $SkipInstall) { Write-Host '  installing Claude Code' -ForegroundColor Cyan; npm install -g @anthropic-ai/claude-code | Out-Host }

Write-Host 'PATH'
Add-UserPath 'C:\Program Files\LLVM\bin'
# winget portable packages do not always create a Links shim; add their folders directly.
$pkgs = Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Packages'
foreach ($exe in 'actionlint.exe', 'shellcheck.exe') {
    if (Has ($exe -replace '\.exe$')) { continue }
    $hit = if (Test-Path $pkgs) { Get-ChildItem $pkgs -Recurse -Filter $exe -ErrorAction SilentlyContinue | Select-Object -First 1 }
    if ($hit) { Add-UserPath $hit.DirectoryName }
}

Write-Host 'git'
git -C $root lfs install --local | Out-Host

Write-Host @"

Manual steps (need a GUI or an account):
  1. Unreal Engine 5.9: Epic Games Launcher > Unreal Engine > Library > + > 5.9 > Install,
     location F:\Unreal (gives F:\Unreal\UE_5.9). Under Options tick Linux for Linux/Steam Deck builds.
  2. Visual Studio 2022+ with 'Game development with C++' (Unreal's required MSVC and Windows SDK).
  3. Linux cross-compile toolchain for 5.9 (Epic's Linux page); it sets LINUX_MULTIARCH_ROOT.
  4. gh auth login   ·   claude (log in once; for CI run 'claude setup-token' and store it as the
     CLAUDE_CODE_OAUTH_TOKEN repository secret).
  5. After 5.9 is installed: enable Unreal MCP in the editor and register it at user scope (docs/factory.md#workstation).

Then run: npm run check
"@
