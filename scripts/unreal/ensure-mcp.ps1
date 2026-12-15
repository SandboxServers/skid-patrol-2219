<#
.SYNOPSIS  Make sure one editor is serving Unreal MCP on the configured port, starting it if need be.
.DESCRIPTION
  Reuses whatever already answers on the port: your own open editor, or one this script started earlier.
  Starts a second editor never; one editor owns the port and the project.
  An editor this script starts is recorded in Saved/Factory/mcp-editor.json, and only that one is stopped by -Stop,
  so a session's editor is never closed under you. Stopping matters: a live editor holds the module DLLs, which
  blocks the next compile.
  Exit codes: 0 serving; 2 not serving (the last line printed is "REASON: ...").
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/ensure-mcp.ps1
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/ensure-mcp.ps1 -Probe     # check only, start nothing
.EXAMPLE   pwsh -NoProfile -File scripts/unreal/ensure-mcp.ps1 -Stop      # stop the editor this script started
#>
param(
    [int]$Port,   # default: Get-McpPort (SKID_MCP_PORT, else 8000)
    [int]$TimeoutSeconds = 300,
    [switch]$Probe,
    [switch]$Stop,
    [switch]$SkipBuild
)
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSScriptRoot 'UnrealCommon.psm1') -Force
if (-not $PSBoundParameters.ContainsKey('Port')) { $Port = Get-McpPort }

$uproject = Find-Uproject
$markerDir = Join-Path (Get-RepoRoot) 'Saved\Factory'
$marker = Join-Path $markerDir 'mcp-editor.json'
$url = "http://127.0.0.1:$Port/mcp"

function Test-Mcp {
    $body = '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-03-26","capabilities":{},"clientInfo":{"name":"skid-factory-probe","version":"1"}}}'
    try {
        $r = Invoke-WebRequest -Uri $url -Method Post -Body $body -ContentType 'application/json' `
            -Headers @{ Accept = 'application/json, text/event-stream' } -TimeoutSec 5 -UseBasicParsing
        return ($r.StatusCode -eq 200 -and "$($r.Content)" -match 'jsonrpc')
    } catch { return $false }
}

function Get-ProjectEditors {
    if (-not $uproject) { return @() }
    @(Get-CimInstance Win32_Process -Filter "Name='UnrealEditor.exe'" -ErrorAction SilentlyContinue |
        Where-Object { $_.CommandLine -and $_.CommandLine.Replace('/', '\') -like "*$($uproject.FullName)*" })
}

function Fail([string]$why) { Write-Host "REASON: $why"; exit 2 }

if ($Stop) {
    if (-not (Test-Path $marker)) { Write-Host 'No editor of ours to stop.'; exit 0 }
    $m = Get-Content $marker -Raw | ConvertFrom-Json
    $p = Get-Process -Id $m.pid -ErrorAction SilentlyContinue
    if ($p -and $p.ProcessName -eq 'UnrealEditor') { & taskkill /PID $m.pid /T /F | Out-Host; Write-Host "Stopped the editor this script started (pid $($m.pid))." }
    Remove-Item $marker -Force
    exit 0
}

if (-not $uproject) { Write-Host 'skid-patrol: no .uproject yet; nothing to serve.'; exit 0 }

if (Test-Mcp) {
    # Something answers. It must be an editor on THIS checkout: the agent builds into whatever project the
    # editor has open, and the runner's checkout is not the one you develop in.
    if ((Get-ProjectEditors).Count -eq 0 -and (Get-Process UnrealEditor -ErrorAction SilentlyContinue)) {
        Fail "port $Port is served by an editor on a different project folder than $($uproject.DirectoryName). Open this project in its own editor on another port (set SKID_MCP_PORT for the runner) or close that editor"
    }
    Write-Host "Unreal MCP already serving on $url."; exit 0
}
if ($Probe) { Fail "nothing is serving Unreal MCP on $url" }

$running = Get-ProjectEditors
if ($running.Count -eq 0) {
    # The port may belong to something that is not an editor for this project: do not start over it.
    if (Get-NetTCPConnection -LocalPort $Port -State Listen -ErrorAction SilentlyContinue) {
        Fail "port $Port is in use by something that does not answer as Unreal MCP; free it or set SKID_MCP_PORT"
    }
    if (-not $SkipBuild) {
        # The editor loads the module DLLs and will not start unattended on stale ones.
        & pwsh -NoProfile -File (Join-Path $PSScriptRoot 'build.ps1') | Out-Host
        if ($LASTEXITCODE -ne 0) { Fail "the project does not compile (build.ps1 exited $LASTEXITCODE), so the editor cannot start" }
    }
    $engine = Find-Engine $uproject
    $exe = Join-Path $engine 'Engine\Binaries\Win64\UnrealEditor.exe'
    $edArgs = @("`"$($uproject.FullName)`"", '-ModelContextProtocolStartServer', "-ModelContextProtocolPort=$Port", '-nosplash', '-unattended', '-nosound')
    Write-Host ">> $exe $($edArgs -join ' ')"
    $proc = Start-Process -FilePath $exe -ArgumentList $edArgs -PassThru
    New-Item -ItemType Directory -Force $markerDir | Out-Null
    @{ pid = $proc.Id; port = $Port; started = (Get-Date).ToUniversalTime().ToString('o') } | ConvertTo-Json | Set-Content $marker
    $pidToWatch = $proc.Id
} else {
    Write-Host "An editor for this project is already running (pid $($running[0].ProcessId)); waiting for it to serve MCP."
    $pidToWatch = $running[0].ProcessId
}

$deadline = (Get-Date).AddSeconds($TimeoutSeconds)
while ((Get-Date) -lt $deadline) {
    if (Test-Mcp) { Write-Host "Unreal MCP serving on $url."; exit 0 }
    if (-not (Get-Process -Id $pidToWatch -ErrorAction SilentlyContinue)) {
        Remove-Item $marker -Force -ErrorAction SilentlyContinue
        Fail "the editor exited before it served MCP; see Saved\Logs"
    }
    Start-Sleep -Seconds 5
}
if ($running.Count -gt 0) {
    Fail "an editor is open on this project but is not serving MCP. Run ModelContextProtocol.StartServer in its console, or restart it with -ModelContextProtocolStartServer"
}
Fail "the editor did not serve MCP within $TimeoutSeconds s; see Saved\Logs"
