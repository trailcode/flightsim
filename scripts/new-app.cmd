@echo off
setlocal
REM Usage: scripts\new-app.cmd MyApp
REM        scripts\new-app.cmd MyApp -OutDir C:\src\MyApp
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0new-app.ps1" %*
exit /b %ERRORLEVEL%
