@echo off
title RaySeed - Prototype Showcase
cd /d "%~dp0..\.."
engine\bin\RaySeed.exe "project/prototype_showcase/scene.json" %*
pause
