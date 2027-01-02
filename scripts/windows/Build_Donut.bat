@echo off
setlocal
set "ROOT_DIR=%~dp0..\.."
set "RAYSEED_NO_TELEMETRY=1"
if "%RAYSEED_SDK_CACHE_DIR%"=="" set "RAYSEED_SDK_CACHE_DIR=%LOCALAPPDATA%\RaySeed\sdks"
set "BUILD_DIR=%ROOT_DIR%\build-donut"

if not exist "%RAYSEED_SDK_CACHE_DIR%\_NRD_SDK\Include\NRD.h" (
    powershell -ExecutionPolicy Bypass -File "%~dp0Setup_Donut_SDKs.ps1" -SdkDir "%RAYSEED_SDK_CACHE_DIR%"
    if errorlevel 1 exit /b 1
)

cmake -S "%ROOT_DIR%\engine\donut_core" -B "%BUILD_DIR%" -G Ninja ^
    -DCMAKE_BUILD_TYPE=Release ^
    -DRAYSEED_SDK_CACHE_DIR="%RAYSEED_SDK_CACHE_DIR%" ^
    -DDXC_PATH="%RAYSEED_SDK_CACHE_DIR%\dxc\bin\x64\dxc.exe" ^
    -DRAYSEED_WITH_STREAMLINE=ON
if errorlevel 1 exit /b 1

cmake --build "%BUILD_DIR%"
if errorlevel 1 exit /b 1

echo [RaySeed Donut] Built: %BUILD_DIR%\RaySeedDonut.exe
endlocal
