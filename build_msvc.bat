@echo off
REM ============================================================
REM  Delta Force ESP - MSVC manual build script (no CMake)
REM ============================================================
setlocal

call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1

cd /d "%~dp0"
if not exist bin mkdir bin
if not exist bin\obj mkdir bin\obj

echo [build] compiling...

cl /std:c++17 /EHsc /O2 /DNDEBUG /DUNICODE /D_UNICODE /utf-8 ^
   /Isrc /Iexternal\imgui /Iexternal\imgui\backends ^
   src\main.cpp ^
   external\imgui\imgui.cpp ^
   external\imgui\imgui_draw.cpp ^
   external\imgui\imgui_tables.cpp ^
   external\imgui\imgui_widgets.cpp ^
   external\imgui\imgui_demo.cpp ^
   external\imgui\backends\imgui_impl_win32.cpp ^
   external\imgui\backends\imgui_impl_dx11.cpp ^
   /Fe:bin\DeltaForceESP.exe ^
   /Fo:bin\obj\ ^
   /link d3d11.lib dxgi.lib dwmapi.lib shlwapi.lib user32.lib gdi32.lib ole32.lib

if %errorlevel% neq 0 (
    echo [build] FAILED
    exit /b %errorlevel%
)

echo [build] OK: bin\DeltaForceESP.exe
if not exist bin\config mkdir bin\config
copy /y config\offsets.ini bin\config\ >nul

endlocal