@echo off
title RaySeed - NVIDIA NRD REBLUR
cd /d "%~dp0..\.."
set "SCENE=%~1"
if "%SCENE%"=="" set "SCENE=project/prototype_showcase/scene.json"
engine\bin\RaySeed.exe "%SCENE%" --reconstruct nrd_reblur
pause
