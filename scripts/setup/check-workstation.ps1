#requires -Version 7
<#
.SYNOPSIS
  Report whether this workstation can build, test and run the factory for Skid Patrol 2219.
  Read-only. Exit 0 when every required check passes; 1 otherwise. Warnings never fail.
  Fix what it reports with setup-workstation.ps1 (and the manual steps it prints).
#>
[CmdletBinding()] param()
$ErrorActionPreference = 'Continue'
$root = Resolve-Path (Join-Path $PSScriptRoot '..\..')
Import-Module (Join-Path $root 'scripts\unreal\UnrealCommon.psm1') -Force
$fail = 0

function Report([string]$Name, [string]$State, [string]$Detail) {
    $mark = @{ ok = '[ ok ]'; warn = '[warn]'; fail = '[FAIL]' }[$State]
    $color = @{ ok = 'Green'; warn = 'Yellow'; fail = 'Red' }[$State]
    Write-Host ("{0} {1,-22} {2}" -f $mark, $Name, $Detail) -ForegroundColor $color
    if ($State -eq 'fail') { $script:fail++ }
}
function Tool([string]$Name) { (Get-Command $Name -ErrorAction SilentlyContinue | Select-Object -First 1).Source }
function WinGetExe([string]$Exe) {
    $dir = Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Packages'
    if (Test-Path $dir) { Get-ChildItem $dir -Recurse -Filter $Exe -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty FullName }
}

Write-Host "Skid Patrol 2219 workstation check`n"

# --- Core tools ---
Report 'PowerShell' ($PSVersionTable.PSVersion.Major -ge 7 ? 'ok' : 'fail') "$($PSVersionTable.PSVersion)"
$node = Tool node
if ($node) { $v = (& node --version).TrimStart('v'); Report 'Node.js' ([version]$v -ge [version]'22.0' ? 'ok' : 'fail') "$v (need 22+)" } else { Report 'Node.js' fail 'not found (winget install OpenJS.NodeJS.LTS)' }
if (Tool git) { Report 'git' ok (& git --version) } else { Report 'git' fail 'not found' }

# --- Claude Code and GitHub ---
if (Tool claude) {
    $help = (& claude --help 2>&1) -join "`n"
    Report 'Claude Code' ($help -match '--effort' ? 'ok' : 'warn') ((& claude --version 2>&1) + ($help -match '--effort' ? '' : ' - update for --effort'))
} else { Report 'Claude Code' fail 'not found (npm install -g @anthropic-ai/claude-code)' }
if (Tool gh) {
    & gh auth status *> $null
    Report 'GitHub CLI' ($LASTEXITCODE -eq 0 ? 'ok' : 'fail') ($LASTEXITCODE -eq 0 ? 'logged in' : 'run: gh auth login')
} else { Report 'GitHub CLI' fail 'not found (winget install GitHub.cli)' }
$settings = Join-Path $root '.claude\settings.json'
$enabled = (Test-Path $settings) -and ((Get-Content $settings -Raw) -match 'skid-factory@skid-patrol')
Report 'skid-factory plugin' ($enabled ? 'ok' : 'fail') ($enabled ? 'enabled in .claude/settings.json (accept the trust prompt on first run)' : 'not enabled in .claude/settings.json')

# --- Unreal ---
$engines = Get-LauncherEngines
$ue59 = $engines | Where-Object Version -eq '5.9' | Select-Object -First 1
# The same install test as the runner preflight (Test-EngineInstall in UnrealCommon.psm1).
$engineRoot = $env:UE_ROOT ? $env:UE_ROOT : $(if ($ue59) { $ue59.Root } else { $null })
$install = Test-EngineInstall -Root $engineRoot -Want '5.9'
if ($install.Ok -and $env:UE_ROOT) { Report 'Unreal Engine' ok "UE_ROOT=$env:UE_ROOT" }
elseif ($install.Ok) { Report 'Unreal Engine 5.9' ok $engineRoot }
elseif ($env:UE_ROOT) { Report 'Unreal Engine' fail "UE_ROOT=$env:UE_ROOT is not a complete 5.9 install: $($install.Problems -join '; ')" }
elseif ($engines) { Report 'Unreal Engine 5.9' fail "not installed (have $($engines.Version -join ', ')). Epic Launcher > Unreal Engine > Library > + > 5.9 > install to F:\Unreal" }
else { Report 'Unreal Engine 5.9' fail 'not installed. Epic Launcher > Library > + > 5.9' }
if ($engineRoot) {
    $linuxLibs = Test-Path (Join-Path $engineRoot 'Engine\Intermediate\Build\Linux')
    Report 'UE Linux target' ($linuxLibs ? 'ok' : 'warn') ($linuxLibs ? 'installed' : 'Launcher > 5.9 > Options > tick Linux')
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (Test-Path $vswhere) {
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Workload.NativeGame Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property displayName
    if (-not $vs) { $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property displayName; $state = $vs ? 'warn' : 'fail'; $detail = $vs ? "$vs (add 'Game development with C++' workload)" : 'no MSVC toolchain' }
    else { $state = 'ok'; $detail = $vs }
    Report 'Visual Studio C++' $state $detail
} else { Report 'Visual Studio C++' fail 'Visual Studio not found (2022+ with Game development with C++)' }

$sdkJson = $engineRoot ? (Join-Path $engineRoot 'Engine\Config\Linux\Linux_SDK.json') : $null
$wantTc = ($sdkJson -and (Test-Path $sdkJson)) ? (Get-Content $sdkJson -Raw | ConvertFrom-Json).MainVersion : 'the version in Engine\Config\Linux\Linux_SDK.json'
if ($env:LINUX_MULTIARCH_ROOT -and (Test-Path $env:LINUX_MULTIARCH_ROOT)) {
    $match = $env:LINUX_MULTIARCH_ROOT -like "*$wantTc*"
    Report 'Linux toolchain' ($match ? 'ok' : 'warn') ($env:LINUX_MULTIARCH_ROOT + ($match ? '' : " (engine wants $wantTc)"))
} else { Report 'Linux toolchain' warn "LINUX_MULTIARCH_ROOT unset: Linux/Steam Deck builds skip. Install https://cdn.unrealengine.com/CrossToolchain_Linux/$wantTc.exe" }
Report 'macOS builds' warn 'need a Mac with Xcode (not buildable from Windows)'
Report 'Web demo' warn 'the installed 5.9 has Wasm build scripts but no runtime libraries: the web demo needs a source-built engine'

# --- Editor integration ---
$mcpJson = Join-Path $root '.mcp.json'
$mcpUrl = (Test-Path $mcpJson) ? (Get-Content $mcpJson -Raw | ConvertFrom-Json).mcpServers.unreal.url : $null
if (-not $mcpUrl) { Report 'Unreal MCP' fail '.mcp.json has no "unreal" server entry' }
else {
    $port = ([uri]$mcpUrl).Port
    $up = Test-NetConnection 127.0.0.1 -Port $port -InformationLevel Quiet -WarningAction SilentlyContinue
    Report 'Unreal MCP' ($up ? 'ok' : 'warn') ($up ? "$mcpUrl answering" : "$mcpUrl configured; start the editor with -ModelContextProtocolStartServer (or Editor Preferences > Agentic Workflows > Auto Start Server)")
}

# --- Formatting and linting ---
$cf = Tool clang-format; if (-not $cf -and (Test-Path 'C:\Program Files\LLVM\bin\clang-format.exe')) { Report 'clang-format' warn 'installed but not on PATH - run setup' } elseif ($cf) { Report 'clang-format' ok $cf } else { Report 'clang-format' fail 'not found (winget install LLVM.LLVM)' }
$al = (Tool actionlint) ?? (WinGetExe actionlint.exe); Report 'actionlint' ($al ? ((Tool actionlint) ? 'ok' : 'warn') : 'warn') ($al ? $al : 'not found (winget install rhysd.actionlint)')
$sc = (Tool shellcheck) ?? (WinGetExe shellcheck.exe); Report 'shellcheck' ($sc ? 'ok' : 'warn') ($sc ? $sc : 'not found (winget install koalaman.shellcheck)')

# --- Version control decision ---
$lorePlugin = $engineRoot ? (Join-Path $engineRoot 'Engine/Plugins/Experimental/LoreSourceControl/LoreSourceControl.uplugin') : $null
if ($lorePlugin -and (Test-Path $lorePlugin)) { Report 'Lore plugin' ok 'LoreSourceControl in the engine' } else { Report 'Lore plugin' warn 'LoreSourceControl not found in the engine' }
if (Test-Path (Join-Path $root '.lore')) { Report 'Lore workspace' ok 'project folder is a Lore workspace' }
else { Report 'Lore workspace' warn 'not connected: in the editor, Revision Control > Connect > Lore (docs/factory.md#lore-binary-assets)' }
if ($env:SKID_LORE_WORKSPACE) { Report 'SKID_LORE_WORKSPACE' ((Test-Path (Join-Path $env:SKID_LORE_WORKSPACE '.lore')) ? 'ok' : 'warn') $env:SKID_LORE_WORKSPACE }
else { Report 'SKID_LORE_WORKSPACE' warn 'unset: runtime CI and release fail at Lore content; other jobs build without it (docs/factory.md#lore-binary-assets)' }

# --- Factory switches ---
Report 'SKID_FACTORY_EMIT' ($env:SKID_FACTORY_EMIT -eq '1' ? 'ok' : 'warn') ($env:SKID_FACTORY_EMIT -eq '1' ? 'session summaries go to the factory' : 'off: set to 1 to post session summaries (needs the factory App installed)')

Write-Host ''
if ($fail) { Write-Host "$fail required check(s) failed." -ForegroundColor Red; exit 1 }
Write-Host 'All required checks passed.' -ForegroundColor Green
exit 0
