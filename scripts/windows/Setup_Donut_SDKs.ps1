param(
    [string]$SdkDir = (Join-Path $env:LOCALAPPDATA "RaySeed\sdks"),
    [switch]$WithStreamline
)
$ErrorActionPreference = "Stop"
New-Item -ItemType Directory -Force -Path $SdkDir | Out-Null

function Clone-IfMissing($url, $dest) {
    if (Test-Path (Join-Path $dest ".git")) {
        Write-Host "[Cache HIT] $dest"
        return
    }
    Write-Host "[Clone] $url -> $dest"
    git clone --depth 1 --recurse-submodules --shallow-submodules $url $dest
}

# 1. DXC (Windows SPIR-V enabled)
$DxcExe = Join-Path $SdkDir "dxc\bin\x64\dxc.exe"
if (-not (Test-Path $DxcExe)) {
    Write-Host "[Install] DirectXShaderCompiler (DXC Windows)"
    $rel = Invoke-RestMethod "https://api.github.com/repos/microsoft/DirectXShaderCompiler/releases/latest"
    $asset = $rel.assets | Where-Object { $_.name -like "dxc_*.zip" } | Select-Object -First 1
    $zip = Join-Path $SdkDir "dxc.zip"
    Invoke-WebRequest -Uri $asset.browser_download_url -OutFile $zip
    Expand-Archive -Force -Path $zip -DestinationPath (Join-Path $SdkDir "dxc")
    Remove-Item -Force $zip
} else {
    Write-Host "[Cache HIT] DXC"
}

# 2. Donut (+ NVRHI), RTXGI-DDGI, optional Streamline
Clone-IfMissing "https://github.com/NVIDIA-RTX/Donut.git" (Join-Path $SdkDir "Donut")
Clone-IfMissing "https://github.com/NVIDIAGameWorks/RTXGI-DDGI.git" (Join-Path $SdkDir "RTXGI-DDGI")
if ($WithStreamline) {
    Clone-IfMissing "https://github.com/NVIDIA-RTX/Streamline.git" (Join-Path $SdkDir "Streamline")
}

# 3. NRD + NRI (built once into _NRD_SDK & _NRI_SDK)
$NrdHeader = Join-Path $SdkDir "_NRD_SDK\Include\NRD.h"
if (-not (Test-Path $NrdHeader)) {
    Clone-IfMissing "https://github.com/NVIDIA-RTX/NRD.git" (Join-Path $SdkDir "NRD")
    $NrdSrc = Join-Path $SdkDir "NRD"
    $NrdBuild = Join-Path $NrdSrc "build"
    $CacheFlags = @()
    if (Get-Command sccache -ErrorAction SilentlyContinue) {
        $CacheFlags = @("-DCMAKE_C_COMPILER_LAUNCHER=sccache", "-DCMAKE_CXX_COMPILER_LAUNCHER=sccache")
    }
    cmake -S $NrdSrc -B $NrdBuild -G Ninja `
        -DCMAKE_BUILD_TYPE=Release `
        -DNRD_NRI=ON `
        -DNRD_EMBEDS_SPIRV_SHADERS=ON `
        -DSHADERMAKE_DXC_VK_PATH="$DxcExe" `
        @CacheFlags
    cmake --build $NrdBuild
    Push-Location $NrdSrc
    cmd /c "Scripts\Windows\3-PrepareSDK.bat"
    Pop-Location
    if (Test-Path (Join-Path $NrdSrc "_NRD_SDK")) {
        Copy-Item -Recurse -Force (Join-Path $NrdSrc "_NRD_SDK") (Join-Path $SdkDir "_NRD_SDK")
    }
    if (Test-Path (Join-Path $NrdSrc "_NRI_SDK")) {
        Copy-Item -Recurse -Force (Join-Path $NrdSrc "_NRI_SDK") (Join-Path $SdkDir "_NRI_SDK")
    }
} else {
    Write-Host "[Cache HIT] _NRD_SDK / _NRI_SDK"
}

Write-Host "[Done] All RaySeed Donut SDKs cached at: $SdkDir"
