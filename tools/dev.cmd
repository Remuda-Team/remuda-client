@echo off
rem Runs a command with the Visual Studio 2022 x64 compiler on the PATH.
if defined VSCMD_VER goto run
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto missing
set "VSDIR="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR goto missing
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
:run
%*
exit /b %errorlevel%
:missing
echo Visual Studio 2022 with the C++ tools was not found. 1>&2
exit /b 1
