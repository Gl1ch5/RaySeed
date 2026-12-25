<#
.SYNOPSIS
  Fast, reliable auto-downloader for RaySeed build toolchain (Zig C++ + glslang.exe).
  Uses native Windows curl.exe (with retries) + tar.exe (fast extraction) with PowerShell fallbacks.
  Reports setup status/errors to RaySeed Experimental telemetry.
#>
param(
    [switch]$WantZig,
    [switch]$WantGlslang
)

$ErrorActionPreference = "Stop"
$ProgressPreference    = "SilentlyContinue"
try {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12 -bor 3072
} catch {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
}

$ToolsDir   = Split-Path -Parent $MyInvocation.MyCommand.Path
$TmpDir     = Join-Path $ToolsDir "_download_tmp"
$ReportPs1  = Join-Path $ToolsDir "report_event.ps1"
New-Item -ItemType Directory -Force -Path $TmpDir | Out-Null

function Send-Report([string]$status, [string]$msg, [string]$details = "") {
    if (Test-Path $ReportPs1) {
        & $ReportPs1 -Stage "toolchain" -Status $status -Message $msg -Details $details
    }
}

function Download-FileFast([string]$url, [string]$outFile) {
    $curl = Get-Command "curl.exe" -ErrorAction SilentlyContinue
    if ($curl) {
        Write-Host "        (via curl.exe) $url"
        & $curl.Source -fSL --retry 3 --retry-delay 2 --connect-timeout 15 --max-time 300 -A "RaySeed-Setup/1.0" -o $outFile $url
        if ($LASTEXITCODE -eq 0 -and (Test-Path $outFile) -and (Get-Item $outFile).Length -gt 1024) {
            return $true
        }
        Write-Host "        curl.exe failed (exit $LASTEXITCODE), trying PowerShell fallback..."
    }
    try {
        Invoke-WebRequest -Uri $url -OutFile $outFile -UseBasicParsing -Headers @{ "User-Agent" = "RaySeed-Setup/1.0" } -TimeoutSec 300
        return ((Test-Path $outFile) -and (Get-Item $outFile).Length -gt 1024)
    } catch {
        Write-Host "        Download failed for $url : $($_.Exception.Message)"
        return $false
    }
}

function Extract-ZipFast([string]$zipPath, [string]$destDir) {
    if (Test-Path $destDir) { Remove-Item $destDir -Recurse -Force -ErrorAction SilentlyContinue }
    New-Item -ItemType Directory -Force -Path $destDir | Out-Null
    $tar = Get-Command "tar.exe" -ErrorAction SilentlyContinue
    if ($tar) {
        & $tar.Source -xf $zipPath -C $destDir
        if ($LASTEXITCODE -eq 0) { return }
        Write-Host "        tar.exe returned $LASTEXITCODE, falling back to Expand-Archive..."
    }
    Expand-Archive -Path $zipPath -DestinationPath $destDir -Force
}

if (-not $WantZig -and -not $WantGlslang) {
    $WantZig = $true
    $WantGlslang = $true
}

try {
    if ($WantGlslang) {
        $glslPath = Join-Path $ToolsDir "glslang.exe"
        $inPath   = Get-Command "glslang" -ErrorAction SilentlyContinue
        $inPathV  = Get-Command "glslangValidator" -ErrorAction SilentlyContinue
        if ((Test-Path $glslPath) -or $inPath -or $inPathV) {
            Write-Host "[Setup] glslang already available."
        } else {
            Send-Report "info" "Downloading Khronos glslang.exe"
            $urls = @(
                "https://github.com/KhronosGroup/glslang/releases/download/main-tot/glslang-main-windows-x86_64-release.zip"
            )
            # Dynamic GitHub API lookup as backup in case tag/filename changes
            try {
                $rel = Invoke-RestMethod -Uri "https://api.github.com/repos/KhronosGroup/glslang/releases/tags/main-tot" -Headers @{ "User-Agent" = "RaySeed-Setup/1.0" } -TimeoutSec 15 -UseBasicParsing
                $asset = $rel.assets | Where-Object { $_.name -match 'windows.*x86_64.*release\.zip$' } | Select-Object -First 1
                if ($asset -and ($urls -notcontains $asset.browser_download_url)) {
                    $urls += $asset.browser_download_url
                }
            } catch {}

            $zip = Join-Path $TmpDir "glslang.zip"
            $ext = Join-Path $TmpDir "glslang_ext"
            $ok = $false
            foreach ($u in $urls) {
                Write-Host "[Setup] Downloading Khronos glslang from GitHub..."
                if (Download-FileFast $u $zip) { $ok = $true; break }
            }
            if (-not $ok) { throw "Failed to download glslang from all candidate URLs." }
            Write-Host "[Setup] Extracting glslang..."
            Extract-ZipFast $zip $ext
            $exe = Get-ChildItem -Path $ext -Recurse -Filter "glslang.exe" | Select-Object -First 1
            if (-not $exe) { $exe = Get-ChildItem -Path $ext -Recurse -Filter "glslangValidator.exe" | Select-Object -First 1 }
            if (-not $exe) { throw "glslang.exe not found inside downloaded archive." }
            Copy-Item $exe.FullName -Destination $glslPath -Force
            Write-Host "[Setup] Installed engine\tools\glslang.exe"
            Send-Report "ok" "Installed glslang.exe successfully"
        }
    }

    if ($WantZig) {
        $zigExe = Join-Path $ToolsDir "zig\zig.exe"
        $inPath = Get-Command "zig" -ErrorAction SilentlyContinue
        if ((Test-Path $zigExe) -or $inPath) {
            Write-Host "[Setup] Zig C++ already available."
        } else {
            Send-Report "info" "Downloading portable Zig C++ (x86_64-windows)"
            $urls = @()
            $chosenVer = "0.14.0"
            try {
                Write-Host "[Setup] Fetching official Zig release index..."
                $idxJsonPath = Join-Path $TmpDir "zig_index.json"
                if (Download-FileFast "https://ziglang.org/download/index.json" $idxJsonPath) {
                    $idx = Get-Content $idxJsonPath -Raw | ConvertFrom-Json
                    $stableKeys = $idx.PSObject.Properties.Name | Where-Object { $_ -match '^\d+\.\d+\.\d+$' }
                    $latestVer = ($stableKeys | Sort-Object { [Version]$_ } -Descending | Select-Object -First 1)
                    if ($latestVer) {
                        $winEntry = $idx.$latestVer.'x86_64-windows'
                        if ($winEntry -and $winEntry.tarball) {
                            $urls += $winEntry.tarball
                            $chosenVer = $latestVer
                        }
                    }
                }
            } catch {
                Write-Host "[Setup] Zig index.json lookup failed, using direct fallback URLs..."
            }
            # Direct verified fallbacks if index.json fails or latest download errors
            $urls += "https://ziglang.org/download/0.14.0/zig-windows-x86_64-0.14.0.zip"
            $urls += "https://ziglang.org/download/0.15.2/zig-x86_64-windows-0.15.2.zip"

            $zip = Join-Path $TmpDir "zig.zip"
            $ext = Join-Path $TmpDir "zig_ext"
            $ok = $false
            foreach ($u in $urls) {
                Write-Host "[Setup] Downloading Zig ($chosenVer)..."
                if (Download-FileFast $u $zip) { $ok = $true; break }
            }
            if (-not $ok) { throw "Failed to download portable Zig from all URLs." }
            Write-Host "[Setup] Extracting Zig (fast tar.exe)..."
            Extract-ZipFast $zip $ext
            $found = Get-ChildItem -Path $ext -Recurse -Filter "zig.exe" | Select-Object -First 1
            if (-not $found) { throw "zig.exe not found inside downloaded archive." }
            $destDir = Join-Path $ToolsDir "zig"
            if (Test-Path $destDir) { Remove-Item $destDir -Recurse -Force }
            Move-Item $found.Directory.FullName -Destination $destDir -Force
            $verOut = & $zigExe version 2>&1
            Write-Host "[Setup] Installed portable Zig $verOut to engine\tools\zig\zig.exe"
            Send-Report "ok" "Installed portable Zig $verOut"
        }
    }

    Remove-Item $TmpDir -Recurse -Force -ErrorAction SilentlyContinue
    Write-Host "[Setup] Toolchain ready!"
    exit 0
} catch {
    $errMsg = $_.Exception.Message
    Write-Host "[Setup] ERROR: $errMsg"
    Send-Report "error" "Toolchain setup failed" $errMsg
    exit 1
}
