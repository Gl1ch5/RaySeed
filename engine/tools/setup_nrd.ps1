param(
    [switch]$FromSource,
    [switch]$Force,
    [string]$Generator = "",
    [string]$ReleaseUrl = "https://github.com/Gl1ch5/RaySeed/releases/download/nightly-experimental/NRD-4.18.1-win64.zip",
    [string]$PackageZip = ""
)
$ErrorActionPreference = "Stop"

$RootDir = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$NrdDir  = Join-Path $RootDir "engine\external\nrd"
$BinDir  = Join-Path $RootDir "engine\bin"
New-Item -ItemType Directory -Force -Path (Join-Path $RootDir "engine\external") | Out-Null
New-Item -ItemType Directory -Force -Path $BinDir | Out-Null

function Copy-NrdDllToBin {
    $DllCandidates = @(
        (Join-Path $NrdDir "_Bin\Release\NRD.dll"),
        (Join-Path $NrdDir "build\Release\NRD.dll"),
        (Join-Path $NrdDir "build\NRD.dll"),
        (Join-Path $NrdDir "_Bin\NRD.dll")
    )
    foreach ($dll in $DllCandidates) {
        if (Test-Path $dll) {
            Copy-Item -Force $dll (Join-Path $BinDir "NRD.dll")
            Write-Host "[RaySeed NRD] Copied NRD.dll -> engine\bin\NRD.dll"
            return $true
        }
    }
    return $false
}

function Find-FirstExisting($candidates) {
    foreach ($c in $candidates) {
        if (Test-Path $c) { return $c }
    }
    return $null
}

if (-not $FromSource) {
    $AlreadyLib = Find-FirstExisting @(
        (Join-Path $NrdDir "_Bin\Release\NRD.lib"),
        (Join-Path $NrdDir "build\Release\NRD.lib"),
        (Join-Path $NrdDir "_Bin\NRD.lib")
    )
    $AlreadyHlsli = Find-FirstExisting @(
        (Join-Path $NrdDir "Shaders\NRD.hlsli"),
        (Join-Path $NrdDir "Shaders\Include\NRD.hlsli")
    )
    $AlreadyCfg = Find-FirstExisting @(
        (Join-Path $NrdDir "Shaders\NRDConfig.hlsli"),
        (Join-Path $NrdDir "build\Shaders\NRDConfig.hlsli"),
        (Join-Path $NrdDir "build\NRDConfig.hlsli"),
        (Join-Path $NrdDir "Shaders\Include\NRDConfig.hlsli")
    )
    if (-not $Force -and $AlreadyLib -and $AlreadyHlsli -and $AlreadyCfg -and (Test-Path (Join-Path $NrdDir "Include\NRD.h"))) {
        Write-Host "[RaySeed NRD] Prebuilt NRD 4.18.1 already installed at $NrdDir"
        [void](Copy-NrdDllToBin)
        exit 0
    }

    Write-Host "[RaySeed NRD] Downloading prebuilt NVIDIA NRD 4.18.1 (win64)..."
    Write-Host "[RaySeed NRD] Source: $ReleaseUrl"
    $TmpDir = Join-Path $RootDir "engine\tools\_download_tmp"
    New-Item -ItemType Directory -Force -Path $TmpDir | Out-Null
    $ZipPath = Join-Path $TmpDir "NRD-4.18.1-win64.zip"

    try {
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        Invoke-WebRequest -Uri $ReleaseUrl -OutFile $ZipPath -UseBasicParsing
    } catch {
        Write-Host "[RaySeed NRD] ERROR: Failed to download prebuilt NRD from $ReleaseUrl" -ForegroundColor Red
        Write-Host "[RaySeed NRD] Details: $($_.Exception.Message)" -ForegroundColor Red
        Write-Host "[RaySeed NRD] You can build locally from source instead: engine\tools\setup_nrd.ps1 -FromSource"
        exit 1
    }

    if (Test-Path $NrdDir) {
        Remove-Item -Recurse -Force $NrdDir
    }
    New-Item -ItemType Directory -Force -Path $NrdDir | Out-Null
    Expand-Archive -Path $ZipPath -DestinationPath $NrdDir -Force
    Remove-Item -Force $ZipPath -ErrorAction SilentlyContinue

    if (-not (Copy-NrdDllToBin)) {
        Write-Error "[RaySeed NRD] Extracted archive did not contain NRD.dll."
        exit 1
    }
    if (-not (Test-Path (Join-Path $NrdDir "Include\NRD.h"))) {
        Write-Error "[RaySeed NRD] Extracted archive did not contain Include\NRD.h."
        exit 1
    }
    Write-Host "[RaySeed NRD] Prebuilt NRD 4.18.1 installed! Run Build.bat --nrd (or Build.bat)."
    exit 0
}

Write-Host "[RaySeed NRD] Building NVIDIA Real-Time Denoisers (NRD 4.18.1) from source for Windows..."

if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
    Write-Error "[RaySeed NRD] git not found in PATH."
    exit 1
}
if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    Write-Error "[RaySeed NRD] cmake not found in PATH. Install CMake 3.20+ first."
    exit 1
}
if (-not (Get-Command dxc -ErrorAction SilentlyContinue)) {
    Write-Host "[RaySeed NRD] ERROR: DirectX Shader Compiler (dxc.exe) not found in PATH." -ForegroundColor Red
    Write-Host "[RaySeed NRD] NRD requires dxc to compile embedded SPIR-V shaders (-DNRD_EMBEDS_SPIRV_SHADERS=ON -DNRD_SUPPORTS_QUAD_INTRINSICS=OFF)."
    Write-Host "[RaySeed NRD] Install the Vulkan SDK (includes dxc.exe) or DirectXShaderCompiler and add it to PATH."
    exit 1
}

# Pinned to NVIDIA NRD 4.18.1 commit (latest tag on upstream is v4.18.0)
$NrdCommit = "8f54396289a53da32c52e979c9d87ea596d25503"
if (-not (Test-Path (Join-Path $NrdDir ".git"))) {
    Write-Host "[RaySeed NRD] Cloning https://github.com/NVIDIA-RTX/NRD (4.18.1 @ $($NrdCommit.Substring(0,10))) -> $NrdDir ..."
    if (Test-Path $NrdDir) { Remove-Item -Recurse -Force $NrdDir }
    New-Item -ItemType Directory -Force -Path $NrdDir | Out-Null
    git -C "$NrdDir" init -q
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    git -C "$NrdDir" remote add origin https://github.com/NVIDIA-RTX/NRD.git
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    git -C "$NrdDir" fetch --depth 1 origin $NrdCommit
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    git -C "$NrdDir" checkout -q FETCH_HEAD
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    git -C "$NrdDir" submodule update --init --recursive --depth 1
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
} else {
    Write-Host "[RaySeed NRD] Existing checkout found at $NrdDir"
}

$BuildDir = Join-Path $NrdDir "build"
$DxcPath = (Get-Command dxc).Source -replace '\\', '/'
$CmakeArgs = @(
    "-S", $NrdDir,
    "-B", $BuildDir,
    "-DCMAKE_BUILD_TYPE=Release",
    "-DNRD_EMBEDS_SPIRV_SHADERS=ON",
    "-DNRD_SUPPORTS_QUAD_INTRINSICS=OFF",
    "-DNRD_EMBEDS_DXIL_SHADERS=OFF",
    "-DNRD_EMBEDS_DXBC_SHADERS=OFF",
    "-DSHADERMAKE_DXC_VK_PATH=$DxcPath"
)
if ($Generator) {
    $CmakeArgs += @("-G", $Generator)
}

cmake @CmakeArgs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

cmake --build "$BuildDir" --config Release --parallel
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

[void](Copy-NrdDllToBin)

if ($PackageZip) {
    $PkgOut = $PackageZip
    if (-not [System.IO.Path]::IsPathRooted($PkgOut)) {
        $PkgOut = Join-Path $RootDir $PkgOut
    }
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $PkgOut) | Out-Null
    $StageDir = Join-Path $RootDir "engine\tools\_download_tmp\nrd_pkg_stage"
    if (Test-Path $StageDir) { Remove-Item -Recurse -Force $StageDir }
    New-Item -ItemType Directory -Force -Path (Join-Path $StageDir "Include") | Out-Null
    New-Item -ItemType Directory -Force -Path (Join-Path $StageDir "Shaders") | Out-Null
    New-Item -ItemType Directory -Force -Path (Join-Path $StageDir "_Bin\Release") | Out-Null

    Copy-Item -Recurse -Force (Join-Path $NrdDir "Include\*") (Join-Path $StageDir "Include\")

    $HlsliSrc = Find-FirstExisting @(
        (Join-Path $NrdDir "Shaders\NRD.hlsli"),
        (Join-Path $NrdDir "Shaders\Include\NRD.hlsli")
    )
    if (-not $HlsliSrc) { Write-Error "[RaySeed NRD] Could not locate NRD.hlsli for packaging."; exit 1 }
    Copy-Item -Force $HlsliSrc (Join-Path $StageDir "Shaders\NRD.hlsli")

    $CfgSrc = Find-FirstExisting @(
        (Join-Path $NrdDir "Shaders\NRDConfig.hlsli"),
        (Join-Path $BuildDir "Shaders\NRDConfig.hlsli"),
        (Join-Path $BuildDir "NRDConfig.hlsli"),
        (Join-Path $NrdDir "Shaders\Include\NRDConfig.hlsli")
    )
    if (-not $CfgSrc) {
        $FoundCfg = Get-ChildItem -Path $NrdDir -Recurse -Filter "NRDConfig.hlsli" -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($FoundCfg) { $CfgSrc = $FoundCfg.FullName }
    }
    if (-not $CfgSrc) { Write-Error "[RaySeed NRD] Could not locate NRDConfig.hlsli for packaging."; exit 1 }
    Copy-Item -Force $CfgSrc (Join-Path $StageDir "Shaders\NRDConfig.hlsli")

    $LibSrc = Find-FirstExisting @(
        (Join-Path $NrdDir "_Bin\Release\NRD.lib"),
        (Join-Path $BuildDir "Release\NRD.lib"),
        (Join-Path $NrdDir "_Bin\NRD.lib")
    )
    $DllSrc = Find-FirstExisting @(
        (Join-Path $NrdDir "_Bin\Release\NRD.dll"),
        (Join-Path $BuildDir "Release\NRD.dll"),
        (Join-Path $NrdDir "_Bin\NRD.dll")
    )
    if (-not $LibSrc -or -not $DllSrc) {
        Write-Error "[RaySeed NRD] Could not locate NRD.lib / NRD.dll for packaging."
        exit 1
    }
    Copy-Item -Force $LibSrc (Join-Path $StageDir "_Bin\Release\NRD.lib")
    Copy-Item -Force $DllSrc (Join-Path $StageDir "_Bin\Release\NRD.dll")

    if (Test-Path (Join-Path $NrdDir "LICENSE")) {
        Copy-Item -Force (Join-Path $NrdDir "LICENSE") (Join-Path $StageDir "LICENSE")
    }

    if (Test-Path $PkgOut) { Remove-Item -Force $PkgOut }
    Compress-Archive -Path (Join-Path $StageDir "*") -DestinationPath $PkgOut -CompressionLevel Optimal
    Remove-Item -Recurse -Force $StageDir -ErrorAction SilentlyContinue
    Write-Host "[RaySeed NRD] Packaged prebuilt SDK -> $PkgOut"
}

Write-Host "[RaySeed NRD] Build complete! Run Build.bat --nrd (or Build.bat to auto-detect NRD)."
