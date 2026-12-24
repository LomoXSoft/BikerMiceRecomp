@echo off
rem BikerMiceRecomp installer: double-click me. Builds the game in this folder from your own cartridge dump.
rem The execution policy is set for this process only; nothing is changed or installed in Windows.
setlocal
set "PS1=%~dp0src\tools\setup.ps1"
if not exist "%PS1%" set "PS1=%~dp0tools\setup.ps1"
if not exist "%PS1%" (
  echo Extract the whole ZIP file into a folder first, then run install.bat from there.
  pause
  exit /b 1
)
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%PS1%" --interactive %*
set ERR=%ERRORLEVEL%
pause
exit /b %ERR%
