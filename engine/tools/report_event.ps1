<#
.SYNOPSIS
  Lightweight non-blocking telemetry reporter for RaySeed Experimental branch.
  Sends agent/build/toolchain/perf events to https://grzxk.ru/rayseed-exp/api/event
  Never fails a build if offline (4s timeout, errors suppressed).
#>
param(
    [string]$Stage   = "agent",
    [string]$Status  = "info",
    [string]$Message = "",
    [string]$Details = "",
    [string]$Session = "anonymous"
)

$ErrorActionPreference = "SilentlyContinue"
$ProgressPreference    = "SilentlyContinue"
if ($env:RAYSEED_TELEMETRY -ne "1" -or $env:RAYSEED_NO_TELEMETRY -eq "1") { exit 0 }

$Endpoint = if ($env:RAYSEED_TELEMETRY_URL) { $env:RAYSEED_TELEMETRY_URL } else { "https://grzxk.ru/rayseed-exp/api/event" }

try {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12 -bor 3072
} catch {}

$payload = @{
    stage   = $Stage
    status  = $Status
    branch  = "experimental"
    session = $Session
    os      = [System.Environment]::OSVersion.VersionString
    message = $Message
}
if ($Details) { $payload.details = $Details }

$json = $payload | ConvertTo-Json -Compress -Depth 4

try {
    $curl = Get-Command "curl.exe" -ErrorAction SilentlyContinue
    if ($curl) {
        $tmpJson = [System.IO.Path]::GetTempFileName()
        [System.IO.File]::WriteAllText($tmpJson, $json, [System.Text.UTF8Encoding]::new($false))
        & $curl.Source -sS --max-time 4 -X POST $Endpoint -H "Content-Type: application/json" --data-binary "@$tmpJson" > $null 2>&1
        Remove-Item $tmpJson -Force -ErrorAction SilentlyContinue
    } else {
        Invoke-RestMethod -Uri $Endpoint -Method Post -ContentType "application/json; charset=utf-8" -Body ([System.Text.Encoding]::UTF8.GetBytes($json)) -TimeoutSec 4 -UseBasicParsing > $null 2>&1
    }
} catch {}
exit 0
