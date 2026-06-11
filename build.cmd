@echo off
setlocal

REM Check for Visual Studio environment
where cl >nul 2>nul
if %ERRORLEVEL% neq 0 (
    echo Error: cl.exe not found. Please run this from a Visual Studio Developer Command Prompt.
    echo Or run: "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
    exit /b 1
)

set CFLAGS=/nologo /W3 /O2 /MT /std:c11 /experimental:c11atomics /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DCOBJMACROS /DINITGUID
set LIBS=ole32.lib oleaut32.lib mf.lib mfplat.lib mfuuid.lib mfreadwrite.lib advapi32.lib kernel32.lib user32.lib shell32.lib avrt.lib Synchronization.lib wmcodecdspuuid.lib onecore.lib

echo Building resources...
rc.exe winrec.rc
if %ERRORLEVEL% neq 0 (
    echo Resource compilation failed!
    exit /b 1
)

echo Building winrec...
cl %CFLAGS% winrec.c winrec.res /Fewinrec.exe %LIBS%
if %ERRORLEVEL% neq 0 (
    echo Build failed!
    exit /b 1
)

echo Build successful: winrec.exe
