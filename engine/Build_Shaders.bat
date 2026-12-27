@echo off
setlocal
cd /d "%~dp0"

set "GLSL=tools\glslang.exe"
if exist "%GLSL%" goto :have_glslang

where glslang >nul 2>nul
if not errorlevel 1 (
    set "GLSL=glslang"
    goto :have_glslang
)
where glslangValidator >nul 2>nul
if not errorlevel 1 (
    set "GLSL=glslangValidator"
    goto :have_glslang
)

echo [RaySeed] glslang not found - auto-downloading from GitHub...
powershell -NoProfile -ExecutionPolicy Bypass -File "tools\setup_toolchain.ps1" -WantGlslang || exit /b 1
if exist "tools\glslang.exe" goto :have_glslang
echo [RaySeed] ERROR: Failed to locate tools\glslang.exe after setup.
exit /b 1

:have_glslang
powershell -NoProfile -ExecutionPolicy Bypass -File "tools\scan_addons.ps1" -RootDir ".." -Glslang "%GLSL%" || exit /b 1

set "NRD_GLSL_FLAGS="
set "NRD_HLSLI_DIR="
set "NRD_CFG_DIR="
if exist "external\nrd\Shaders\NRD.hlsli" set "NRD_HLSLI_DIR=external/nrd/Shaders"
if not defined NRD_HLSLI_DIR if exist "external\nrd\Shaders\Include\NRD.hlsli" set "NRD_HLSLI_DIR=external/nrd/Shaders/Include"
if exist "external\nrd\Shaders\NRDConfig.hlsli" set "NRD_CFG_DIR=external/nrd/Shaders"
if not defined NRD_CFG_DIR if exist "external\nrd\build\Shaders\NRDConfig.hlsli" set "NRD_CFG_DIR=external/nrd/build/Shaders"
if not defined NRD_CFG_DIR if exist "external\nrd\build\NRDConfig.hlsli" set "NRD_CFG_DIR=external/nrd/build"
if not defined NRD_CFG_DIR if exist "external\nrd\Shaders\Include\NRDConfig.hlsli" set "NRD_CFG_DIR=external/nrd/Shaders/Include"
if defined NRD_HLSLI_DIR if defined NRD_CFG_DIR (
    set "NRD_GLSL_FLAGS=-DRAYSEED_USE_NRD_HLSLI -I%NRD_HLSLI_DIR% -I%NRD_CFG_DIR%"
    echo [RaySeed] NRD_GLSL: ENABLED ^(%NRD_HLSLI_DIR%^)
) else (
    echo [RaySeed] NRD_GLSL: DISABLED ^(built-in GLSL fallback^)
)
if not exist "shaders\rt" mkdir "shaders\rt"
echo [RaySeed] Compiling SW-BVH + HW-RT shaders (%GLSL%)...
for %%s in (gbuffer.comp pathtrace.comp pt_denoise.comp nrd_composite.comp taa.comp auto_exposure.comp postprocess.comp latewarp.comp hybrid_gbuf_resolve.comp hybrid_ddgi_trace.comp hybrid_ddgi_update.comp hybrid_ddgi_border.comp hybrid_shadows.comp hybrid_rt_lighting.comp hybrid_denoise.comp hybrid_composite.comp) do (
    "%GLSL%" -V --target-env vulkan1.2 -Ishaders -Ibuild/hooks %NRD_GLSL_FLAGS% "shaders\%%s" -o "shaders\%%s.spv" || exit /b 1
    "%GLSL%" -V --target-env vulkan1.2 -DAETHER_USE_HW_RT -Ishaders -Ibuild/hooks %NRD_GLSL_FLAGS% "shaders\%%s" -o "shaders\rt\%%s.spv" || exit /b 1
)
echo [RaySeed] Shaders compiled OK - press F5 in-engine to hot-reload
