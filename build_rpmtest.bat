@echo off
setlocal
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
cd /d "%~dp0"
if not exist bin mkdir bin
cl /std:c++17 /EHsc /O2 /DNDEBUG /DUNICODE /D_UNICODE /utf-8 /Isrc src\RpmTest.cpp /Fe:bin\RpmTest.exe /Fo:bin\obj\ /link psapi.lib user32.lib
if %errorlevel% neq 0 ( echo [rpmtest] FAILED & exit /b 1 )
echo [rpmtest] OK: bin\RpmTest.exe
endlocal