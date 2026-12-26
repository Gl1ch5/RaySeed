@echo off
title RaySeed - Rebuild Shaders
cd /d "%~dp0..\.."
call engine\Build_Shaders.bat
pause
