@echo off
setlocal
rem Double-click this file: builds wcap and installs it.
rem Error  -> window with the last lines of the compiler output + build.log opens in Notepad.
rem Success -> the build is installed (administrator prompt) and started.

cd /d "%~dp0"
if not exist build mkdir build
set "LOG=%~dp0build\build.log"

rem a running exe of THIS folder is locked for the linker: stop it. The installed one is stopped by install_uia.cmd
powershell -NoProfile -Command "Get-Process wcap,wcap-x64 -ErrorAction SilentlyContinue | Where-Object { $_.Path -like '%~dp0*' } | ForEach-Object { Stop-Process $_ -Force; $_.WaitForExit(10000) | Out-Null }"

call build.cmd x64 > "%LOG%" 2>&1
if not errorlevel 1 call build_timer.cmd >> "%LOG%" 2>&1
if errorlevel 1 (
  powershell -NoProfile -Command "Add-Type -AssemblyName System.Windows.Forms; $t = (Get-Content -Tail 25 -LiteralPath '%LOG%') -join [Environment]::NewLine; [void][System.Windows.Forms.MessageBox]::Show($t, 'wcap: BUILD FAILED', 'OK', 'Error')"
  start "" notepad "%LOG%"
  exit /b 1
)

rem WcapEnhanced-Setup.exe for other people, if Inno Setup is installed
set "ISCC="
for %%F in ("%ProgramFiles%\Inno Setup 7\ISCC.exe" "%ProgramFiles(x86)%\Inno Setup 7\ISCC.exe" "%LocalAppData%\Programs\Inno Setup 7\ISCC.exe" "%ProgramFiles%\Inno Setup 6\ISCC.exe" "%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe" "%LocalAppData%\Programs\Inno Setup 6\ISCC.exe") do if not defined ISCC if exist %%F set "ISCC=%%~F"
if defined ISCC ("%ISCC%" /Qp "%~dp0wcap.iss" || pause) else (echo Inno Setup not found: setup is not built & pause)

rem build is fine: install it to C:\Program Files\wcap (asks for administrator rights, then starts it)
call "%~dp0install_uia.cmd"
exit /b 0
