<# :
@echo off
set "SELF=%~f0"
if "%~1"=="/setup" set "WCAP_SETUP=1"
net session >nul 2>&1 || (powershell -NoProfile -Command "Start-Process -Verb RunAs -FilePath $env:SELF" || (echo Not installed: administrator rights were not given. & pause) & exit /b)
powershell -NoProfile -ExecutionPolicy Bypass -Command "iex (Get-Content -Raw -Encoding UTF8 -LiteralPath $env:SELF)"
if errorlevel 1 (pause & exit /b 1)
exit /b 0
#>
$ErrorActionPreference = 'Stop'
$src = Split-Path $env:SELF
# built files: in build\ next to the sources, or right here when Setup runs this script
$bin = if (Test-Path "$src\build\wcap-x64-uia.exe") { "$src\build" } else { $src }
# Setup may run this in 32-bit PowerShell, where ProgramFiles means "Program Files (x86)"
$pf = if ($env:ProgramW6432) { $env:ProgramW6432 } else { $env:ProgramFiles }
$dir = Join-Path $pf 'wcap'
$name = 'CN=wcap UIAccess local'
New-Item -ItemType Directory -Force $dir | Out-Null
Start-Transcript -LiteralPath "$dir\install.log" -Force | Out-Null
Write-Host "Source: $src"
try {
  if (-not (Test-Path "$bin\wcap-x64-uia.exe")) { throw 'wcap-x64-uia.exe not found: run 1make.cmd first' }
  Get-Process wcap-x64 -ErrorAction SilentlyContinue | Stop-Process -Force
  Start-Sleep 1
  New-Item -ItemType Directory -Force $dir, "$dir\layer" | Out-Null

  # program files: read-only for ordinary programs
  Copy-Item "$bin\wcap-x64-uia.exe" "$dir\wcap-x64.exe" -Force
  Copy-Item "$bin\wcap_dx11*.dll", "$bin\wcap_dx11*.exe" $dir -Force
  Copy-Item "$bin\layer\wcap_layer.dll", "$bin\layer\wcap_layer.json" "$dir\layer" -Force
  New-Item -ItemType Directory -Force "$dir\layer32" | Out-Null
  Copy-Item "$bin\layer32\wcap_layer.dll", "$bin\layer32\wcap_layer.json" "$dir\layer32" -Force
  $pm = Get-ChildItem "$src\PresentMon\PresentMon*.exe" -ErrorAction SilentlyContinue
  if ($pm) {
    New-Item -ItemType Directory -Force "$dir\PresentMon" | Out-Null
    $pm | Copy-Item -Destination "$dir\PresentMon" -Force
  }

  # data files: created once (existing ones are kept), only these are writable
  foreach ($f in 'wcap-x64.ini','wcap-x64.log','wcap_dx11_state.txt','wcap_dx11_allowed.txt','wcap_dx11_recent.txt','wcap_dx11_warned.txt') {
    if (-not (Test-Path "$dir\$f")) {
      if (Test-Path "$src\$f") { Copy-Item "$src\$f" "$dir\$f" } else { New-Item -ItemType File "$dir\$f" | Out-Null }
    }
    icacls "$dir\$f" /grant '*S-1-5-32-545:M' | Out-Null
  }
  # logs of the recordings go to Documents\wcap, wcap itself chooses and creates the folders.
  # Empty leftovers of earlier installs are removed, folders with files stay
  foreach ($old in "$dir\Logs", "$dir\PresentMon\Logs", "$dir\PresentMon") {
    if ((Test-Path $old) -and -not (Get-ChildItem $old -Force)) { Remove-Item $old }
  }
  # the ini becomes UTF-16 so that any path survives
  $ini = "$dir\wcap-x64.ini"
  $text = [string](Get-Content -Raw -LiteralPath $ini -Encoding Default)
  if ((Get-Content -LiteralPath $ini -Encoding Byte -TotalCount 2) -join ',' -eq '255,254') { $text = Get-Content -Raw -LiteralPath $ini -Encoding Unicode }
  if ($text -notmatch '(?m)^\[wcap\]') { $text = "[wcap]`r`n" + $text }
  Set-Content -LiteralPath $ini -Value $text.TrimEnd() -Encoding Unicode

  Remove-Item -LiteralPath "$dir\source_dir.txt" -ErrorAction SilentlyContinue

  # sign with a new local certificate; its private key is deleted right after
  Get-ChildItem Cert:\LocalMachine\Root | Where-Object Subject -eq $name | Remove-Item
  $cert = New-SelfSignedCertificate -Type CodeSigningCert -Subject $name -CertStoreLocation Cert:\LocalMachine\My -NotAfter (Get-Date).AddYears(10)
  try {
    $cer = Join-Path $env:TEMP 'wcapuia.cer'
    Export-Certificate -Cert $cert -FilePath $cer | Out-Null
    Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\Root | Out-Null
    Remove-Item $cer
    # a scanner can hold the fresh exe for a few seconds: try again
    for ($try = 1; ; $try++) {
      try { $r = Set-AuthenticodeSignature -FilePath "$dir\wcap-x64.exe" -Certificate $cert; break }
      catch {
        if ($try -ge 15) { throw }
        Write-Host "The exe is busy, trying again ($try)..."
        Start-Sleep 2
      }
    }
  } finally {
    Remove-Item "Cert:\LocalMachine\My\$($cert.Thumbprint)" -DeleteKey
  }
  if ($r.Status -ne 'Valid') { throw "signature status: $($r.Status)" }
  if ($env:WCAP_SETUP) { exit 0 }  # Setup starts the program itself
  Write-Host "Installed, starting wcap."
  # through explorer: wcap starts with the rights of the user, not of this administrator window
  Start-Process explorer.exe "`"$dir\wcap-x64.exe`""
  Start-Sleep 2
} catch { Write-Host "FAILED: $_"; exit 1 }
