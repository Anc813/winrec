@echo off
powershell.exe -ExecutionPolicy Bypass -File "%~dp0scripts\do_release.ps1"
if %ERRORLEVEL% NEQ 0 (
    echo.
    echo Release script failed!
    exit /b %ERRORLEVEL%
)
