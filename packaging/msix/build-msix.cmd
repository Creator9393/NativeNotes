@echo off
rem One command: builds the Microsoft Store edition and its unsigned .msix.
rem Everything is written to outputs\NativeNotes-msix\.
setlocal EnableExtensions
cd /d "%~dp0..\.."
set "MSIX=outputs\NativeNotes-msix"
set "STAGE=%MSIX%\stage"
set "PACKAGE=%MSIX%\NativeNotes-0.8.0.0-x64.msix"

set "SDKBIN="
for /f "delims=" %%D in ('dir /b /ad /on "%ProgramFiles(x86)%\Windows Kits\10\bin\10.*" 2^>nul') do (
    if exist "%ProgramFiles(x86)%\Windows Kits\10\bin\%%D\x64\makeappx.exe" if exist "%ProgramFiles(x86)%\Windows Kits\10\bin\%%D\x64\makepri.exe" set "SDKBIN=%ProgramFiles(x86)%\Windows Kits\10\bin\%%D\x64"
)
if not defined SDKBIN (
    echo Windows SDK packaging tools not found.
    echo Install "Windows 11 SDK" with the Visual Studio Installer and try again.
    exit /b 1
)

call .\build.cmd store
if errorlevel 1 exit /b 1
call .\packaging\msix\test-store.cmd
if errorlevel 1 exit /b 1

if exist "%STAGE%" rmdir /s /q "%STAGE%"
mkdir "%STAGE%\Assets"
if errorlevel 1 exit /b 1
for %%F in (NativeNotes.exe Scintilla.dll lexilla.dll) do call :add "%MSIX%\app\%%F" "%%F" || exit /b 1
call :add "packaging\msix\AppxManifest.xml" "AppxManifest.xml" || exit /b 1
call :add "LICENSE" "LICENSE.txt" || exit /b 1
call :add "THIRD-PARTY-NOTICES.md" "ThirdPartyNotices.txt" || exit /b 1
call :add "resources\Tabler-Icons-License.txt" "Tabler-Icons-License.txt" || exit /b 1
call :add "work\scintilla-src\scintilla-master\License.txt" "Scintilla-License.txt" || exit /b 1
call :add "work\lexilla-src\lexilla-master\License.txt" "Lexilla-License.txt" || exit /b 1
copy /Y "packaging\msix\assets\*.png" "%STAGE%\Assets\" >nul
if errorlevel 1 exit /b 1

"%SDKBIN%\makepri.exe" new /pr "%STAGE%" /cf "packaging\msix\priconfig.xml" /mn "%STAGE%\AppxManifest.xml" /of "%STAGE%\resources.pri" /o >nul
if errorlevel 1 (echo makepri failed. & exit /b 1)
"%SDKBIN%\makeappx.exe" pack /o /h SHA256 /d "%STAGE%" /p "%PACKAGE%" >"%MSIX%\makeappx.log"
if errorlevel 1 (type "%MSIX%\makeappx.log" & exit /b 1)
for %%P in ("%PACKAGE%") do echo MSIX: %%~fP ^| %%~zP bytes ^| %%~tP
exit /b 0

:add
copy /Y "%~1" "%STAGE%\%~2" >nul
if errorlevel 1 (echo Missing package file: %~1 & exit /b 1)
exit /b 0
