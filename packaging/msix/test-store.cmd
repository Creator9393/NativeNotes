@echo off
rem Runs the Store-only checks against the objects from "build.cmd store".
setlocal EnableExtensions EnableDelayedExpansion
cd /d "%~dp0..\.."
set "OBJECTS=outputs\NativeNotes-msix\obj"
if not defined VCVARS set "VCVARS=C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" (
    for /f "usebackq delims=" %%V in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VCVARS=%%V\VC\Auxiliary\Build\vcvars64.bat"
)
call "%VCVARS%" >nul
if errorlevel 1 exit /b 1
cl /nologo /utf-8 /std:c++17 /EHsc /W4 /O2 /DNATIVENOTES_STORE /Isrc /Iwork\scintilla-src\scintilla-master\include /Iwork\lexilla-src\lexilla-master\include /c packaging\msix\store-build-test.cpp /Fo:"%OBJECTS%\store-build-test.obj" >nul
if errorlevel 1 (echo FAIL compile: store-build-test & exit /b 1)
rem Link every app object except the entry point.
type nul >"%OBJECTS%\store-test.rsp"
for %%O in ("%OBJECTS%\*.obj") do if /I not "%%~nO"=="main" echo "%OBJECTS%\%%~nxO">>"%OBJECTS%\store-test.rsp"
link /nologo /OUT:"%OBJECTS%\store-build-test.exe" @"%OBJECTS%\store-test.rsp" "%OBJECTS%\NativeNotes.res" ^
  comctl32.lib comdlg32.lib shlwapi.lib dwmapi.lib uxtheme.lib gdiplus.lib windowscodecs.lib msimg32.lib ^
  shell32.lib ole32.lib oleaut32.lib user32.lib gdi32.lib advapi32.lib winspool.lib winhttp.lib >nul
if errorlevel 1 (echo FAIL link: store-build-test & exit /b 1)
"%OBJECTS%\store-build-test.exe"
if errorlevel 1 (echo FAIL run: store-build-test exit !errorlevel! & exit /b 1)
echo PASS store-build-test
exit /b 0
