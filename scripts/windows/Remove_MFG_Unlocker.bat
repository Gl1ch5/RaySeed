@echo off
setlocal
cd /d "%~dp0..\.."
powershell -NoProfile -ExecutionPolicy Bypass -File "engine\tools\setup_mfg_unlocker.ps1" -Uninstall %*
exit /b %errorlevel%
