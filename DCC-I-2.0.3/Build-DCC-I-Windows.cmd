@echo off
setlocal
cd /d "%~dp0"
if not exist "%~dp0Build-DCC-I-Windows.ps1" goto incomplete
if not exist "%~dp0CMakeLists.txt" goto incomplete
echo Building the DCC-I Windows installer...
echo Visual Studio C++ tools, CMake and Inno Setup must be installed.
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0Build-DCC-I-Windows.ps1"
set "result=%errorlevel%"
echo.
if not "%result%"=="0" (
 echo Build failed. See FIRST BUILD ERROR above or send DCC-I-Windows-build.log.
) else (
 echo Installer ready: DCC-I-2.0.3-Windows-x64-Setup.exe
)
pause
exit /b %result%

:incomplete
echo The source package is incomplete or is still open inside its ZIP.
echo Right-click the downloaded ZIP, choose Extract All, then run this file from the extracted folder.
pause
exit /b 1
