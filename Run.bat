@echo off
title RaySeed
cd /d "%~dp0"
set "SCENE=%~1"
if "%SCENE%"=="" set "SCENE=project/noclip_starter/scene.json"
engine\bin\RaySeed.exe "%SCENE%"
pause
