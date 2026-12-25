<#
.SYNOPSIS
  Auto-downloads portable build toolchain for RaySeed (Zig C++ + optional glslang.exe)
  only if missing from tools/ and PATH. Keeps the RaySeed starter archive tiny!
.PARAMETER WantZig
  Download portable Zig C++ (Clang + LLD + Windows SDK headers/libs) to tools\zig\
.PARAMETER WantGlslang
  Download standalone Khronos glslang.exe from GitHub Releases to tools\glslang.exe
#>
param(
    [switch]$WantZig,
    [switch]$WantGlslang
)

$ErrorActionPreference = "Stop"
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$ToolsDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$TmpDir   = Join-Path $ToolsDir "_download_tmp"
New-Item -ItemType Directory -Force -Path $TmpDir | Out-Null

# Default: check both if neither switch specified
if (-not $WantZig -and -not $WantGlslang) {
    $WantZig = $true
    $WantGlslang = $true
}

if ($WantGlslang) {
    $glslPath = Join-Path $ToolsDir "glslang.exe"
    $inPath = Get-Command "glslang" -ErrorAction SilentlyContinue
    if ((Test-Path $glslPath) -or $inPath) {
        Write-Host "[Setup] glslang already available."
    } else {
        $url = "https://github.com/KhronosGroup/glslang/releases/download/master-tot/glslang-main-windows-x86_64-release.zip"
        $zip = Join-Path $TmpDir "glslang.zip"
        $ext = Join-Path $TmpDir "glslang_ext"
        Write-Host "[Setup] Downloading Khronos glslang from GitHub..."
        Write-Host "        $url"
        Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing
        Expand-Archive -Path $zip -DestinationPath $ext -Force
        $exe = Get-ChildItem -Path $ext -Recurse -Filter "glslang.exe" | Select-Object -First 1
        if (-not $exe) { throw "glslang.exe not found inside downloaded archive." }
        Copy-Item $exe.FullName -Destination $glslPath -Force
        Write-Host "[Setup] Installed tools\glslang.exe"
    }
}

if ($WantZig) {
    $zigExe = Join-Path $ToolsDir "zig\zig.exe"
    $inPath = Get-Command "zig" -ErrorAction SilentlyContinue
    if ((Test-Path $zigExe) -or $inPath) {
        Write-Host "[Setup] Zig C++ already available."
    } else {
        Write-Host "[Setup] Fetching official Zig release index..."
        $idx = Invoke-RestMethod -Uri "https://ziglang.org/download/index.json" -UseBasicParsing
        # Pick latest stable semantic version (skip 'master')
        $stableKeys = $idx.PSObject.Properties.Name | Where-Object { $_ -match '^\d+\.\d+\.\d+$' }
        $latestVer = ($stableKeys | Sort-Object { [Version]$_ } -Descending | Select-Object -First 1)
        $entry = $idx.$latestVer
        # Handle both old ('x86_64-windows') keys and new tarball URLs
        $winEntry = $entry.'x86_64-windows'
        if (-not $winEntry) { throw "Could not locate x86_64-windows package for Zig $latestVer" }
        $url = $winEntry.tarball
        $zip = Join-Path $TmpDir "zig.zip"
        $ext = Join-Path $TmpDir "zig_ext"
        Write-Host "[Setup] Downloading Zig $latestVer (x86_64-windows)..."
        Write-Host "        $url"
        Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing
        Write-Host "[Setup] Extracting Zig..."
        Expand-Archive -Path $zip -DestinationPath $ext -Force
        $found = Get-ChildItem -Path $ext -Recurse -Filter "zig.exe" | Select-Object -First 1
        if (-not $found) { throw "zig.exe not found inside downloaded archive." }
        $destDir = Join-Path $ToolsDir "zig"
        if (Test-Path $destDir) { Remove-Item $destDir -Recurse -Force }
        Move-Item $found.Directory.FullName -Destination $destDir -Force
        Write-Host "[Setup] Installed portable Zig $latestVer to tools\zig\zig.exe"
    }
}

Remove-Item $TmpDir -Recurse -Force -ErrorAction SilentlyContinue
Write-Host "[Setup] Toolchain ready!"
