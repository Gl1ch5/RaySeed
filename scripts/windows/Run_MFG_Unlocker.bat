@echo off
cd /d "%~dp0..\.."
set "SCENE=%~1"
if "%SCENE%"=="" set "SCENE=project/noclip_starter/scene.json"
engine\bin\RaySeed.exe --mfg-unlocker --fg dlss_g --fg-mult 2 "%SCENE%"
pause
