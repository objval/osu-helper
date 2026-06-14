@echo off
setlocal

set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat"
if not exist "%VCVARS%" (
    echo ERROR: vcvarsall.bat not found
    exit /b 1
)

call "%VCVARS%" x64 >nul 2>&1

echo [*] Building...

REM /O2        — optimize for speed
REM /GL        — whole program optimization
REM /MT        — static CRT (no MSVCRT dependency)
REM /GS-       — disable security cookies (smaller binary, removes cookie strings)
REM /DNDEBUG   — no debug assertions
REM /wd4244    — suppress wchar->char truncation warning
cl.exe /std:c++20 /O2 /GL /EHsc /MT /GS- /W3 /wd4244 /DNDEBUG /Fe:AppHelper.exe ^
    /I src ^
    src\main.cpp ^
    /link /LTCG user32.lib kernel32.lib advapi32.lib shlwapi.lib shell32.lib ole32.lib ^
    /SUBSYSTEM:CONSOLE /OPT:REF /OPT:ICF

if %ERRORLEVEL% neq 0 (
    echo [-] Build FAILED
    exit /b 1
)

del /q *.obj 2>nul
del /q *.pdb 2>nul

for %%A in (AppHelper.exe) do echo [+] Built: AppHelper.exe (%%~zA bytes)
