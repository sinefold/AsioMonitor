@echo off
setlocal
title SineFold Monitor installer
cd /d "%~dp0"

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1" %*
set "code=%errorlevel%"

echo.
if not "%code%"=="0" echo Installation failed with exit code %code%.
pause
exit /b %code%
