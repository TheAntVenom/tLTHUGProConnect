@echo off
rem Builds the redirect DLL and the tLTHUGPro Connect app (32-bit, Visual Studio Build Tools).
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%i in (`call "%VSWHERE%" -latest -products * -property installationPath`) do set "VS=%%i"
call "%VS%\VC\Auxiliary\Build\vcvars32.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist build mkdir build

cl /nologo /O2 /W3 /MT /GS /LD redirect\dinput8.c /Fobuild\ /Fe:build\dinput8.dll /link /DEF:redirect\dinput8.def /DYNAMICBASE /NXCOMPAT || exit /b 1
cl /nologo /O2 /W3 /MT tests\test_redirect.c /Fobuild\ /Fe:build\test_redirect.exe /link ws2_32.lib || exit /b 1
if exist connect\connect.c (
  rc /nologo /fo build\connect.res connect\connect.rc || exit /b 1
  cl /nologo /O2 /W3 /MT connect\connect.c build\connect.res /Fobuild\ /Fe:"build\tLTHUGPro Connect.exe" /link /SUBSYSTEM:WINDOWS /DYNAMICBASE /NXCOMPAT /MANIFEST:NO user32.lib gdi32.lib uxtheme.lib dwmapi.lib comdlg32.lib shell32.lib ws2_32.lib winhttp.lib || exit /b 1
)
echo BUILD OK
