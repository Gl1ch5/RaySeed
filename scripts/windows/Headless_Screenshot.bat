@echo off
title RaySeed - Headless Screenshot (1280x720)
cd /d "%~dp0..\.."
set "SCENE=%~1"
if "%SCENE%"=="" set "SCENE=project/prototype_showcase/scene.json"
engine\bin\RaySeed.exe --headless --width 1280 --height 720 --frames 8 --scene "%SCENE%" --out dist\screenshot.bmp
echo.
echo Saved: dist\screenshot.bmp
pause
