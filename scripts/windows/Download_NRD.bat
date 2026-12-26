@echo off
title RaySeed - Download Prebuilt NVIDIA NRD 4.18.1
cd /d "%~dp0..\.."
powershell -NoProfile -ExecutionPolicy Bypass -File "engine\tools\setup_nrd.ps1" %*
echo.
echo Done. Run scripts\Build_with_NRD.bat if you want to recompile RaySeed.exe locally.
pause
