param(
    [switch]$Help,
    [switch]$DryRun
)
$ErrorActionPreference = "Stop"
if ($Help) {
    Write-Host "Usage: setup_reflex2.ps1 [-DryRun] [-Help]"
    Write-Host "Probes for NVIDIA Reflex 2 / Latewarp runtime DLLs (nvngx_latewarp.dll / sl.latewarp.dll)."
    Write-Host "RaySeed always includes a built-in cross-vendor latewarp.comp compute shader fallback."
    exit 0
}
$RootDir = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$BinDir = Join-Path $RootDir "engine\bin"
Write-Host "[RaySeed Reflex 2] Probing for nvngx_latewarp.dll / sl.latewarp.dll..."
$found = @()
foreach ($name in @("nvngx_latewarp.dll", "sl.latewarp.dll")) {
    $local = Join-Path $BinDir $name
    if (Test-Path $local) { $found += $local }
}
$ngxStore = Join-Path $env:ProgramData "NVIDIA\NGX\models"
if (Test-Path $ngxStore) {
    $sysHits = Get-ChildItem -Path $ngxStore -Recurse -Filter "*latewarp*.dll" -ErrorAction SilentlyContinue
    foreach ($h in $sysHits) { $found += $h.FullName }
}
if ($found.Count -gt 0) {
    Write-Host "[RaySeed Reflex 2] Discovered Latewarp runtime files:"
    foreach ($f in $found) { Write-Host "  - $f" }
} else {
    Write-Host "[RaySeed Reflex 2] Official nvngx_latewarp.dll / sl.latewarp.dll not found on this machine."
    Write-Host "[RaySeed Reflex 2] Built-in Vulkan compute Frame Warp (latewarp_shader) is READY out of the box."
    Write-Host "[RaySeed Reflex 2] Launch with: --latency latewarp"
}
