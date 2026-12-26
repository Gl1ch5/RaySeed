param(
    [switch]$Uninstall,
    [switch]$Help,
    [switch]$DryRun
)
$ErrorActionPreference = "Stop"
if ($Help) {
    Write-Host "Usage: setup_mfg_unlocker.ps1 [-Uninstall] [-DryRun] [-Help]"
    Write-Host "EXPERIMENTAL / UNOFFICIAL opt-in helper for DLSS-G / Multi-Frame Generation DLLs inside engine\bin\."
    Write-Host "Never modifies Windows system files. Use -Uninstall to remove optional DLSS-G / unlocker DLLs."
    exit 0
}
$RootDir = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$BinDir = Join-Path $RootDir "engine\bin"
$BackupDir = Join-Path $BinDir ".mfg_backup"
$ManagedDlls = @("sl.dlss_g.dll", "nvngx_dlssg.dll", "dlssg_to_fsr3_amd_is_better.dll", "version.dll")

if ($Uninstall) {
    Write-Host "[RaySeed MFG] Removing optional DLSS-G / MFG files from $BinDir..."
    foreach ($f in $ManagedDlls) {
        $p = Join-Path $BinDir $f
        if (Test-Path $p) {
            if ($DryRun) { Write-Host "  DryRun: would remove $p" }
            else { Remove-Item -Force $p; Write-Host "  Removed $f" }
        }
    }
    if (Test-Path $BackupDir) {
        if (-not $DryRun) {
            Get-ChildItem -Path $BackupDir -Filter "*.dll" | Copy-Item -Destination $BinDir -Force
            Remove-Item -Recurse -Force $BackupDir
        }
        Write-Host "[RaySeed MFG] Restored backed-up DLLs."
    }
    Write-Host "[RaySeed MFG] Uninstall complete."
    exit 0
}

Write-Host "================================================================="
Write-Host "  EXPERIMENTAL / UNOFFICIAL OPT-IN: DLSS-G / MFG DLL Helper"
Write-Host "  - Only touches local engine\bin\ (git-ignored)."
Write-Host "  - Requires official NVIDIA Streamline sl.dlss_g.dll + nvngx_dlssg.dll"
Write-Host "    or user-supplied experimental MFG shim placed in engine\bin\."
Write-Host "  - Run scripts\windows\Remove_MFG_Unlocker.bat to cleanly revert."
Write-Host "================================================================="
if ($DryRun) {
    Write-Host "[RaySeed MFG] DryRun: would verify engine\bin\sl.dlss_g.dll and nvngx_dlssg.dll"
    exit 0
}
$hasSlG = Test-Path (Join-Path $BinDir "sl.dlss_g.dll")
$hasNgxG = Test-Path (Join-Path $BinDir "nvngx_dlssg.dll")
if ($hasSlG -and $hasNgxG) {
    Write-Host "[RaySeed MFG] Found sl.dlss_g.dll and nvngx_dlssg.dll in $BinDir."
    Write-Host "[RaySeed MFG] Launch RaySeed with: --fg dlss_g --fg-mult 2 (or 3/4/6 on supported RTX hardware)."
} else {
    Write-Host "[RaySeed MFG] Not installed yet."
    Write-Host "  1. Download NVIDIA Streamline SDK (https://github.com/NVIDIAGameWorks/Streamline/releases)"
    Write-Host "  2. Copy sl.dlss_g.dll and nvngx_dlssg.dll into: $BinDir"
    Write-Host "  3. Re-run this script to verify."
}
