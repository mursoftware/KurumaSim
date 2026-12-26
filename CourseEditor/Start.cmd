@echo off
setlocal
powershell.exe -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%~dp0Start.ps1" %*
set "courseExit=%errorlevel%"
if not "%courseExit%"=="0" (
  echo.
  echo Course editor failed to start. See the error above.
  pause
)
exit /b %courseExit%
