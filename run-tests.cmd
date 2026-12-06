@echo off
setlocal EnableExtensions EnableDelayedExpansion
cd /d "%~dp0"
if not defined VCVARS set "VCVARS=C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" (
    for /f "usebackq delims=" %%V in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VCVARS=%%V\VC\Auxiliary\Build\vcvars64.bat"
)
if not exist "%VCVARS%" (echo Visual Studio C++ build tools not found. & exit /b 1)
call "%VCVARS%" >nul
if errorlevel 1 exit /b 1
set "TESTS=tests"
set "OBJECTS=.build"
set /a PASS=0
if not "%~1"=="" goto single
for %%T in ("%TESTS%\*-test.cpp") do (
    cl /nologo /utf-8 /std:c++17 /EHsc /W3 /O2 /Isrc /Iwork\scintilla-src\scintilla-master\include /Iwork\lexilla-src\lexilla-master\include /c "%%~fT" /Fo:"%OBJECTS%\%%~nT.obj" >nul
    if errorlevel 1 (echo FAIL compile: %%~nT & exit /b 1)
    link /nologo /OUT:"%OBJECTS%\%%~nT.exe" "%OBJECTS%\%%~nT.obj" ^
      "%OBJECTS%\UpdateCheck.obj" "%OBJECTS%\TextUtil.obj" "%OBJECTS%\UiLanguage.obj" "%OBJECTS%\AppState.obj" "%OBJECTS%\AutoScroll.obj" "%OBJECTS%\SplitView.obj" "%OBJECTS%\OutlinePanel.obj" "%OBJECTS%\LocalGraphModel.obj" "%OBJECTS%\LocalGraphDrawing.obj" "%OBJECTS%\LocalGraphPanel.obj" "%OBJECTS%\SettingsSession.obj" "%OBJECTS%\SettingsPersistence.obj" "%OBJECTS%\SettingsPathHistory.obj" "%OBJECTS%\SettingsDialog.obj" "%OBJECTS%\DialogAppearance.obj" "%OBJECTS%\FontCatalog.obj" "%OBJECTS%\WebSearch.obj" ^
      "%OBJECTS%\MarkdownPreview.obj" "%OBJECTS%\CodeHighlight.obj" "%OBJECTS%\PreviewCodeBlocks.obj" "%OBJECTS%\PreviewCodeAppearance.obj" "%OBJECTS%\PreviewCheckbox.obj" "%OBJECTS%\ImageCodec.obj" "%OBJECTS%\ImageAttachments.obj" "%OBJECTS%\MarkdownImages.obj" "%OBJECTS%\PreviewImageCache.obj" "%OBJECTS%\PreviewImages.obj" "%OBJECTS%\PreviewTableResize.obj" "%OBJECTS%\MarkdownBlocks.obj" "%OBJECTS%\MarkdownInline.obj" "%OBJECTS%\PreviewTableLayout.obj" "%OBJECTS%\PreviewRtf.obj" "%OBJECTS%\PreviewImport.obj" "%OBJECTS%\PreviewDocument.obj" "%OBJECTS%\PreviewNative.obj" "%OBJECTS%\FindReplace.obj" "%OBJECTS%\FileTree.obj" ^
      "%OBJECTS%\Documents.obj" "%OBJECTS%\DocumentText.obj" "%OBJECTS%\DocumentTabs.obj" "%OBJECTS%\DocumentView.obj" "%OBJECTS%\Encoding.obj" "%OBJECTS%\SyntaxHighlight.obj" "%OBJECTS%\MarkdownEditorLexer.obj" "%OBJECTS%\Folding.obj" "%OBJECTS%\HelpActions.obj" "%OBJECTS%\FileActions.obj" "%OBJECTS%\FileStorage.obj" "%OBJECTS%\FileLocationActions.obj" "%OBJECTS%\FileDrop.obj" "%OBJECTS%\EditActions.obj" ^
      "%OBJECTS%\NoteActions.obj" "%OBJECTS%\ViewActions.obj" "%OBJECTS%\Theme.obj" "%OBJECTS%\Toolbar.obj" "%OBJECTS%\ScreenLayout.obj" "%OBJECTS%\StatusBar.obj" ^
      "%OBJECTS%\Commands.obj" "%OBJECTS%\WindowMessages.obj" "%OBJECTS%\WindowLifecycleMessages.obj" "%OBJECTS%\WindowInputMessages.obj" "%OBJECTS%\WindowPaintMessages.obj" "%OBJECTS%\WindowAsyncMessages.obj" "%OBJECTS%\WindowNotificationMessages.obj" "%OBJECTS%\ContextMenus.obj" ^
      "%OBJECTS%\VaultSearch.obj" "%OBJECTS%\VaultSearchFiles.obj" "%OBJECTS%\VaultSearchMatch.obj" "%OBJECTS%\VaultSearchUi.obj" "%OBJECTS%\VaultIndex.obj" "%OBJECTS%\VaultIndexCache.obj" "%OBJECTS%\VaultIndexToast.obj" "%OBJECTS%\NoteLinks.obj" "%OBJECTS%\BacklinkPanel.obj" "%OBJECTS%\PanelSplitter.obj" "%OBJECTS%\WikiCompletion.obj" "%OBJECTS%\MarkdownTags.obj" "%OBJECTS%\PreviewTagBadges.obj" "%OBJECTS%\TagSearch.obj" "%OBJECTS%\NativeNotes.res" ^
      comctl32.lib comdlg32.lib shlwapi.lib dwmapi.lib uxtheme.lib gdiplus.lib windowscodecs.lib msimg32.lib ^
      shell32.lib ole32.lib oleaut32.lib user32.lib gdi32.lib advapi32.lib winspool.lib winhttp.lib >nul
    if errorlevel 1 (echo FAIL link: %%~nT & exit /b 1)
    pushd "%~dp0outputs\NativeNotes-dev"
    "%~dp0.build\%%~nT.exe" >nul
    set "RESULT=!errorlevel!"
    popd
    if not "!RESULT!"=="0" (echo FAIL run: %%~nT exit !RESULT! & goto failed)
    echo PASS %%~nT
    set /a PASS+=1
)
echo PASS !PASS! tests
exit /b 0
:single
for %%T in ("%TESTS%\%~1-test.cpp") do (
    cl /nologo /utf-8 /std:c++17 /EHsc /W3 /O2 /Isrc /Iwork\scintilla-src\scintilla-master\include /Iwork\lexilla-src\lexilla-master\include /c "%%~fT" /Fo:"%OBJECTS%\%%~nT.obj" >nul
    if errorlevel 1 exit /b 1
    link /nologo /OUT:"%OBJECTS%\%%~nT.exe" "%OBJECTS%\%%~nT.obj" ^
      "%OBJECTS%\UpdateCheck.obj" "%OBJECTS%\TextUtil.obj" "%OBJECTS%\UiLanguage.obj" "%OBJECTS%\AppState.obj" "%OBJECTS%\AutoScroll.obj" "%OBJECTS%\SplitView.obj" "%OBJECTS%\OutlinePanel.obj" "%OBJECTS%\LocalGraphModel.obj" "%OBJECTS%\LocalGraphDrawing.obj" "%OBJECTS%\LocalGraphPanel.obj" "%OBJECTS%\SettingsSession.obj" "%OBJECTS%\SettingsPersistence.obj" "%OBJECTS%\SettingsPathHistory.obj" "%OBJECTS%\SettingsDialog.obj" "%OBJECTS%\DialogAppearance.obj" "%OBJECTS%\FontCatalog.obj" "%OBJECTS%\WebSearch.obj" ^
      "%OBJECTS%\MarkdownPreview.obj" "%OBJECTS%\CodeHighlight.obj" "%OBJECTS%\PreviewCodeBlocks.obj" "%OBJECTS%\PreviewCodeAppearance.obj" "%OBJECTS%\PreviewCheckbox.obj" "%OBJECTS%\ImageCodec.obj" "%OBJECTS%\ImageAttachments.obj" "%OBJECTS%\MarkdownImages.obj" "%OBJECTS%\PreviewImageCache.obj" "%OBJECTS%\PreviewImages.obj" "%OBJECTS%\PreviewTableResize.obj" "%OBJECTS%\MarkdownBlocks.obj" "%OBJECTS%\MarkdownInline.obj" "%OBJECTS%\PreviewTableLayout.obj" "%OBJECTS%\PreviewRtf.obj" "%OBJECTS%\PreviewImport.obj" "%OBJECTS%\PreviewDocument.obj" "%OBJECTS%\PreviewNative.obj" "%OBJECTS%\FindReplace.obj" "%OBJECTS%\FileTree.obj" ^
      "%OBJECTS%\Documents.obj" "%OBJECTS%\DocumentText.obj" "%OBJECTS%\DocumentTabs.obj" "%OBJECTS%\DocumentView.obj" "%OBJECTS%\Encoding.obj" "%OBJECTS%\SyntaxHighlight.obj" "%OBJECTS%\MarkdownEditorLexer.obj" "%OBJECTS%\Folding.obj" "%OBJECTS%\HelpActions.obj" "%OBJECTS%\FileActions.obj" "%OBJECTS%\FileStorage.obj" "%OBJECTS%\FileLocationActions.obj" "%OBJECTS%\FileDrop.obj" "%OBJECTS%\EditActions.obj" ^
      "%OBJECTS%\NoteActions.obj" "%OBJECTS%\ViewActions.obj" "%OBJECTS%\Theme.obj" "%OBJECTS%\Toolbar.obj" "%OBJECTS%\ScreenLayout.obj" "%OBJECTS%\StatusBar.obj" ^
      "%OBJECTS%\Commands.obj" "%OBJECTS%\WindowMessages.obj" "%OBJECTS%\WindowLifecycleMessages.obj" "%OBJECTS%\WindowInputMessages.obj" "%OBJECTS%\WindowPaintMessages.obj" "%OBJECTS%\WindowAsyncMessages.obj" "%OBJECTS%\WindowNotificationMessages.obj" "%OBJECTS%\ContextMenus.obj" ^
      "%OBJECTS%\VaultSearch.obj" "%OBJECTS%\VaultSearchFiles.obj" "%OBJECTS%\VaultSearchMatch.obj" "%OBJECTS%\VaultSearchUi.obj" "%OBJECTS%\VaultIndex.obj" "%OBJECTS%\VaultIndexCache.obj" "%OBJECTS%\VaultIndexToast.obj" "%OBJECTS%\NoteLinks.obj" "%OBJECTS%\BacklinkPanel.obj" "%OBJECTS%\PanelSplitter.obj" "%OBJECTS%\WikiCompletion.obj" "%OBJECTS%\MarkdownTags.obj" "%OBJECTS%\PreviewTagBadges.obj" "%OBJECTS%\TagSearch.obj" "%OBJECTS%\NativeNotes.res" ^
      comctl32.lib comdlg32.lib shlwapi.lib dwmapi.lib uxtheme.lib gdiplus.lib windowscodecs.lib msimg32.lib ^
      shell32.lib ole32.lib oleaut32.lib user32.lib gdi32.lib advapi32.lib winspool.lib winhttp.lib >nul
    if errorlevel 1 exit /b 1
    pushd "%~dp0outputs\NativeNotes-dev"
    "%~dp0.build\%%~nT.exe"
    set "RESULT=!errorlevel!"
    popd
    if not "!RESULT!"=="0" exit /b !RESULT!
)
exit /b 0
:failed
exit /b 1
