#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/DocumentUiStrings.h"
#include "FileActions.h"
#include "FileStorageInternal.h"
#include "AppState.h"
#include "DialogAppearance.h"
#include "SettingsSession.h"
#include "SplitView.h"
#include <algorithm>
#include <filesystem>
#include "Encoding.h"
#include "FileTree.h"
#include "Ids.h"
#include "LargeDocument.h"
#include "MarkdownPreview.h"
#include "Scintilla.h"
#include "StatusBar.h"
#include "SyntaxHighlight.h"
#include "TextUtil.h"
#include "Theme.h"
#include "../resources/FileSafetyStrings.h"
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>

namespace {
std::vector<std::wstring> startupPaths;
}

void queueStartupPaths(const wchar_t* commandLine) {
    startupPaths.clear();
    if(!commandLine || !*commandLine) return;
    int count=0;
    LPWSTR* arguments=CommandLineToArgvW(commandLine,&count);
    if(!arguments) return;
    // Explorer supplies each selected path as a quoted positional argument.
    for(int index=1;index<count;++index)
        if(*arguments[index]) startupPaths.emplace_back(arguments[index]);
    LocalFree(arguments);
}

const std::vector<std::wstring>& queuedStartupPaths() { return startupPaths; }

size_t openStartupPaths() {
    std::vector<std::wstring> pending;
    pending.swap(startupPaths);
    return openLaunchPaths(pending);
}

size_t openLaunchPaths(const std::vector<std::wstring>& pending) {
    size_t opened=0;
    for(const auto& argument:pending) {
        std::error_code ec;
        const auto path=std::filesystem::absolute(argument,ec).lexically_normal();
        if(!ec) {
            if(std::filesystem::is_directory(path,ec)) {
                // Apply the same protected-root checks as the Vault picker.
                if(openVaultFolder(path.wstring())) ++opened;
                continue;
            }
            ec.clear();
            // Never execute or shell-open a file passed by Explorer. That
            // could recurse through an association or run an unintended file.
            auto found=std::find_if(documents.begin(),documents.end(),[&](const Document& doc) {
                return !_wcsicmp(doc.path.c_str(),path.c_str());
            });
            if(found!=documents.end()) {
                selectDocument(static_cast<int>(found-documents.begin()));
                ++opened; continue;
            }
            if(std::filesystem::is_regular_file(path,ec) && !ec && loadFile(path.wstring(),true)) {
                ++opened; continue;
            }
        }
        statusText=tr(IDS_DOC_OPEN_FAILED);
        if(statusBar) {
            SendMessageW(statusBar,SB_SETTEXTW,0,reinterpret_cast<LPARAM>(statusText.c_str()));
            InvalidateRect(statusBar,nullptr,FALSE);
        }
    }
    return opened;
}

void replaceLoadedDocumentText(Document& doc,const std::string& contents) {
    const bool restricted=largeDocument(doc.edit) || exceedsRichDocumentLimits(contents);
    // Set the policy before Scintilla receives a large replacement;
    // every view sharing the same document must use the same guard.
    if(restricted) for(const auto& view:documents) if(sameDocument(view.edit,doc.edit)) {
        markLargeDocument(view.edit);
        configureDocumentLexer(view.edit,view.path,view.languageOverride);
        applyEditorViewOptions(view.edit);
    }
    auto mask=sci(doc.edit,SCI_GETMODEVENTMASK),undo=sci(doc.edit,SCI_GETUNDOCOLLECTION);
    if(restricted) {
        sci(doc.edit,SCI_SETMODEVENTMASK,0);
        sci(doc.edit,SCI_SETUNDOCOLLECTION,0);
    }
    sci(doc.edit,SCI_SETREADONLY,0);
    sci(doc.edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(contents.c_str()));
    if(restricted) {
        sci(doc.edit,SCI_EMPTYUNDOBUFFER);
        sci(doc.edit,SCI_SETUNDOCOLLECTION,undo);
        sci(doc.edit,SCI_SETMODEVENTMASK,mask);
    }
    if(readMode) setSharedReadOnly(doc.edit,true);
}

FileOpenKind classifyFileOpen(const std::wstring& path) {
    auto extension=std::filesystem::path(path).extension().wstring();
    for(const auto* executable:{L".exe",L".com",L".bat",L".cmd",L".ps1",L".msi",L".msp",L".scr",L".pif",
                                L".vbs",L".vbe",L".js",L".jse",L".wsf",L".wsh",L".hta",L".lnk"})
        if(_wcsicmp(extension.c_str(),executable)==0) return FileOpenKind::Executable;
    for(const auto* external:{L".png",L".jpg",L".jpeg",L".gif",L".bmp",L".webp",L".svg",L".avif",
                              L".pdf",L".mp3",L".m4a",L".wav",L".ogg",L".flac",L".mp4",L".mov",L".mkv",L".webm",
                              L".zip",L".7z",L".rar",L".tar",L".gz",L".iso",L".docx",L".xlsx",L".pptx",L".epub"})
        if(_wcsicmp(extension.c_str(),external)==0) return FileOpenKind::External;
    return FileOpenKind::Text;
}

bool loadFile(const std::wstring& path,bool textOnly) {
    auto kind=classifyFileOpen(path);
    if(textOnly && kind!=FileOpenKind::Text) return false;
    if(kind==FileOpenKind::Executable &&
       themedMessageBox(mainWindow,tr(IDS_DOC_EXECUTE_QUESTION),tr(IDS_DOC_EXECUTE_FILE),MB_YESNO|MB_ICONWARNING)!=IDYES) return false;
    if(kind!=FileOpenKind::Text) {
        auto result=reinterpret_cast<INT_PTR>(ShellExecuteW(mainWindow,L"open",path.c_str(),nullptr,nullptr,SW_SHOWNORMAL));
        if (result<=32) themedMessageBox(mainWindow,tr(IDS_DOC_NO_FILE_PROGRAM),tr(IDS_DOC_OPEN_FILE),MB_ICONWARNING);
        if(result>32) rememberSaveFolder(path);
        return result>32;
    }
    int other=-1;
    for (size_t i=0;i<documents.size();++i) if (_wcsicmp(documents[i].path.c_str(),path.c_str())==0) {
        if(documents[i].pane==activePane()) { selectDocument(static_cast<int>(i)); rememberRecent(path); rememberSaveFolder(path); return true; }
        other=static_cast<int>(i);
    }
    if(other>=0 && splitViewEnabled()) {
        if(duplicateDocumentInPane(other,activePane())<0) return false;
        rememberRecent(path); rememberSaveFolder(path); return true;
    }
    std::string bytes;
    FileRevision revision;
    auto result=readDocumentBytes(path,bytes,revision);
    if(result==FileReadResult::TooLarge) {
        if(!textOnly) fileStorage::showFileWarning(IDS_LARGE_OPEN_LIMIT,tr(IDS_DOC_OPEN_FILE));
        return false;
    }
    if(result!=FileReadResult::Ok) { if(!textOnly) themedMessageBox(mainWindow,tr(IDS_DOC_OPEN_FAILED),tr(IDS_DOC_ERROR),MB_ICONERROR); return false; }
    std::string contents; TextEncoding encoding{}; bool binary=false;
    bool decoded=decodeDocumentText(bytes,contents,encoding,binary);
    if(textOnly && (!decoded || contents.find('\0')!=std::string::npos)) return false;
    if(!decoded) return fileStorage::showFileWarning(binary?IDS_FILE_BINARY:IDS_FILE_LOSSY_INPUT,tr(IDS_DOC_OPEN_FILE));
    if(contents.size()>maxEditableFileBytes) {
        if(!textOnly) fileStorage::showFileWarning(IDS_LARGE_OPEN_LIMIT,tr(IDS_DOC_OPEN_FILE));
        return false;
    }
    auto before=documents.size();
    newDocument(path,contents,encoding==TextEncoding::Utf8Bom);
    if(documents.size()==before) return false;
    documents.back().encoding=encoding; documents.back().revision=revision;
    updateStatus(); rememberRecent(path); rememberSaveFolder(path); return true;
}

std::wstring fileDialogFallbackFolder() {
    std::error_code error;
    if(!lastSaveFolder.empty() && std::filesystem::is_directory(lastSaveFolder,error)) return lastSaveFolder;
    error.clear();
    if(!rootFolder.empty() && std::filesystem::is_directory(rootFolder,error)) return rootFolder;
    wchar_t personal[MAX_PATH]{};
    if(SUCCEEDED(SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,personal))) return personal;
    return L"";
}

std::wstring saveDialogInitialPath() {
    if(active<0 || active>=static_cast<int>(documents.size())) return L"";
    const auto& document=documents[active];
    if(!document.path.empty()) return document.path;
    auto name=firstLineTitle(document.edit);
    if(name.empty()) name=tr(IDS_DOC_NEW_NOTE);
    auto folder=fileDialogFallbackFolder();
    if(!folder.empty()) return (std::filesystem::path(folder)/name).wstring();
    return name;
}

std::wstring chooseFile(bool save) {
    wchar_t buffer[32768]{};
    if(save) {
        auto suggestion=saveDialogInitialPath();
        if(!suggestion.empty()) wcscpy_s(buffer,suggestion.c_str());
    }
    OPENFILENAMEW o{}; o.lStructSize=sizeof(o); o.hwndOwner=mainWindow; o.lpstrFile=buffer; o.nMaxFile=32768;
    std::wstring filter;
    const auto addFilter=[&](UINT id,const wchar_t* pattern) {
        filter+=uiText(id); filter.push_back(L'\0');
        filter+=pattern; filter.push_back(L'\0');
    };
    addFilter(IDS_DOC_FILTER_MARKDOWN,L"*.md"); addFilter(IDS_DOC_FILTER_TEXT,L"*.txt");
    addFilter(IDS_DOC_FILTER_JSON,L"*.json"); addFilter(IDS_DOC_FILTER_CSV,L"*.csv");
    addFilter(IDS_DOC_FILTER_ALL,L"*.*"); o.lpstrFilter=filter.c_str();
    if(save && active>=0 && !documents[active].path.empty()) {
        auto ext=std::filesystem::path(documents[active].path).extension().wstring();
        if(_wcsicmp(ext.c_str(),L".txt")==0) o.nFilterIndex=2;
        else if(_wcsicmp(ext.c_str(),L".json")==0) o.nFilterIndex=3;
        else if(_wcsicmp(ext.c_str(),L".csv")==0) o.nFilterIndex=4;
        else if(_wcsicmp(ext.c_str(),L".md")!=0) o.nFilterIndex=5;
    }
    if(!o.nFilterIndex) o.nFilterIndex=1;
    auto initialFolder=save && active>=0 && active<static_cast<int>(documents.size()) && !documents[active].path.empty()
        ? std::filesystem::path(documents[active].path).parent_path().wstring() : fileDialogFallbackFolder();
    if(!initialFolder.empty()) o.lpstrInitialDir=initialFolder.c_str();
    o.Flags=OFN_EXPLORER|OFN_PATHMUSTEXIST|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if (!(save?GetSaveFileNameW(&o):GetOpenFileNameW(&o))) return L"";
    std::wstring selected=buffer;
    if(save && active>=0 && !documents[active].path.empty() && o.nFilterIndex>=1 && o.nFilterIndex<=4) {
        auto original=std::filesystem::path(documents[active].path);
        auto chosen=std::filesystem::path(selected);
        static const wchar_t* extensions[]={L"",L".md",L".txt",L".json",L".csv"};
        if(_wcsicmp(chosen.stem().c_str(),original.stem().c_str())==0 &&
           _wcsicmp(chosen.extension().c_str(),original.extension().c_str())==0 &&
           _wcsicmp(chosen.extension().c_str(),extensions[o.nFilterIndex])!=0) {
            chosen.replace_extension(extensions[o.nFilterIndex]);
            selected=chosen.wstring();
            if(std::filesystem::exists(selected) && themedMessageBox(mainWindow,tr(IDS_DOC_OVERWRITE_QUESTION),tr(IDS_DOC_SAVE_FILE),MB_YESNO|MB_ICONQUESTION)!=IDYES) return L"";
        }
    }
    if(save && std::filesystem::path(selected).extension().empty()) {
        static const wchar_t* extensions[]={L"",L".md",L".txt",L".json",L".csv",L""};
        if(o.nFilterIndex>=1 && o.nFilterIndex<=4) {
            selected+=extensions[o.nFilterIndex];
            if(std::filesystem::exists(selected) && themedMessageBox(mainWindow,tr(IDS_DOC_OVERWRITE_QUESTION),tr(IDS_DOC_SAVE_FILE),MB_YESNO|MB_ICONQUESTION)!=IDYES) return L"";
        }
    }
    return selected;
}

bool saveDocument(int i, bool saveAs) {
    if (i<0 || i>=static_cast<int>(documents.size())) return false;
    auto& d=documents[i]; std::wstring path=d.path;
    if (path.empty() || saveAs) { path=chooseFile(true); if (path.empty()) return false; }
    FileRevision revision;
    if(!writeDocumentFile(i,path,&revision)) return false;
    bool pathChanged=_wcsicmp(d.path.c_str(),path.c_str())!=0;
    d.path=path; d.dirty=false; d.recovered=false; d.revision=revision;
    synchronizeDocumentMetadata(i);
    sci(d.edit,SCI_SETSAVEPOINT);
    if(pathChanged) { configureDocumentLexer(d.edit,d.path,d.languageOverride); themeEditor(d.edit,d.readMode); }
    synchronizeDocumentMetadata(i,pathChanged);
    refreshDocumentTab(i);
    if (i==active || otherDocumentView(i)==active) updateTitle();
    rememberRecent(path);
    if (!rootFolder.empty()) refreshTree();
    writeSession();
    return true;
}

void printCurrent(bool showDialog) {
    if(active<0) return;
    PRINTDLGW dialog{}; dialog.lStructSize=sizeof(dialog); dialog.hwndOwner=mainWindow;
    dialog.Flags=PD_RETURNDC|PD_NOSELECTION|(showDialog?0:PD_RETURNDEFAULT);
    if(!PrintDlgW(&dialog) || !dialog.hDC) { if(dialog.hDevMode) GlobalFree(dialog.hDevMode); if(dialog.hDevNames) GlobalFree(dialog.hDevNames); return; }
    auto length=static_cast<size_t>(sci(documents[active].edit,SCI_GETLENGTH));
    std::string bytes(length+1,'\0');
    sci(documents[active].edit,SCI_GETTEXT,length+1,reinterpret_cast<LPARAM>(bytes.data())); bytes.resize(length);
    auto content=wideUtf8(bytes);
    auto printName=documentName(documents[active]);
    DOCINFOW info{}; info.cbSize=sizeof(info); info.lpszDocName=printName.c_str();
    auto dpiX=GetDeviceCaps(dialog.hDC,LOGPIXELSX),dpiY=GetDeviceCaps(dialog.hDC,LOGPIXELSY);
    HFONT font=CreateFontW(-MulDiv(10,dpiY,72),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,DEFAULT_QUALITY,FIXED_PITCH,L"Consolas");
    HFONT old=static_cast<HFONT>(SelectObject(dialog.hDC,font));
    int left=dpiX/2,top=dpiY/2,right=GetDeviceCaps(dialog.hDC,HORZRES)-dpiX/2,bottom=GetDeviceCaps(dialog.hDC,VERTRES)-dpiY/2;
    TEXTMETRICW metrics{}; GetTextMetricsW(dialog.hDC,&metrics);
    int y=top,lineHeight=max(1,metrics.tmHeight+metrics.tmExternalLeading);
    bool started=StartDocW(dialog.hDC,&info)>0;
    if(started) started=StartPage(dialog.hDC)>0;
    for(size_t offset=0;started && offset<=content.size();) {
        auto end=content.find(L'\n',offset);
        if(end==std::wstring::npos) end=content.size();
        auto line=content.substr(offset,end-offset);
        if(!line.empty() && line.back()==L'\r') line.pop_back();
        RECT measure{left,y,right,bottom};
        DrawTextW(dialog.hDC,line.c_str(),static_cast<int>(line.size()),&measure,DT_WORDBREAK|DT_NOPREFIX|DT_CALCRECT);
        int height=max(lineHeight,measure.bottom-y);
        if(y+height>bottom && y>top) { if(EndPage(dialog.hDC)<=0 || StartPage(dialog.hDC)<=0) break; y=top; }
        RECT bounds{left,y,right,min(bottom,y+height)};
        DrawTextW(dialog.hDC,line.c_str(),static_cast<int>(line.size()),&bounds,DT_WORDBREAK|DT_NOPREFIX);
        y+=height;
        if(end==content.size()) break;
        offset=end+1;
    }
    if(started) { EndPage(dialog.hDC); EndDoc(dialog.hDC); }
    SelectObject(dialog.hDC,old); DeleteObject(font); DeleteDC(dialog.hDC);
    if(dialog.hDevMode) GlobalFree(dialog.hDevMode); if(dialog.hDevNames) GlobalFree(dialog.hDevNames);
}

void closeDocuments(int command) {
    int selected=active;
    int pane=activePane();
    for(int i=static_cast<int>(documents.size())-1;i>=0;--i) {
        if(command!=ID_CLOSE_ALL && splitViewEnabled() && documents[i].pane!=pane) continue;
        bool close=command==ID_CLOSE_ALL ||
            (command==ID_CLOSE_OTHERS && i!=selected) ||
            (command==ID_CLOSE_UNPINNED && !documents[i].pinned) ||
            (command==ID_CLOSE_LEFT && i<selected) ||
            (command==ID_CLOSE_RIGHT && i>selected) ||
            (command==ID_CLOSE_UNMODIFIED && !documents[i].dirty);
        if(!close) continue;
        HWND edit=documents[i].edit;
        closeDocument(i);
        if(std::any_of(documents.begin(),documents.end(),[&](const auto& doc){return doc.edit==edit;})) break;
    }
}

void saveAllDocuments() {
    HWND selected=active>=0?documents[active].edit:nullptr;
    for(int i=0;i<static_cast<int>(documents.size());++i) {
        if(!documents[i].dirty && !documents[i].path.empty()) continue;
        selectDocument(i);
        if(!saveDocument(i)) break;
    }
    for(size_t i=0;i<documents.size();++i) if(documents[i].edit==selected) { selectDocument(static_cast<int>(i)); break; }
}

void reloadCurrent() {
    if(active<0 || documents[active].path.empty()) return;
    auto& doc=documents[active];
    if(doc.dirty && themedMessageBox(mainWindow,tr(IDS_DOC_RELOAD_DISCARD),tr(IDS_DOC_RELOAD_FILE),MB_YESNO|MB_ICONWARNING)!=IDYES) return;
    std::string bytes;
    FileRevision revision;
    auto result=readDocumentBytes(doc.path,bytes,revision);
    if(result==FileReadResult::TooLarge) { fileStorage::showFileWarning(IDS_LARGE_OPEN_LIMIT,tr(IDS_DOC_RELOAD_FILE)); return; }
    if(result!=FileReadResult::Ok) { themedMessageBox(mainWindow,tr(IDS_DOC_RELOAD_FAILED),tr(IDS_DOC_ERROR),MB_ICONERROR); return; }
    std::string contents; TextEncoding encoding{}; bool binary=false;
    if(!decodeDocumentText(bytes,contents,encoding,binary)) {
        themedMessageBox(mainWindow,tr(IDS_DOC_RELOAD_ENCODING_FAILED),tr(IDS_DOC_ERROR),MB_ICONERROR); return;
    }
    if(contents.size()>maxEditableFileBytes) { fileStorage::showFileWarning(IDS_LARGE_OPEN_LIMIT,tr(IDS_DOC_RELOAD_FILE)); return; }
    replaceLoadedDocumentText(doc,contents);
    doc.encoding=encoding; doc.bom=encoding==TextEncoding::Utf8Bom; doc.dirty=false; doc.recovered=false; doc.lineEnding=detectLineEnding(contents); doc.revision=revision;
    doc.characters=static_cast<size_t>(sci(doc.edit,SCI_COUNTCHARACTERS,0,sci(doc.edit,SCI_GETLENGTH)));
    synchronizeDocumentMetadata(active);
    sci(doc.edit,SCI_SETSAVEPOINT);
    if(readMode) updatePreview();
    updateTitle(); writeSession();
}

void saveCopyCurrent() {
    if(active<0 || readMode) return;
    auto destination=chooseFile(true);
    if(destination.empty()) return;
    if(!documents[active].path.empty() && _wcsicmp(destination.c_str(),documents[active].path.c_str())==0) {
        themedMessageBox(mainWindow,tr(IDS_DOC_COPY_NAME_DIFFERENT),tr(IDS_DOC_SAVE_COPY),MB_ICONWARNING); return;
    }
    if(writeDocumentFile(active,destination)) rememberRecent(destination);
}

void handleFileAction(HWND h,int id) {
    if(id>=ID_ENCODING_REOPEN_BASE && id<ID_ENCODING_REOPEN_BASE+6) {
        reopenCurrentAs(encodingChoices[id-ID_ENCODING_REOPEN_BASE],true); return;
    }
    if(id>=ID_ENCODING_CONVERT_BASE && id<ID_ENCODING_CONVERT_BASE+6) {
        convertCurrentEncoding(encodingChoices[id-ID_ENCODING_CONVERT_BASE],true); return;
    }
    switch(id) {
        case ID_NEW: newDocument(); break;
        case ID_OPEN: { auto p=chooseFile(false); if (!p.empty()) loadFile(p); break; }
        case ID_SAVE: if(!readMode) saveDocument(active); break;
        case ID_SAVE_AS: if(!readMode) saveDocument(active,true); break;
        case ID_CLOSE: closeDocument(); break;
        case ID_OPEN_CURRENT_FOLDER: openCurrentFolder(); break;
        case ID_RELOAD: reloadCurrent(); break;
        case ID_SAVE_COPY: saveCopyCurrent(); break;
        case ID_SAVE_ALL: if(!readMode) saveAllDocuments(); break;
        case ID_RENAME_CURRENT: renameCurrent(); break;
        case ID_CLOSE_ALL: case ID_CLOSE_OTHERS: case ID_CLOSE_UNPINNED:
        case ID_CLOSE_LEFT: case ID_CLOSE_RIGHT: case ID_CLOSE_UNMODIFIED:
            closeDocuments(id); break;
        case ID_TRASH_CURRENT: trashCurrent(); break;
        case ID_SESSION_SAVE: saveNamedSession(); break;
        case ID_SESSION_LOAD: loadNamedSession(); break;
        case ID_PRINT: printCurrent(true); break;
        case ID_PRINT_NOW: printCurrent(false); break;
        case ID_EXIT: SendMessageW(h,WM_CLOSE,0,0); break;
        case ID_REOPEN_CLOSED:
            if(!recentlyClosedFiles.empty()) { auto path=recentlyClosedFiles.front(); recentlyClosedFiles.erase(recentlyClosedFiles.begin()); if(std::filesystem::exists(path)) loadFile(path); }
            break;
        case ID_OPEN_ALL_RECENT: {
            auto paths=recentFiles;
            for(auto it=paths.rbegin();it!=paths.rend();++it) if(std::filesystem::exists(*it)) loadFile(*it);
            break;
        }
        case ID_CLEAR_RECENT:
            recentFiles.clear(); refreshRecentMenu(); persistRecent(); break;
    }
}

void openRecentFileCommand(HWND h,int id) {
    auto path=recentFiles[id-ID_RECENT_BASE];
    if(!std::filesystem::exists(path)) { themedMessageBox(h,tr(IDS_DOC_RECENT_FILE_MISSING),tr(IDS_DOC_OPEN_FILE),MB_ICONWARNING); return; }
    loadFile(path);
}
