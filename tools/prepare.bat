@echo off
rem RecompLauncher's setup step: builds the game in this folder from your own cartridge dump.
rem Outside RecompLauncher, double-click install.bat instead.
reg query "HKCU\Software\Wine" >nul 2>&1
if not errorlevel 1 goto wine
powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%~dp0src\tools\setup.ps1" %*
exit /b %errorlevel%
:wine
echo Building through Proton or Wine is not supported. On Linux, build it as the README describes:
echo https://github.com/LomoXSoft/BikerMiceRecomp#building
exit /b 1
