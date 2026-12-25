@echo off
setlocal
cd /d "%~dp0"
powershell -NoProfile -ExecutionPolicy Bypass -File "engine\tools\export_game.ps1" %*
exit /b %errorlevel%
