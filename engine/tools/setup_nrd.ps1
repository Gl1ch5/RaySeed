param(
    [string]$Generator = ""
)
$ErrorActionPreference = "Stop"

$RootDir = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$NrdDir  = Join-Path $RootDir "engine\external\nrd"

Write-Host "[RaySeed NRD] Setting up NVIDIA Real-Time Denoisers (NRD) for Windows..."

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

$NrdTag = "v4.18.1"
New-Item -ItemType Directory -Force -Path (Join-Path $RootDir "engine\external") | Out-Null
if (-not (Test-Path (Join-Path $NrdDir ".git"))) {
    Write-Host "[RaySeed NRD] Cloning https://github.com/NVIDIA-RTX/NRD ($NrdTag) -> $NrdDir ..."
    git clone --depth 1 --branch $NrdTag --recursive https://github.com/NVIDIA-RTX/NRD.git "$NrdDir"
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
} else {
    Write-Host "[RaySeed NRD] Existing checkout found at $NrdDir"
}

$BuildDir = Join-Path $NrdDir "build"
$CmakeArgs = @(
    "-S", $NrdDir,
    "-B", $BuildDir,
    "-DCMAKE_BUILD_TYPE=Release",
    "-DNRD_EMBEDS_SPIRV_SHADERS=ON",
    "-DNRD_SUPPORTS_QUAD_INTRINSICS=OFF",
    "-DNRD_EMBEDS_DXIL_SHADERS=OFF",
    "-DNRD_EMBEDS_DXBC_SHADERS=OFF"
)
if ($Generator) {
    $CmakeArgs += @("-G", $Generator)
}

cmake @CmakeArgs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

cmake --build "$BuildDir" --config Release --parallel
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# Copy NRD.dll into engine\bin if built
$DllCandidates = @(
    (Join-Path $NrdDir "_Bin\Release\NRD.dll"),
    (Join-Path $BuildDir "Release\NRD.dll"),
    (Join-Path $BuildDir "NRD.dll")
)
foreach ($dll in $DllCandidates) {
    if (Test-Path $dll) {
        Copy-Item -Force $dll (Join-Path $RootDir "engine\bin\NRD.dll")
        Write-Host "[RaySeed NRD] Copied NRD.dll -> engine\bin\NRD.dll"
        break
    }
}

Write-Host "[RaySeed NRD] Build complete! Run Build.bat --nrd (or Build.bat to auto-detect NRD)."
