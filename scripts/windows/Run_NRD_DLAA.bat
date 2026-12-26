@echo off
setlocal
cd /d "%~dp0..\.."
if not exist "engine\bin\RaySeed.exe" (
    echo [RaySeed] engine\bin\RaySeed.exe not found. Run Build.bat first.
    pause
    exit /b 1
)
"engine\bin\RaySeed.exe" --reconstruct nrd_reblur --aa dlss_sr --aa-preset native %*
exit /b %errorlevel%
