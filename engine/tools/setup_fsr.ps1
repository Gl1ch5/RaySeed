param(
    [switch]$Help,
    [switch]$DryRun
)
$ErrorActionPreference = "Stop"
if ($Help) {
    Write-Host "Usage: setup_fsr.ps1 [-DryRun] [-Help]"
    Write-Host "Downloads signed AMD FidelityFX SDK Vulkan runtime DLLs into engine\bin\ (git-ignored)."
    Write-Host "Source: https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases"
    exit 0
}
$RootDir = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$BinDir = Join-Path $RootDir "engine\bin"
New-Item -ItemType Directory -Force -Path $BinDir | Out-Null

Write-Host "[RaySeed FSR] Querying latest AMD FidelityFX SDK release on GitHub..."
if ($DryRun) {
    Write-Host "[RaySeed FSR] DryRun: would fetch latest release from GPUOpen-LibrariesAndSDKs/FidelityFX-SDK and copy amd_fidelityfx_*.dll to $BinDir"
    exit 0
}
$apiUrl = "https://api.github.com/repos/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases/latest"
$headers = @{ "User-Agent" = "RaySeed-Installer" }
try {
    $rel = Invoke-RestMethod -Uri $apiUrl -Headers $headers
} catch {
    Write-Warning "[RaySeed FSR] GitHub API request failed: $_"
    Write-Host "[RaySeed FSR] Manual download: https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases"
    Write-Host "[RaySeed FSR] Copy amd_fidelityfx_loader_vk.dll / amd_fidelityfx_upscaler_vk.dll into $BinDir"
    exit 1
}
$asset = $rel.assets | Where-Object { $_.name -match '\.zip$' } | Select-Object -First 1
if (-not $asset) {
    Write-Warning "[RaySeed FSR] No ZIP asset found in release $($rel.tag_name). Download manually from $($rel.html_url)"
    exit 1
}
$tmpDir = Join-Path $RootDir "engine\external\fsr_tmp"
New-Item -ItemType Directory -Force -Path $tmpDir | Out-Null
$zipPath = Join-Path $tmpDir $asset.name
Write-Host "[RaySeed FSR] Downloading $($asset.name) ($($rel.tag_name))..."
Invoke-WebRequest -Uri $asset.browser_download_url -OutFile $zipPath -Headers $headers
Expand-Archive -Path $zipPath -DestinationPath $tmpDir -Force
$dlls = Get-ChildItem -Path $tmpDir -Recurse -Filter "amd_fidelityfx_*.dll" -ErrorAction SilentlyContinue
if ($dlls.Count -eq 0) {
    Write-Warning "[RaySeed FSR] No amd_fidelityfx_*.dll found inside archive."
    exit 1
}
foreach ($d in $dlls) {
    Copy-Item -Force $d.FullName $BinDir
    Write-Host "[RaySeed FSR] Installed $($d.Name) -> $BinDir"
}
Remove-Item -Recurse -Force $tmpDir
Write-Host "[RaySeed FSR] Done. Note: dispatch also requires building with -DRAYSEED_ENABLE_FSR and SDK headers."
