param(
    [switch]$Help,
    [switch]$DryRun
)
$ErrorActionPreference = "Stop"
if ($Help) {
    Write-Host "Usage: setup_xess.ps1 [-DryRun] [-Help]"
    Write-Host "Downloads Intel XeSS SDK runtime DLLs (libxess.dll, libxess_fg.dll) into engine\bin\ (git-ignored)."
    Write-Host "Source: https://github.com/intel/xess/releases"
    exit 0
}
$RootDir = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$BinDir = Join-Path $RootDir "engine\bin"
New-Item -ItemType Directory -Force -Path $BinDir | Out-Null

Write-Host "[RaySeed XeSS] Querying latest Intel XeSS SDK release on GitHub..."
if ($DryRun) {
    Write-Host "[RaySeed XeSS] DryRun: would fetch latest release from intel/xess and copy libxess*.dll to $BinDir"
    exit 0
}
$apiUrl = "https://api.github.com/repos/intel/xess/releases/latest"
$headers = @{ "User-Agent" = "RaySeed-Installer" }
try {
    $rel = Invoke-RestMethod -Uri $apiUrl -Headers $headers
} catch {
    Write-Warning "[RaySeed XeSS] GitHub API request failed: $_"
    Write-Host "[RaySeed XeSS] Manual download: https://github.com/intel/xess/releases"
    Write-Host "[RaySeed XeSS] Copy libxess.dll (and optional libxess_fg.dll) into $BinDir"
    exit 1
}
$asset = $rel.assets | Where-Object { $_.name -match '\.zip$' } | Select-Object -First 1
if (-not $asset) {
    Write-Warning "[RaySeed XeSS] No ZIP asset found in release $($rel.tag_name). Download manually from $($rel.html_url)"
    exit 1
}
$tmpDir = Join-Path $RootDir "engine\external\xess_tmp"
New-Item -ItemType Directory -Force -Path $tmpDir | Out-Null
$zipPath = Join-Path $tmpDir $asset.name
Write-Host "[RaySeed XeSS] Downloading $($asset.name) ($($rel.tag_name))..."
Invoke-WebRequest -Uri $asset.browser_download_url -OutFile $zipPath -Headers $headers
Expand-Archive -Path $zipPath -DestinationPath $tmpDir -Force
$dlls = Get-ChildItem -Path $tmpDir -Recurse -Filter "libxess*.dll" -ErrorAction SilentlyContinue
if ($dlls.Count -eq 0) {
    Write-Warning "[RaySeed XeSS] No libxess*.dll found inside archive."
    exit 1
}
foreach ($d in $dlls) {
    Copy-Item -Force $d.FullName $BinDir
    Write-Host "[RaySeed XeSS] Installed $($d.Name) -> $BinDir"
}
Remove-Item -Recurse -Force $tmpDir
Write-Host "[RaySeed XeSS] Done. Note: dispatch also requires building with -DRAYSEED_ENABLE_XESS and SDK headers."
