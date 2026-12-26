@echo off
title RaySeed - NVIDIA NRD RELAX
cd /d "%~dp0..\.."
set "SCENE=%~1"
if "%SCENE%"=="" set "SCENE=project/prototype_showcase/scene.json"
engine\bin\RaySeed.exe "%SCENE%" --reconstruct nrd_relax
pause
