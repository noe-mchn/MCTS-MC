@echo off
setlocal
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0scripts\build.ps1"
set "BUILD_EXIT=%ERRORLEVEL%"
echo.
if not "%~1"=="--no-pause" pause
exit /b %BUILD_EXIT%
