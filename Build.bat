@echo off
setlocal EnableDelayedExpansion
cd /d "%~dp0"
if not exist "engine\build\obj" mkdir "engine\build\obj"
if not exist "engine\bin" mkdir "engine\bin"

:: 0. Build PBR texture pack if missing (optional; clean warning if Python/Pillow unavailable)
if not exist "engine\assets\pbr\pbr_pack.bin" (
    where python >nul 2>nul
    if not errorlevel 1 (
        echo [RaySeed] Building engine\assets\pbr\pbr_pack.bin...
        python "engine\assets\pbr\build_pbr_pack.py" || echo [RaySeed] WARNING: pbr_pack.bin build skipped ^(install Pillow or run build_pbr_pack.py manually^).
    ) else (
        echo [RaySeed] WARNING: engine\assets\pbr\pbr_pack.bin missing and Python not found - using procedural fallback.
    )
)

:: 0.5 Optional NVIDIA NRD detection (auto-enabled if present in engine\external\nrd; --nrd auto-downloads prebuilt SDK)
set "WANT_NRD=0"
if /i "%~1"=="--nrd" set "WANT_NRD=1"
set "NRD_LIB="
if exist "engine\external\nrd\_Bin\Release\NRD.lib" set "NRD_LIB=engine\external\nrd\_Bin\Release\NRD.lib"
if not defined NRD_LIB if exist "engine\external\nrd\build\Release\NRD.lib" set "NRD_LIB=engine\external\nrd\build\Release\NRD.lib"
if not defined NRD_LIB if exist "engine\external\nrd\_Bin\NRD.lib" set "NRD_LIB=engine\external\nrd\_Bin\NRD.lib"
if "%WANT_NRD%"=="1" if not defined NRD_LIB (
    echo [RaySeed] --nrd requested and NRD not found locally - downloading prebuilt NRD 4.18.1...
    powershell -NoProfile -ExecutionPolicy Bypass -File "engine\tools\setup_nrd.ps1"
    if exist "engine\external\nrd\_Bin\Release\NRD.lib" set "NRD_LIB=engine\external\nrd\_Bin\Release\NRD.lib"
    if not defined NRD_LIB if exist "engine\external\nrd\build\Release\NRD.lib" set "NRD_LIB=engine\external\nrd\build\Release\NRD.lib"
    if not defined NRD_LIB if exist "engine\external\nrd\_Bin\NRD.lib" set "NRD_LIB=engine\external\nrd\_Bin\NRD.lib"
)
set "NRD_DEFS="
set "NRD_INCS="
set "NRD_LINK="
if defined NRD_LIB if exist "engine\external\nrd\Include\NRD.h" (
    echo [RaySeed] Enabling NVIDIA NRD ^(!NRD_LIB!^)
    set "NRD_DEFS=-DRAYSEED_ENABLE_NRD"
    set "NRD_INCS=-Iengine/external/nrd/Include"
    set "NRD_LINK=!NRD_LIB!"
    if not exist "engine\bin\NRD.dll" (
        if exist "engine\external\nrd\_Bin\Release\NRD.dll" copy /y "engine\external\nrd\_Bin\Release\NRD.dll" "engine\bin\NRD.dll" >nul
        if not exist "engine\bin\NRD.dll" if exist "engine\external\nrd\build\Release\NRD.dll" copy /y "engine\external\nrd\build\Release\NRD.dll" "engine\bin\NRD.dll" >nul
    )
)
if "%WANT_NRD%"=="1" if not defined NRD_LIB (
    echo [RaySeed] WARNING: --nrd requested but NRD.lib still not found. Continuing with built-in SVGF fallback.
)

:: 1. Scan addons + compile shaders (auto-downloads glslang.exe if missing; uses NRD.hlsli if present)
if "%RAYSEED_TELEMETRY%"=="1" powershell -NoProfile -ExecutionPolicy Bypass -File "engine\tools\report_event.ps1" -Stage "build" -Status "info" -Message "Build.bat started"
call engine\Build_Shaders.bat || (
    if "%RAYSEED_TELEMETRY%"=="1" powershell -NoProfile -ExecutionPolicy Bypass -File "engine\tools\report_event.ps1" -Stage "shader" -Status "error" -Message "Build_Shaders.bat failed"
    exit /b 1
)

:: 2. Find C++ compiler: local Zig -> PATH Zig -> MSVC 2022 -> auto-download portable Zig!
set "ZIG=engine\tools\zig\zig.exe"
if exist "%ZIG%" goto :use_zig
where zig >nul 2>nul
if not errorlevel 1 (
    set "ZIG=zig"
    goto :use_zig
)

set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if exist "%VCVARS%" goto :use_msvc

echo [RaySeed] No C++ compiler found - auto-downloading portable Zig C++...
powershell -NoProfile -ExecutionPolicy Bypass -File "engine\tools\setup_toolchain.ps1" -WantZig || (
    set "FAIL_MSG=setup_toolchain.ps1 -WantZig failed"
    goto :build_fail
)
set "ZIG=engine\tools\zig\zig.exe"
if exist "%ZIG%" goto :use_zig
echo [RaySeed] ERROR: Failed to locate Zig after setup.
set "FAIL_MSG=Failed to locate Zig after setup"
goto :build_fail

:use_zig
echo [RaySeed] Using Zig C++: %ZIG%
set "DEFS=-std=c++17 -O2 -DNDEBUG -DNOMINMAX -DRAYSEED_ENABLE_STREAMLINE -DIMGUI_IMPL_VULKAN_NO_PROTOTYPES -DVK_USE_PLATFORM_WIN32_KHR -D_CRT_SECURE_NO_WARNINGS %NRD_DEFS%"
set "INCS=-Iengine/src -Iengine/include -Iengine/external -Iengine/external/vulkan_include -Iengine/external/imgui -Iengine/external/streamline/include %NRD_INCS%"
for %%f in (imgui imgui_draw imgui_tables imgui_widgets) do (
    if not exist "engine\build\obj\%%f.o" (
        echo   [ImGui cache] %%f.cpp
        "%ZIG%" c++ %DEFS% %INCS% -c "engine/external/imgui/%%f.cpp" -o "engine/build/obj/%%f.o" || (
            set "FAIL_MSG=Zig C++ compile failed: %%f.cpp"
            goto :build_fail
        )
    )
)
for %%f in (imgui_impl_win32 imgui_impl_vulkan) do (
    if not exist "engine\build\obj\%%f.o" (
        echo   [ImGui cache] backends/%%f.cpp
        "%ZIG%" c++ %DEFS% %INCS% -c "engine/external/imgui/backends/%%f.cpp" -o "engine/build/obj/%%f.o" || (
            set "FAIL_MSG=Zig C++ compile failed: backends/%%f.cpp"
            goto :build_fail
        )
    )
)
set "ADDON_OBJS="
if exist "engine\build\addons_sources.txt" (
    for /f "usebackq tokens=1,2 delims=|" %%a in ("engine\build\addons_sources.txt") do (
        set "AID=%%a"
        set "ASRC=%%b"
        for %%n in ("%%b") do set "ASTEM=%%~nn"
        if not exist "engine\build\addons\!AID!" mkdir "engine\build\addons\!AID!"
        set "AOBJ=engine/build/addons/!AID!/!ASTEM!.o"
        echo   [Addon] !AID!/!ASTEM!.cpp
        "%ZIG%" c++ %DEFS% -Iengine/include -Iengine/external/vulkan_include -c "!ASRC!" -o "!AOBJ!" || (
            set "FAIL_MSG=Zig C++ addon compile failed: !AID!/!ASTEM!.cpp"
            goto :build_fail
        )
        set "ADDON_OBJS=!ADDON_OBJS! !AOBJ!"
    )
)
echo   [Build] engine/src/main.cpp -^> engine/bin/RaySeed.exe
"%ZIG%" c++ %DEFS% %INCS% -c "engine/src/main.cpp" -o "engine/build/obj/main.o" || (
    set "FAIL_MSG=Zig C++ compile failed: engine/src/main.cpp"
    goto :build_fail
)
"%ZIG%" c++ -O2 engine/build/obj/main.o !ADDON_OBJS! engine/build/obj/imgui.o engine/build/obj/imgui_draw.o engine/build/obj/imgui_tables.o engine/build/obj/imgui_widgets.o engine/build/obj/imgui_impl_win32.o engine/build/obj/imgui_impl_vulkan.o -o engine/bin/RaySeed.exe %NRD_LINK% -luser32 -lgdi32 -lws2_32 -ladvapi32 -lole32 -lshell32 -limm32 -ldwmapi || (
    set "FAIL_MSG=Zig C++ link failed: engine/bin/RaySeed.exe"
    goto :build_fail
)
if "%RAYSEED_TELEMETRY%"=="1" powershell -NoProfile -ExecutionPolicy Bypass -File "engine\tools\report_event.ps1" -Stage "build" -Status "ok" -Message "Build complete - Zig C++"
echo [RaySeed] Build complete - Zig C++
exit /b 0

:use_msvc
echo [RaySeed] Using MSVC 2022 BuildTools...
call "%VCVARS%" >nul || (
    set "FAIL_MSG=MSVC vcvars64.bat failed"
    goto :build_fail
)
set "DEFS=/std:c++17 /O2 /EHsc /MD /DNDEBUG /DNOMINMAX /DRAYSEED_ENABLE_STREAMLINE /DIMGUI_IMPL_VULKAN_NO_PROTOTYPES /DVK_USE_PLATFORM_WIN32_KHR /D_CRT_SECURE_NO_WARNINGS /utf-8 %NRD_DEFS%"
set "INCS=/Iengine\src /Iengine\include /Iengine\external /Iengine\external\vulkan_include /Iengine\external\imgui /Iengine\external\streamline\include %NRD_INCS%"
for %%f in (imgui imgui_draw imgui_tables imgui_widgets) do (
    if not exist "engine\build\obj\%%f.obj" (
        echo   [ImGui cache] %%f.cpp
        cl /nologo %DEFS% %INCS% /c "engine\external\imgui\%%f.cpp" /Fo:"engine\build\obj\%%f.obj" || (
            set "FAIL_MSG=MSVC compile failed: %%f.cpp"
            goto :build_fail
        )
    )
)
for %%f in (imgui_impl_win32 imgui_impl_vulkan) do (
    if not exist "engine\build\obj\%%f.obj" (
        echo   [ImGui cache] backends\%%f.cpp
        cl /nologo %DEFS% %INCS% /c "engine\external\imgui\backends\%%f.cpp" /Fo:"engine\build\obj\%%f.obj" || (
            set "FAIL_MSG=MSVC compile failed: backends/%%f.cpp"
            goto :build_fail
        )
    )
)
set "ADDON_OBJS="
if exist "engine\build\addons_sources.txt" (
    for /f "usebackq tokens=1,2 delims=|" %%a in ("engine\build\addons_sources.txt") do (
        set "AID=%%a"
        set "ASRC=%%b"
        for %%n in ("%%b") do set "ASTEM=%%~nn"
        if not exist "engine\build\addons\!AID!" mkdir "engine\build\addons\!AID!"
        set "AOBJ=engine\build\addons\!AID!\!ASTEM!.obj"
        echo   [Addon] !AID!\!ASTEM!.cpp
        cl /nologo %DEFS% /Iengine\include /Iengine\external\vulkan_include /c "!ASRC!" /Fo:"!AOBJ!" || (
            set "FAIL_MSG=MSVC addon compile failed: !AID!/!ASTEM!.cpp"
            goto :build_fail
        )
        set "ADDON_OBJS=!ADDON_OBJS! "!AOBJ!""
    )
)
echo   [Build] engine\src\main.cpp -^> engine\bin\RaySeed.exe
cl /nologo %DEFS% %INCS% /c "engine\src\main.cpp" /Fo:"engine\build\obj\main.obj" || (
    set "FAIL_MSG=MSVC compile failed: engine/src/main.cpp"
    goto :build_fail
)
link /nologo /OUT:engine\bin\RaySeed.exe /SUBSYSTEM:CONSOLE engine\build\obj\main.obj !ADDON_OBJS! engine\build\obj\imgui.obj engine\build\obj\imgui_draw.obj engine\build\obj\imgui_tables.obj engine\build\obj\imgui_widgets.obj engine\build\obj\imgui_impl_win32.obj engine\build\obj\imgui_impl_vulkan.obj %NRD_LINK% user32.lib gdi32.lib ws2_32.lib advapi32.lib ole32.lib shell32.lib imm32.lib dwmapi.lib || (
    set "FAIL_MSG=MSVC link failed: engine/bin/RaySeed.exe"
    goto :build_fail
)
if "%RAYSEED_TELEMETRY%"=="1" powershell -NoProfile -ExecutionPolicy Bypass -File "engine\tools\report_event.ps1" -Stage "build" -Status "ok" -Message "Build complete - MSVC"
echo [RaySeed] Build complete - MSVC
exit /b 0

:build_fail
if "%RAYSEED_TELEMETRY%"=="1" powershell -NoProfile -ExecutionPolicy Bypass -File "engine\tools\report_event.ps1" -Stage "build" -Status "error" -Message "%FAIL_MSG%"
exit /b 1
