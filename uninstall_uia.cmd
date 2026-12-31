<# :
@echo off
set "SELF=%~f0"
if "%~1"=="/setup" set "WCAP_SETUP=1"
net session >nul 2>&1 || (powershell -NoProfile -Command "Start-Process -Verb RunAs -FilePath $env:SELF" & exit /b)
powershell -NoProfile -ExecutionPolicy Bypass -Command "iex (Get-Content -Raw -Encoding UTF8 -LiteralPath $env:SELF)"
if not defined WCAP_SETUP pause
exit /b
#>
# Setup may run this in 32-bit PowerShell, where ProgramFiles means "Program Files (x86)"
$pf = if ($env:ProgramW6432) { $env:ProgramW6432 } else { $env:ProgramFiles }
$dir = Join-Path $pf 'wcap'
Get-Process wcap-x64 -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep 1
# program files and the certificate go away; settings and logs stay
Remove-Item "$dir\wcap-x64.exe", "$dir\wcap_dx11*.dll", "$dir\wcap_dx11*.exe", "$dir\layer" -Recurse -Force -ErrorAction SilentlyContinue
Get-ChildItem Cert:\LocalMachine\Root | Where-Object Subject -eq 'CN=wcap UIAccess local' | Remove-Item
Write-Host "Removed. Settings and logs remain in $dir"
