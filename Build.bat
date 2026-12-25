@echo off
setlocal
cd /d "%~dp0"
if not exist "engine\build\obj" mkdir "engine\build\obj"
if not exist "engine\bin" mkdir "engine\bin"

:: 1. Compile shaders (auto-downloads glslang.exe if missing)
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
set "DEFS=-std=c++17 -O2 -DNDEBUG -DNOMINMAX -DIMGUI_IMPL_VULKAN_NO_PROTOTYPES -DVK_USE_PLATFORM_WIN32_KHR -D_CRT_SECURE_NO_WARNINGS"
set "INCS=-Iengine/src -Iengine/external/vulkan_include -Iengine/external/imgui -Iengine/external/streamline/include"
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
echo   [Build] engine/src/main.cpp -^> engine/bin/RaySeed.exe
"%ZIG%" c++ %DEFS% %INCS% -c "engine/src/main.cpp" -o "engine/build/obj/main.o" || (
    set "FAIL_MSG=Zig C++ compile failed: engine/src/main.cpp"
    goto :build_fail
)
"%ZIG%" c++ -O2 engine/build/obj/main.o engine/build/obj/imgui.o engine/build/obj/imgui_draw.o engine/build/obj/imgui_tables.o engine/build/obj/imgui_widgets.o engine/build/obj/imgui_impl_win32.o engine/build/obj/imgui_impl_vulkan.o -o engine/bin/RaySeed.exe -luser32 -lgdi32 -lws2_32 -ladvapi32 -lole32 -lshell32 -limm32 -ldwmapi || (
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
set "DEFS=/std:c++17 /O2 /EHsc /MD /DNDEBUG /DNOMINMAX /DIMGUI_IMPL_VULKAN_NO_PROTOTYPES /DVK_USE_PLATFORM_WIN32_KHR /D_CRT_SECURE_NO_WARNINGS /utf-8"
set "INCS=/Iengine\src /Iengine\external\vulkan_include /Iengine\external\imgui /Iengine\external\streamline\include"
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
echo   [Build] engine\src\main.cpp -^> engine\bin\RaySeed.exe
cl /nologo %DEFS% %INCS% /c "engine\src\main.cpp" /Fo:"engine\build\obj\main.obj" || (
    set "FAIL_MSG=MSVC compile failed: engine/src/main.cpp"
    goto :build_fail
)
link /nologo /OUT:engine\bin\RaySeed.exe /SUBSYSTEM:CONSOLE engine\build\obj\main.obj engine\build\obj\imgui.obj engine\build\obj\imgui_draw.obj engine\build\obj\imgui_tables.obj engine\build\obj\imgui_widgets.obj engine\build\obj\imgui_impl_win32.obj engine\build\obj\imgui_impl_vulkan.obj user32.lib gdi32.lib ws2_32.lib advapi32.lib ole32.lib shell32.lib imm32.lib dwmapi.lib || (
    set "FAIL_MSG=MSVC link failed: engine/bin/RaySeed.exe"
    goto :build_fail
)
if "%RAYSEED_TELEMETRY%"=="1" powershell -NoProfile -ExecutionPolicy Bypass -File "engine\tools\report_event.ps1" -Stage "build" -Status "ok" -Message "Build complete - MSVC"
echo [RaySeed] Build complete - MSVC
exit /b 0

:build_fail
if "%RAYSEED_TELEMETRY%"=="1" powershell -NoProfile -ExecutionPolicy Bypass -File "engine\tools\report_event.ps1" -Stage "build" -Status "error" -Message "%FAIL_MSG%"
exit /b 1
