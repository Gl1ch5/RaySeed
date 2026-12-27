@echo off
title RaySeed - Hybrid RTX (SVGF Fallback)
cd /d "%~dp0..\.."
set "SCENE=%~1"
if "%SCENE%"=="" set "SCENE=project/prototype_showcase/scene.json"
engine\bin\RaySeed.exe "%SCENE%" --pipeline hybrid --hybrid-gi psycho --hybrid-reflections on --hybrid-shadows on --hybrid-rtao on --reconstruct svgf
pause
