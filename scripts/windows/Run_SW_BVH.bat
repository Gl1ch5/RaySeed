@echo off
title RaySeed - Software BVH Mode
cd /d "%~dp0..\.."
set "SCENE=%~1"
if "%SCENE%"=="" set "SCENE=project/prototype_showcase/scene.json"
engine\bin\RaySeed.exe "%SCENE%" --sw
pause
