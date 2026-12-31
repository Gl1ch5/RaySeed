@echo off
title RaySeed - Universal Showcase
cd /d "%~dp0..\.."
engine\bin\RaySeed.exe "project/universal_showcase/scene.json" %*
pause
