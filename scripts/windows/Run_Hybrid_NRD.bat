@echo off
title RaySeed - Hybrid RTX (NRD ReBLUR + SIGMA)
cd /d "%~dp0..\.."
set "SCENE=%~1"
if "%SCENE%"=="" set "SCENE=project/prototype_showcase/scene.json"
engine\bin\RaySeed.exe "%SCENE%" --pipeline hybrid --hybrid-gi psycho --hybrid-reflections on --hybrid-shadows on --hybrid-rtao on --reconstruct nrd_reblur
pause
