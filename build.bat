@echo off
rem Build BeniMD Viewer with MSVC. Output: build\BeniMDViewer.exe
setlocal
cd /d "%~dp0"

rem Set up the compiler environment if it is not set yet.
if defined INCLUDE goto build
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto novs
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR goto novs
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul

:build
if not exist build mkdir build
rem Use the UCRT that ships with Windows 10 and later instead of linking it into the exe (saves about 84 KB).
rem The rest of the C++ runtime stays static (/MT), so nothing extra has to be installed.
rc /nologo /fo build\mdview.res res\mdview.rc
if errorlevel 1 exit /b 1
cl /nologo /utf-8 /std:c++17 /O1 /GL /MT /EHsc /W3 /DUNICODE /D_UNICODE /DNOMINMAX ^
   src\*.cpp build\mdview.res /Fobuild\ /Fe:build\BeniMDViewer.exe ^
   /link /LTCG /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF ^
   /NODEFAULTLIB:libucrt.lib /DEFAULTLIB:ucrt.lib ^
   user32.lib gdi32.lib shell32.lib comdlg32.lib ole32.lib windowscodecs.lib shlwapi.lib uxtheme.lib dwmapi.lib advapi32.lib d2d1.lib
if errorlevel 1 exit /b 1
echo OK: build\BeniMDViewer.exe
exit /b 0

:novs
echo Visual Studio C++ build tools not found.
exit /b 1
