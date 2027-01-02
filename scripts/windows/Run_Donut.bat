@echo off
setlocal
cd /d "%~dp0"
set "RAYSEED_NO_TELEMETRY=1"
if exist "RaySeedDonut.exe" (
    RaySeedDonut.exe %*
) else if exist "build-donut\RaySeedDonut.exe" (
    build-donut\RaySeedDonut.exe %*
) else (
    echo [RaySeed] RaySeedDonut.exe not found. Run scripts\windows\Build_Donut.bat first.
    pause
    exit /b 1
)
endlocal
