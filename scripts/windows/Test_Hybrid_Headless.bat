@echo off
title RaySeed - Hybrid RTX Headless Smoke Test
cd /d "%~dp0..\.."
set "RAYSEED_NO_TELEMETRY=1"
engine\bin\RaySeed.exe --headless --validation --pipeline hybrid --hybrid-gi psycho --hybrid-reflections on --hybrid-shadows on --hybrid-rtao on --reconstruct svgf --width 320 --height 180 --frames 8 --scene project/prototype_showcase/scene.json --out hybrid_headless_test.bmp
if errorlevel 1 (
    echo [HybridTest] FAILED!
    exit /b 1
)
echo [HybridTest] OK -> hybrid_headless_test.bmp
pause
