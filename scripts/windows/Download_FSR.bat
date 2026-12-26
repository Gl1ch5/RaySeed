@echo off
setlocal
cd /d "%~dp0..\.."
powershell -NoProfile -ExecutionPolicy Bypass -File "engine\tools\setup_fsr.ps1" %*
exit /b %errorlevel%
