@echo off
REM ============================================================
REM  Build DfReader.sys (kernel read driver) with MSVC + WDK
REM ============================================================
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1

set "WK=C:\Program Files (x86)\Windows Kits\10"
set "WDKVER=10.0.26100.0"

cd /d "%~dp0"

echo [driver] compiling DfReader.c ...
cl /c /nologo /W3 /Od /Zi /GS- /utf-8 /TP /D_AMD64_ ^
   /I "%WK%\Include\%WDKVER%\km" ^
   /I "%WK%\Include\%WDKVER%\shared" ^
   DfReader.c /Fo:DfReader.obj
if %errorlevel% neq 0 (
    echo [driver] COMPILE FAILED
    exit /b 1
)

echo [driver] linking DfReader.sys ...
set "KMLIB=%WK%\Lib\%WDKVER%\km\x64"
link /nologo /DRIVER /SUBSYSTEM:NATIVE /OSVERSION:5.02 /ENTRY:DriverEntry DfReader.obj /OUT:DfReader.sys /LIBPATH:"%KMLIB%" ntoskrnl.lib hal.lib
if %errorlevel% neq 0 (
    echo [driver] LINK FAILED
    exit /b 1
)

echo [driver] OK: DfReader.sys
dir DfReader.sys
endlocal