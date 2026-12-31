@echo off
rem Builds the in-game timer (DX DLLs, injectors, Vulkan layer) and puts them into build\.
rem Run by 1make.cmd after build.cmd. Needs the Vulkan SDK (VULKAN_SDK variable) for the layer.
setlocal
cd /d "%~dp0"

if not defined VULKAN_SDK (
  echo ERROR: Vulkan SDK not found. Install it and open a new window.
  exit /b 1
)
for /f "usebackq tokens=*" %%i in (`"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe" -latest -requires Microsoft.VisualStudio.Workload.NativeDesktop -property installationPath`) do set "VS=%%i"
if not defined VS (
  echo ERROR: Visual Studio installation not found
  exit /b 1
)

set "CL="
set "LINK="
set "CFLAGS=/nologo /utf-8 /std:c11 /experimental:c11atomics /W3 /O2 /MT /DNDEBUG /I. /FImsvc_compat.h /D_CRT_SECURE_NO_WARNINGS"
set "MH=dll_sources\minhook\src"
set "MHSRC=%MH%\hook.c %MH%\buffer.c %MH%\trampoline.c %MH%\hde\hde32.c %MH%\hde\hde64.c"
set "LIBS=kernel32.lib user32.lib gdi32.lib d3d11.lib dxguid.lib uuid.lib"

call :dx x86 32 || exit /b 1
call :dx x64 64 || exit /b 1
call :layer     || exit /b 1
call :layer32   || exit /b 1
call :extras    || exit /b 1
rmdir /s /q build\obj
exit /b 0

:dx
setlocal
call "%VS%\Common7\Tools\VsDevCmd.bat" -arch=%1 -host_arch=x64 -startdir=none -no_logo || exit /b 1
if not exist build\obj\%2 mkdir build\obj\%2
cl.exe %CFLAGS% /LD dll_sources\wcap_dx11.c %MHSRC% /Fobuild\obj\%2\ /Febuild\wcap_dx11_%2.dll /link /INCREMENTAL:NO /IMPLIB:build\obj\%2\wcap_dx11.lib %LIBS% || exit /b 1
cl.exe %CFLAGS% dll_sources\inject.c /Fobuild\obj\%2\ /Febuild\wcap_dx11_inject%2.exe /link /INCREMENTAL:NO /SUBSYSTEM:WINDOWS %LIBS% || exit /b 1
exit /b 0

:layer
setlocal
call "%VS%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 -startdir=none -no_logo || exit /b 1
if not exist build\obj\layer mkdir build\obj\layer
if not exist build\layer mkdir build\layer
cl.exe %CFLAGS% /I"%VULKAN_SDK%\Include" /LD layer\wcap_layer.c /Fobuild\obj\layer\ /Febuild\layer\wcap_layer.dll /link /INCREMENTAL:NO /IMPLIB:build\obj\layer\wcap_layer.lib /EXPORT:vkNegotiateLoaderLayerInterfaceVersion %LIBS% || exit /b 1
exit /b 0

:layer32
setlocal
call "%VS%\Common7\Tools\VsDevCmd.bat" -arch=x86 -host_arch=x64 -startdir=none -no_logo || exit /b 1
if not exist build\obj\layer32 mkdir build\obj\layer32
if not exist build\layer32 mkdir build\layer32
cl.exe %CFLAGS% /I"%VULKAN_SDK%\Include" /LD layer\wcap_layer.c /Fobuild\obj\layer32\ /Febuild\layer32\wcap_layer.dll /link /INCREMENTAL:NO /IMPLIB:build\obj\layer32\wcap_layer.lib %LIBS% || exit /b 1
exit /b 0

:extras
for %%f in (wcap_layer.json uninstall.cmd) do copy /y layer\%%f build\layer\ >nul || exit /b 1
copy /y layer\uninstall.cmd build\layer32\ >nul || exit /b 1
copy /y layer\wcap_layer32.json build\layer32\wcap_layer.json >nul || exit /b 1
for %%f in (LICENSE.txt README.md CHANGELOG.md) do copy /y %%f build\ >nul || exit /b 1
copy /y dll_sources\minhook\LICENSE.txt build\LICENSE_MinHook.txt >nul || exit /b 1
exit /b 0
