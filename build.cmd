@echo off
setlocal EnableExtensions
cd /d "%~dp0"

if not defined VCVARS set "VCVARS=C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
set "SOURCE=src"
set "OBJECTS=.build"
set "OUTPUT=outputs\NativeNotes-dev"
set "DEFINES="
if /I "%~1"=="store" (
    set "OBJECTS=outputs\NativeNotes-msix\obj"
    set "OUTPUT=outputs\NativeNotes-msix\app"
    set "DEFINES=/DNATIVENOTES_STORE"
)
if /I "%~1"=="package-only" goto package
if not exist "%VCVARS%" if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" (
    for /f "usebackq delims=" %%V in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VCVARS=%%V\VC\Auxiliary\Build\vcvars64.bat"
)
if not exist "%VCVARS%" (echo Visual Studio C++ build tools not found. & exit /b 1)
call "%VCVARS%" >nul
if errorlevel 1 exit /b 1
if not exist "%OBJECTS%" mkdir "%OBJECTS%"
if not exist "%OUTPUT%" mkdir "%OUTPUT%"

set "WARNINGS=/W4"
if /I "%~1"=="wall" set "WARNINGS=/Wall"

for %%S in (main UpdateCheck TextUtil UiLanguage AppState AutoScroll SettingsSession SettingsPersistence SettingsPathHistory SettingsDialog DialogAppearance FontCatalog WebSearch MarkdownPreview CodeHighlight PreviewCodeBlocks PreviewCodeAppearance PreviewCheckbox ImageCodec ImageAttachments MarkdownImages PreviewImageCache PreviewImages PreviewTableResize MarkdownBlocks MarkdownInline PreviewTableLayout PreviewRtf PreviewImport PreviewDocument PreviewNative FindReplace FileTree Documents DocumentText DocumentTabs DocumentView Encoding SyntaxHighlight MarkdownEditorLexer Folding HelpActions FileActions FileStorage FileLocationActions FileDrop EditActions NoteActions ViewActions Theme Toolbar ScreenLayout StatusBar Commands WindowMessages WindowLifecycleMessages WindowInputMessages WindowPaintMessages WindowAsyncMessages WindowNotificationMessages ContextMenus VaultSearch VaultSearchFiles VaultSearchMatch VaultSearchUi VaultIndex VaultIndexCache VaultIndexToast NoteLinks BacklinkPanel PanelSplitter WikiCompletion MarkdownTags PreviewTagBadges TagSearch SplitView OutlinePanel LocalGraphModel LocalGraphDrawing LocalGraphPanel) do (
    cl /nologo /utf-8 /std:c++17 /EHsc %WARNINGS% %DEFINES% /external:anglebrackets /external:W0 /external:Iwork\scintilla-src\scintilla-master\include /external:Iwork\lexilla-src\lexilla-master\include /O2 /Iwork\scintilla-src\scintilla-master\include /Iwork\lexilla-src\lexilla-master\include /c "%SOURCE%\%%S.cpp" /Fo:"%OBJECTS%\%%S.obj"
    if errorlevel 1 exit /b 1
)

pushd resources
rc /nologo /fo "..\%OBJECTS%\NativeNotes.res" app.rc
if errorlevel 1 (popd & exit /b 1)
popd

link /nologo /SUBSYSTEM:WINDOWS /OUT:"%OBJECTS%\NativeNotes.exe" ^
    "%OBJECTS%\main.obj" "%OBJECTS%\UpdateCheck.obj" "%OBJECTS%\TextUtil.obj" "%OBJECTS%\UiLanguage.obj" "%OBJECTS%\AppState.obj" "%OBJECTS%\AutoScroll.obj" "%OBJECTS%\SplitView.obj" "%OBJECTS%\OutlinePanel.obj" "%OBJECTS%\LocalGraphModel.obj" "%OBJECTS%\LocalGraphDrawing.obj" "%OBJECTS%\LocalGraphPanel.obj" ^
    "%OBJECTS%\SettingsSession.obj" "%OBJECTS%\SettingsPersistence.obj" "%OBJECTS%\SettingsPathHistory.obj" "%OBJECTS%\SettingsDialog.obj" "%OBJECTS%\DialogAppearance.obj" "%OBJECTS%\FontCatalog.obj" "%OBJECTS%\WebSearch.obj" "%OBJECTS%\MarkdownPreview.obj" "%OBJECTS%\CodeHighlight.obj" "%OBJECTS%\PreviewCodeBlocks.obj" "%OBJECTS%\PreviewCodeAppearance.obj" "%OBJECTS%\PreviewCheckbox.obj" "%OBJECTS%\ImageCodec.obj" "%OBJECTS%\ImageAttachments.obj" "%OBJECTS%\MarkdownImages.obj" "%OBJECTS%\PreviewImageCache.obj" "%OBJECTS%\PreviewImages.obj" "%OBJECTS%\PreviewTableResize.obj" "%OBJECTS%\MarkdownBlocks.obj" "%OBJECTS%\MarkdownInline.obj" "%OBJECTS%\PreviewTableLayout.obj" "%OBJECTS%\PreviewRtf.obj" "%OBJECTS%\PreviewImport.obj" "%OBJECTS%\PreviewDocument.obj" "%OBJECTS%\PreviewNative.obj" "%OBJECTS%\FindReplace.obj" ^
    "%OBJECTS%\FileTree.obj" "%OBJECTS%\Documents.obj" "%OBJECTS%\DocumentText.obj" "%OBJECTS%\DocumentTabs.obj" "%OBJECTS%\DocumentView.obj" "%OBJECTS%\Encoding.obj" "%OBJECTS%\SyntaxHighlight.obj" "%OBJECTS%\MarkdownEditorLexer.obj" "%OBJECTS%\Folding.obj" "%OBJECTS%\HelpActions.obj" "%OBJECTS%\FileActions.obj" "%OBJECTS%\FileStorage.obj" "%OBJECTS%\FileLocationActions.obj" "%OBJECTS%\FileDrop.obj" ^
    "%OBJECTS%\EditActions.obj" "%OBJECTS%\NoteActions.obj" "%OBJECTS%\ViewActions.obj" ^
    "%OBJECTS%\Theme.obj" "%OBJECTS%\Toolbar.obj" "%OBJECTS%\ScreenLayout.obj" "%OBJECTS%\StatusBar.obj" "%OBJECTS%\Commands.obj" ^
    "%OBJECTS%\WindowMessages.obj" "%OBJECTS%\WindowLifecycleMessages.obj" "%OBJECTS%\WindowInputMessages.obj" "%OBJECTS%\WindowPaintMessages.obj" "%OBJECTS%\WindowAsyncMessages.obj" "%OBJECTS%\WindowNotificationMessages.obj" "%OBJECTS%\ContextMenus.obj" "%OBJECTS%\VaultSearch.obj" "%OBJECTS%\VaultSearchFiles.obj" "%OBJECTS%\VaultSearchMatch.obj" "%OBJECTS%\VaultSearchUi.obj" "%OBJECTS%\VaultIndex.obj" "%OBJECTS%\VaultIndexCache.obj" "%OBJECTS%\VaultIndexToast.obj" "%OBJECTS%\NoteLinks.obj" "%OBJECTS%\BacklinkPanel.obj" "%OBJECTS%\PanelSplitter.obj" "%OBJECTS%\WikiCompletion.obj" "%OBJECTS%\MarkdownTags.obj" "%OBJECTS%\PreviewTagBadges.obj" "%OBJECTS%\TagSearch.obj" ^
    "%OBJECTS%\NativeNotes.res" comctl32.lib comdlg32.lib shlwapi.lib dwmapi.lib ^
    uxtheme.lib gdiplus.lib windowscodecs.lib msimg32.lib shell32.lib ole32.lib oleaut32.lib user32.lib gdi32.lib advapi32.lib winspool.lib winhttp.lib
if errorlevel 1 exit /b 1

copy /Y "%OBJECTS%\NativeNotes.exe" "%OUTPUT%\NativeNotes.exe" >nul
if errorlevel 1 (echo Close NativeNotes-dev before building again. & exit /b 1)
copy /Y "work\native-notes\outputs\Scintilla.dll" "%OUTPUT%\Scintilla.dll" >nul
if errorlevel 1 exit /b 1
copy /Y "work\native-notes\outputs\lexilla.dll" "%OUTPUT%\lexilla.dll" >nul
if errorlevel 1 exit /b 1

powershell -NoProfile -Command "$f=Get-Item -LiteralPath '%CD%\%OUTPUT%\NativeNotes.exe'; Write-Host ('EXE: '+$f.FullName); Write-Host ('Modified: '+$f.LastWriteTime.ToString('yyyy-MM-dd HH:mm:ss'))"
if errorlevel 1 exit /b 1
if /I "%~1"=="package" goto package
exit /b 0

:package
set "CSC=%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe"
if not exist "%CSC%" (echo .NET Framework C# compiler not found. & exit /b 1)
if not exist "%OBJECTS%" mkdir "%OBJECTS%"
"%CSC%" /nologo /langversion:5 /platform:x64 /optimize+ /warn:4 /warnaserror+ /target:exe /reference:System.IO.Compression.dll /reference:System.IO.Compression.FileSystem.dll /out:"%OBJECTS%\NativeNotesPackageBuild.exe" "installer\PackageBuild.cs"
if errorlevel 1 exit /b 1
if /I "%~2"=="--artifacts-only" (
    "%OBJECTS%\NativeNotesPackageBuild.exe" "%CD%" --artifacts-only
) else (
    "%OBJECTS%\NativeNotesPackageBuild.exe" "%CD%"
)
exit /b %errorlevel%
