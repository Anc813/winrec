@echo off
setlocal

REM Check for Visual Studio environment
where cl >nul 2>nul
if %ERRORLEVEL% equ 0 goto build_env_ok

echo cl.exe not found in PATH. Attempting to locate Visual Studio...
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" set "VSWHERE=%ProgramFiles%\Microsoft Visual Studio\Installer\vswhere.exe"

if not exist "%VSWHERE%" (
    echo Error: vswhere.exe not found. Cannot auto-detect Visual Studio installation.
    echo Please run this from a Visual Studio Developer Command Prompt.
    exit /b 1
)

for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -property installationPath`) do (
    if exist "%%i\VC\Auxiliary\Build\vcvars64.bat" (
        echo Found VS installation: %%i
        call "%%i\VC\Auxiliary\Build\vcvars64.bat"
    ) else if exist "%%i\VC\Auxiliary\Build\vcvarsall.bat" (
        echo Found VS installation: %%i
        call "%%i\VC\Auxiliary\Build\vcvarsall.bat" x64
    )
)

where cl >nul 2>nul
if %ERRORLEVEL% neq 0 (
    echo Error: cl.exe not found even after trying to load Visual Studio environment.
    exit /b 1
)

:build_env_ok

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

echo Building winrecs...
set WINRECS_LIBS=dxgi.lib d3d11.lib dwmapi.lib d3dcompiler.lib evr.lib strmiids.lib ksuser.lib mmdevapi.lib wmcodecdspuuid.lib uxtheme.lib OneCore.lib CoreMessaging.lib
cl %CFLAGS% winrecs.c winrec.res /Fewinrecs.exe %LIBS% %WINRECS_LIBS%
if %ERRORLEVEL% neq 0 (
    echo Build failed!
    exit /b 1
)

echo Build successful: winrec.exe, winrecs.exe
