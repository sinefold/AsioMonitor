@echo off
setlocal
title SineFold Monitor uninstaller
cd /d "%~dp0"

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0uninstall.ps1" %*
set "code=%errorlevel%"

echo.
if not "%code%"=="0" echo Uninstallation failed with exit code %code%.
pause
exit /b %code%
