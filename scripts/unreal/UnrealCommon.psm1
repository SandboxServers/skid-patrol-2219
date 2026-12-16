# Shared helpers for the Skid Patrol 2219 Unreal scripts.
Set-StrictMode -Version Latest

$script:RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$script:PreferredEngine = '5.9'

function Get-RepoRoot { $script:RepoRoot }

function Find-Uproject {
    Get-ChildItem -Path $script:RepoRoot -Filter *.uproject -File -ErrorAction SilentlyContinue | Select-Object -First 1
}

function Exit-IfNoProject {
    param([string]$What = 'step')
    $p = Find-Uproject
    if (-not $p) {
        Write-Host "skid-patrol: no .uproject in the repository yet; skipping $What."
        exit 0
    }
    $p
}

# Engine installs known to the Epic Launcher: @{ Version = '5.8'; Root = 'C:\...\UE_5.8' }
# Installed engines: the Launcher's list, plus the usual install folders (the list can go missing
# when the Launcher resets). Version comes from Engine\Build\Build.version, newest first.
function Get-LauncherEngines {
    $roots = [System.Collections.Generic.List[string]]::new()
    $dat = Join-Path $env:ProgramData 'Epic\UnrealEngineLauncher\LauncherInstalled.dat'
    if (Test-Path $dat) {
        (Get-Content $dat -Raw | ConvertFrom-Json).InstallationList |
            Where-Object { $_.AppName -match '^UE_\d+\.\d+$' } | ForEach-Object { $roots.Add($_.InstallLocation) }
    }
    foreach ($base in @("$HOME\Epic Games", "$env:ProgramFiles\Epic Games", 'F:\Unreal', 'D:\Epic Games', 'E:\Epic Games')) {
        if (Test-Path $base) { Get-ChildItem $base -Directory -Filter 'UE_*' -ErrorAction SilentlyContinue | ForEach-Object { $roots.Add($_.FullName) } }
    }
    @($roots | Select-Object -Unique | ForEach-Object {
        $bv = Join-Path $_ 'Engine\Build\Build.version'
        if (Test-Path $bv) {
            $v = Get-Content $bv -Raw | ConvertFrom-Json
            [pscustomobject]@{ Version = "$($v.MajorVersion).$($v.MinorVersion)"; Root = $_ }
        }
    } | Sort-Object { [version]$_.Version } -Descending)
}

# UE_ROOT wins; then the .uproject's EngineAssociation; then the preferred version; then the newest.
function Find-Engine {
    param([System.IO.FileInfo]$Uproject)
    if ($env:UE_ROOT) {
        if (Test-Path (Join-Path $env:UE_ROOT 'Engine\Build\BatchFiles\Build.bat')) { return $env:UE_ROOT }
        throw "UE_ROOT=$env:UE_ROOT does not look like an Unreal Engine install."
    }
    $engines = Get-LauncherEngines
    $want = $script:PreferredEngine
    if ($Uproject) {
        $assoc = (Get-Content $Uproject.FullName -Raw | ConvertFrom-Json).EngineAssociation
        if ($assoc) { $want = $assoc }
    }
    $hit = $engines | Where-Object Version -eq $want | Select-Object -First 1
    if ($hit) { return $hit.Root }
    if ($engines) {
        Write-Warning "Unreal Engine $want not installed; using $($engines[0].Version). Install $want from the Epic Launcher."
        return $engines[0].Root
    }
    throw 'No Unreal Engine install found. Install UE 5.9 from the Epic Launcher or set UE_ROOT.'
}

# The engine's Major.Minor version from Engine\Build\Build.version, or null when it cannot be read.
function Get-EngineVersion {
    param([string]$Root)
    if (-not $Root) { return $null }
    $bv = Join-Path $Root 'Engine\Build\Build.version'
    if (-not (Test-Path -LiteralPath $bv)) { return $null }
    try {
        $v = Get-Content -LiteralPath $bv -Raw | ConvertFrom-Json
        "$($v.MajorVersion).$($v.MinorVersion)"
    } catch { $null }
}

# Is this engine root a complete install of the wanted version? Returns Ok, Version and Problems; the same test serves
# the runner preflight and check-workstation.ps1, so they agree on what "UE 5.9 installed" means.
function Test-EngineInstall {
    param([string]$Root, [string]$Want = $script:PreferredEngine)
    $problems = [System.Collections.Generic.List[string]]::new()
    $version = $null
    if (-not $Root) { $problems.Add('no engine root was found') }
    else {
        $version = Get-EngineVersion -Root $Root
        if (-not $version) { $problems.Add("no Engine\Build\Build.version under $Root") }
        elseif ($version -ne $Want) { $problems.Add("the engine is $version, not $Want") }
        if (-not (Test-Path -LiteralPath (Get-EditorCmd -Engine $Root))) { $problems.Add('UnrealEditor-Cmd.exe is missing') }
        if (-not (Test-Path -LiteralPath (Get-BuildBat -Engine $Root))) { $problems.Add('Build.bat is missing') }
    }
    [pscustomobject]@{ Ok = ($problems.Count -eq 0); Version = $version; Root = $Root; Problems = @($problems) }
}

function Get-EditorCmd { param([string]$Engine) Join-Path $Engine 'Engine\Binaries\Win64\UnrealEditor-Cmd.exe' }
function Get-BuildBat  { param([string]$Engine) Join-Path $Engine 'Engine\Build\BatchFiles\Build.bat' }
function Get-RunUAT    { param([string]$Engine) Join-Path $Engine 'Engine\Build\BatchFiles\RunUAT.bat' }

function Invoke-Native {
    param([string]$Exe, [string[]]$Arguments)
    Write-Host ">> $Exe $($Arguments -join ' ')"
    & $Exe @Arguments | Out-Host  # keep tool output out of the return value
    $LASTEXITCODE
}

# The Unreal MCP port, read in one place by test.ps1, perf.ps1 and ensure-mcp.ps1. SKID_MCP_PORT when set (the
# register-runner and agent-windows jobs set it per editor slot), else the editor's default 8000.
function Get-McpPort {
    $raw = $env:SKID_MCP_PORT
    if (-not $raw) { return 8000 }
    $port = 0
    if (-not [int]::TryParse($raw.Trim(), [ref]$port) -or $port -lt 1024 -or $port -gt 65535) {
        throw "SKID_MCP_PORT must be a port number from 1024 to 65535, not '$raw'."
    }
    return $port
}

Export-ModuleMember -Function Get-RepoRoot, Find-Uproject, Exit-IfNoProject, Get-LauncherEngines, Find-Engine, Get-EngineVersion, Test-EngineInstall, Get-EditorCmd, Get-BuildBat, Get-RunUAT, Invoke-Native, Get-McpPort
