@echo off
title RaySeed - Export Prototype Showcase
cd /d "%~dp0..\.."
call Export.bat project\prototype_showcase dist\PrototypeShowcase
pause
