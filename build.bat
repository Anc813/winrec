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

REM --- Тюнинг компилятора (CFLAGS) ---
REM /O1 - Оптимизация по размеру бинарника
REM /GS- - Отключает проверку переполнения буфера (экономит байты, убирает зависимость от CRT)
REM /Oi- - Отключает intrinsic-функции CRT (чтобы генерировались вызовы к нашим memset/memcpy)
REM /Gs9999999 - Отключаем генерацию __chkstk (стек-пробка для >4КБ). Мы контролируем размер стека.
set CFLAGS=/nologo /W3 /O1 /GS- /Oi- /Gs9999999 /std:c11 /experimental:c11atomics /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DCOBJMACROS /DINITGUID

REM --- Тюнинг линковщика (LFLAGS) ---
REM /NODEFAULTLIB - Полностью отключаем стандартную CRT (никаких CMT/MD)
REM Точка входа: наша wWinMainCRTStartup (определена в winrec.c)
REM   Линковщик сам находит её как стандартную Unicode GUI-точку входа
REM /OPT:REF - Выбрасываем абсолютно все неиспользуемые функции и секции
REM /OPT:ICF - Схлопываем одинаковые куски кода в один
REM /ALIGN:512 - Уменьшаем «воздух» (выравнивание секций PE-файла) до 512 байт
set LFLAGS=/link /NODEFAULTLIB /OPT:REF /OPT:ICF /ALIGN:512

REM shlwapi.lib нужен для wnsprintfW и StrRChrW
REM uuid.lib нужен для GUID-ов (IID_IUnknown, CLSID_CResamplerMediaObject и т.д.)
set LIBS=ole32.lib oleaut32.lib mf.lib mfplat.lib mfuuid.lib mfreadwrite.lib advapi32.lib kernel32.lib user32.lib shell32.lib avrt.lib Synchronization.lib wmcodecdspuuid.lib onecore.lib shlwapi.lib uuid.lib

echo Building resources...
rc.exe winrec.rc
if %ERRORLEVEL% neq 0 (
    echo Resource compilation failed!
    exit /b 1
)

echo Building winrec (Super Optimized, CRT-free)...
cl %CFLAGS% winrec.c winrec.res /Fewinrec.exe %LIBS% %LFLAGS%
if %ERRORLEVEL% neq 0 (
    echo Build failed!
    exit /b 1
)

echo Compiling shaders...
if not exist shaders mkdir shaders
for %%P in (ResizePassH ResizePassV ResizeLinearPassH ResizeLinearPassV ConvertSinglePass ConvertPass1 ConvertPass2) do (
    fxc.exe /nologo /O3 /Qstrip_reflect /Qstrip_debug /Qstrip_priv /WX /Ges /T cs_5_0 /E %%P /Fo shaders\%%P.dxbc winrecs_shaders.hlsl || exit /b 1
    fxc.exe /nologo /compress /Vn %%PShaderBytes /Fo shaders\%%P.dcs /Fh shaders\%%P.h shaders\%%P.dxbc || exit /b 1
)

echo Building winrecs (Screen + Audio)...
set WINRECS_LIBS=dxgi.lib d3d11.lib dwmapi.lib d3dcompiler.lib evr.lib strmiids.lib ksuser.lib mmdevapi.lib wmcodecdspuuid.lib uxtheme.lib OneCore.lib CoreMessaging.lib
cl %CFLAGS% winrecs.c winrec.res /Fewinrecs.exe %LIBS% %WINRECS_LIBS% %LFLAGS%
if %ERRORLEVEL% neq 0 (
    echo Build failed!
    exit /b 1
)

echo Build successful: winrec.exe, winrecs.exe
