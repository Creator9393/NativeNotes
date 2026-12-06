#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/DocumentUiStrings.h"
#include "FileActions.h"
#include "FileStorageInternal.h"
#include "AppState.h"
#include "DialogAppearance.h"
#include "UiTextLayout.h"
#include "SettingsSession.h"
#include "SplitView.h"
#include <algorithm>
#include <filesystem>
#include "FileTree.h"
#include "SyntaxHighlight.h"
#include "Theme.h"
#include <shellapi.h>
#include <shlobj.h>
#include <uxtheme.h>
#include <cwchar>

bool validRenameName(const std::wstring& name) {
    if(name.empty() || name==L"." || name==L".." || name.back()==L'.' || name.back()==L' ') return false;
    for(wchar_t c:name) if(c<32 || wcschr(L"<>:\"/\\|?*",c)) return false;
    return true;
}

INT_PTR CALLBACK renameDialogProc(HWND dialog,UINT message,WPARAM w,LPARAM l) {
    if(message==WM_INITDIALOG) {
        SetWindowTextW(dialog,tr(IDS_DOC_RENAME));
        auto* name=reinterpret_cast<std::wstring*>(l);
        SetWindowLongPtrW(dialog,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(name));
        RECT area{}; GetClientRect(dialog,&area);
        const int dpi=uiLayout::dpi(dialog);
        HFONT font=uiLayout::defaultFont(uiFont);
        auto dc=GetDC(dialog);
        auto layout=uiLayout::inputDialog(dc,font,dpi,area.right-area.left,tr(IDS_DOC_RENAME_CAPTION),tr(IDS_DOC_RENAME),tr(IDS_DOC_CANCEL));
        if(dc) ReleaseDC(dialog,dc);
        uiLayout::sizeClient(dialog,layout.width,layout.height,dpi);
        const int x=layout.margin,width=layout.width;
        auto label=CreateWindowExW(0,L"STATIC",tr(IDS_DOC_RENAME_CAPTION),WS_CHILD|WS_VISIBLE|SS_NOPREFIX,x,x,width-2*x,layout.labelHeight,dialog,nullptr,GetModuleHandleW(nullptr),nullptr);
        auto edit=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",name->c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,x,layout.entryY,width-2*x,layout.entryHeight,dialog,reinterpret_cast<HMENU>(1001),GetModuleHandleW(nullptr),nullptr);
        auto ok=CreateWindowExW(0,L"BUTTON",tr(IDS_DOC_RENAME),WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,width-x-layout.cancelWidth-layout.gap-layout.okWidth,layout.buttonY,layout.okWidth,layout.buttonHeight,dialog,reinterpret_cast<HMENU>(IDOK),GetModuleHandleW(nullptr),nullptr);
        auto cancel=CreateWindowExW(0,L"BUTTON",tr(IDS_DOC_CANCEL),WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,width-x-layout.cancelWidth,layout.buttonY,layout.cancelWidth,layout.buttonHeight,dialog,reinterpret_cast<HMENU>(IDCANCEL),GetModuleHandleW(nullptr),nullptr);
        for(HWND control:{label,edit,ok,cancel}) SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
        SetWindowTheme(edit,dark?L"DarkMode_Explorer":L"Explorer",nullptr);
        auto dot=name->find_last_of(L'.');
        themeOwnedModal(dialog,dark,IDOK);
        SendMessageW(edit,EM_SETSEL,0,dot==std::wstring::npos?static_cast<LPARAM>(name->size()):static_cast<LPARAM>(dot));
        SetFocus(edit); return FALSE;
    }
    if(message==WM_COMMAND) {
        if(LOWORD(w)==IDCANCEL) { EndDialog(dialog,IDCANCEL); return TRUE; }
        if(LOWORD(w)==IDOK) {
            HWND edit=GetDlgItem(dialog,1001);
            int length=GetWindowTextLengthW(edit);
            std::wstring value(static_cast<size_t>(length)+1,L'\0');
            GetWindowTextW(edit,value.data(),length+1); value.resize(static_cast<size_t>(length));
            if(!validRenameName(value)) { themedMessageBox(dialog,tr(IDS_DOC_RENAME_INVALID),tr(IDS_DOC_RENAME),MB_ICONWARNING); return TRUE; }
            *reinterpret_cast<std::wstring*>(GetWindowLongPtrW(dialog,GWLP_USERDATA))=std::move(value);
            EndDialog(dialog,IDOK); return TRUE;
        }
    }
    return paintOwnedModal(dialog,message,w,l,dark,1001);
}

bool chooseRenameName(std::wstring& name) {
    alignas(DWORD) unsigned char bytes[128]{};
    auto* form=reinterpret_cast<DLGTEMPLATE*>(bytes);
    form->style=DS_MODALFRAME|WS_POPUP|WS_CAPTION|WS_SYSMENU;
    form->cx=270; form->cy=84;
    return DialogBoxIndirectParamW(GetModuleHandleW(nullptr),form,mainWindow,renameDialogProc,reinterpret_cast<LPARAM>(&name))==IDOK;
}

void renameCurrent() {
    if(active<0 || documents[active].path.empty() || readMode) return;
    auto old=documents[active].path;
    auto name=std::filesystem::path(old).filename().wstring();
    if(!chooseRenameName(name)) return;
    auto destination=(std::filesystem::path(old).parent_path()/name).wstring();
    if(destination.empty() || _wcsicmp(destination.c_str(),old.c_str())==0) return;
    if(std::filesystem::exists(destination)) { themedMessageBox(mainWindow,tr(IDS_DOC_RENAME_EXISTS),tr(IDS_DOC_RENAME),MB_ICONWARNING); return; }
    if(documents[active].dirty && !saveDocument(active)) return;
    const bool unchanged=fileStorage::sameFileRevision(documents[active].revision,diskFileRevision(old));
    if(!MoveFileW(ioFilePath(old).c_str(),ioFilePath(destination).c_str())) { themedMessageBox(mainWindow,tr(IDS_DOC_RENAME_FAILED),tr(IDS_DOC_RENAME),MB_ICONERROR); return; }
    documents[active].path=destination; configureDocumentLexer(documents[active].edit,destination,documents[active].languageOverride);
    // The rename itself may change filesystem timestamps. Rebaseline only
    // if the text was still backed by the same file revision beforehand.
    if(unchanged) documents[active].revision=diskFileRevision(destination);
    themeEditor(documents[active].edit,documents[active].readMode);
    synchronizeDocumentMetadata(active,true); updateTitle();
    recentFiles.erase(std::remove_if(recentFiles.begin(),recentFiles.end(),[&](const auto& path){return _wcsicmp(path.c_str(),old.c_str())==0;}),recentFiles.end());
    rememberRecent(destination);
    if(!rootFolder.empty()) refreshTree();
    writeSession();
}

std::wstring currentFolderToOpen() {
    if(active>=0 && active<static_cast<int>(documents.size()) && !documents[active].path.empty())
        return std::filesystem::path(documents[active].path).parent_path().wstring();
    if(!rootFolder.empty()) return rootFolder;
    wchar_t personal[MAX_PATH]{};
    if(SUCCEEDED(SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,personal))) return personal;
    return L"";
}

void openCurrentFolder() {
    auto folder=currentFolderToOpen();
    if(folder.empty()) return;
    if(active>=0 && active<static_cast<int>(documents.size()) && !documents[active].path.empty()) {
        const auto& file=documents[active].path;
        HRESULT initialized=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
        PIDLIST_ABSOLUTE fileId=ILCreateFromPathW(file.c_str());
        if(fileId) {
            PIDLIST_ABSOLUTE folderId=ILClone(fileId);
            if(folderId) {
                if(ILRemoveLastID(folderId)) {
                    PCUITEMID_CHILD child=ILFindLastID(fileId);
                    if(SUCCEEDED(SHOpenFolderAndSelectItems(folderId,1,&child,0))) {
                        ILFree(folderId); ILFree(fileId);
                        if(SUCCEEDED(initialized)) CoUninitialize();
                        return;
                    }
                }
                ILFree(folderId);
            }
            ILFree(fileId);
        }
        if(SUCCEEDED(initialized)) CoUninitialize();
    }
    ShellExecuteW(mainWindow,L"open",folder.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
}

void trashCurrent() {
    if(active<0 || documents[active].path.empty()) return;
    auto path=documents[active].path;
    if(themedMessageBox(mainWindow,tr(IDS_DOC_TRASH_CURRENT_QUESTION),tr(IDS_DOC_TRASH_CURRENT),MB_YESNO|MB_ICONWARNING)!=IDYES) return;
    HWND edit=documents[active].edit;
    if(otherDocumentView(active)>=0) {
        if(!confirmSave(active)) return;
        closeDocument(otherDocumentView(active));
        int remaining=documentIndex(edit);
        if(remaining<0) return;
        selectDocument(remaining);
    }
    closeDocument(active);
    if(std::any_of(documents.begin(),documents.end(),[&](const auto& doc){return doc.edit==edit;})) return;
    std::wstring doubleNull=path+L'\0'; doubleNull.push_back(L'\0');
    SHFILEOPSTRUCTW op{}; op.hwnd=mainWindow; op.wFunc=FO_DELETE; op.pFrom=doubleNull.c_str(); op.fFlags=FOF_ALLOWUNDO|FOF_NOCONFIRMMKDIR;
    if(SHFileOperationW(&op)!=0 || op.fAnyOperationsAborted) themedMessageBox(mainWindow,tr(IDS_DOC_TRASH_FAILED),tr(IDS_DOC_ERROR),MB_ICONERROR);
    else if(!rootFolder.empty()) refreshTree();
}

void renameSelected() {
    auto path=selectedTreePath(); std::error_code ec;
    if (path.empty() || (!std::filesystem::is_regular_file(path,ec) && !std::filesystem::is_directory(path,ec))) return;
    HTREEITEM item=TreeView_GetSelection(tree);
    if(!item) return;
    HWND edit=TreeView_EditLabel(tree,item);
    if(edit) {
        auto name=std::filesystem::path(path).filename().wstring();
        auto dot=std::filesystem::is_directory(path,ec)?std::wstring::npos:name.find_last_of(L'.');
        SendMessageW(edit,EM_SETSEL,0,dot==std::wstring::npos?static_cast<LPARAM>(name.size()):static_cast<LPARAM>(dot));
    }
}

bool commitTreeRename(const std::wstring& oldPath,const std::wstring& newPath) {
    std::error_code ec;
    bool folder=std::filesystem::is_directory(oldPath,ec);
    auto affected=[&](const std::wstring& path) {
        return _wcsicmp(path.c_str(),oldPath.c_str())==0 ||
            (folder && path.size()>oldPath.size() && _wcsnicmp(path.c_str(),oldPath.c_str(),oldPath.size())==0 &&
            (path[oldPath.size()]==L'\\' || path[oldPath.size()]==L'/'));
    };
    std::vector<bool> unchanged;
    unchanged.reserve(documents.size());
    for(const auto& document:documents) unchanged.push_back(affected(document.path) && fileStorage::sameFileRevision(document.revision,diskFileRevision(document.path)));
    std::filesystem::rename(oldPath,newPath,ec);
    if(ec) return false;
    auto retarget=[&](std::wstring& path) {
        if(affected(path))
            path=newPath+path.substr(oldPath.size());
    };
    for(size_t index=0;index<documents.size();++index) {
        auto& document=documents[index];
        auto previousPath=document.path;
        retarget(document.path);
        if(document.path!=previousPath) {
            if(unchanged[index]) document.revision=diskFileRevision(document.path);
            configureDocumentLexer(document.edit,document.path,document.languageOverride);
            themeEditor(document.edit,document.readMode);
            refreshDocumentTab(documentIndex(document.edit));
        }
    }
    for(auto& path:recentFiles) retarget(path);
    for(auto& path:recentlyClosedFiles) retarget(path);
    retarget(lastSelectedFolder);
    auto previousSaveFolder=lastSaveFolder,previousRoot=rootFolder;
    retarget(lastSaveFolder);
    retarget(rootFolder);
    if(lastSaveFolder!=previousSaveFolder) persistLastSaveFolder();
    if(rootFolder!=previousRoot) saveRootFolder();
    retargetRecentVaults(oldPath,newPath);
    persistRecent();
    writeSession();
    updateTitle();
    return true;
}

bool permanentlyDeleteFile(const std::wstring& path) {
    if(!DeleteFileW(path.c_str())) return false;
    std::error_code ec;
    return !std::filesystem::exists(path,ec) && !ec;
}

void deleteSelected(bool permanent) {
    auto path=selectedTreePath(); if (path.empty()) return;
    std::error_code ec; if (std::filesystem::is_directory(path,ec)) { themedMessageBox(mainWindow,tr(IDS_DOC_FOLDER_DELETE_UNSUPPORTED),tr(IDS_DOC_NOTICE),MB_OK); return; }
    for (auto& d:documents) if (_wcsicmp(d.path.c_str(),path.c_str())==0) {
        themedMessageBox(mainWindow,tr(IDS_DOC_DELETE_OPEN_NOTE),tr(IDS_DOC_NOTICE),MB_OK); return;
    }
    std::wstring prompt=uiFormat(permanent?IDS_DOC_DELETE_PERMANENT_QUESTION:IDS_DOC_DELETE_TRASH_QUESTION,
        {std::filesystem::path(path).filename().wstring()});
    if (themedMessageBox(mainWindow,prompt.c_str(),permanent?tr(IDS_DOC_DELETE_PERMANENT):tr(IDS_DOC_DELETE_NOTE),MB_YESNO|MB_ICONWARNING)!=IDYES) return;
    if(permanent) {
        if(permanentlyDeleteFile(path)) refreshTree();
        else themedMessageBox(mainWindow,tr(IDS_DOC_DELETE_PERMANENT_FAILED),tr(IDS_DOC_DELETE_ERROR),MB_OK|MB_ICONERROR);
        return;
    }
    std::wstring doubleNull=path+L'\0'; doubleNull.push_back(L'\0');
    SHFILEOPSTRUCTW op{}; op.hwnd=mainWindow; op.wFunc=FO_DELETE; op.pFrom=doubleNull.c_str(); op.fFlags=FOF_ALLOWUNDO|FOF_NOCONFIRMMKDIR;
    if (SHFileOperationW(&op)==0 && !op.fAnyOperationsAborted) refreshTree();
    else themedMessageBox(mainWindow,tr(IDS_DOC_DELETE_TRASH_FAILED),tr(IDS_DOC_ERROR),MB_ICONERROR);
}
