@echo off
REM ============================================================
REM  Build DfScan.exe (offset diagnostic tool) - console only
REM ============================================================
setlocal

call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1

cd /d "%~dp0"
if not exist bin mkdir bin
if not exist bin\obj mkdir bin\obj

echo [scan] compiling DfScan.cpp ...

cl /std:c++17 /EHsc /O2 /DNDEBUG /DUNICODE /D_UNICODE /utf-8 ^
   /Isrc ^
   src\DfScan.cpp ^
   /Fe:bin\DfScan.exe ^
   /Fo:bin\obj\ ^
   /link user32.lib

if %errorlevel% neq 0 (
    echo [scan] FAILED
    exit /b %errorlevel%
)

echo [scan] OK: bin\DfScan.exe
endlocal