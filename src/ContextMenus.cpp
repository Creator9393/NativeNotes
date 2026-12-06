#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/MenuUiStrings.h"
#include "DialogAppearance.h"
#include "ContextMenus.h"
#include "AppState.h"
#include "Theme.h"
#include "Documents.h"
#include "FileTree.h"
#include "FindReplace.h"
#include "MarkdownPreview.h"
#include "NoteLinks.h"
#include "SettingsSession.h"
#include "TextUtil.h"
#include "Ids.h"
#include "../resources/FormatStrings.h"
#include "Scintilla.h"
#include "WebSearch.h"
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <filesystem>
#include <vector>
#include <cstring>
#include <algorithm>
#include <optional>

namespace {
constexpr UINT OPEN_ITEM=5001, SHOW_LOCATION=5002, COPY_PATH=5003, TOGGLE_FOLDER=5004, MOVE_FILE=5005;
constexpr UINT NEW_ROOT_NOTE=5040, NEW_ROOT_FOLDER=5041, OPEN_ROOT_FOLDER=5042, REFRESH_ROOT=5043;
constexpr UINT PICK_VAULT=5050, RECENT_VAULT_BASE=5060, OPEN_AS_VAULT=5070;
constexpr UINT SEARCH_SELECTION=5010, OPEN_LINK=5020, COPY_LINK=5021;
constexpr UINT SPELLCHECK_LATER=5030;
constexpr UINT WEB_SEARCH_BASE=5200;

int presentMenu(HMENU menu,POINT point) {
    size_t labelStart=menuLabels.size();
    styleMenuItems(menu);
    if(menuBrush) {
        MENUINFO appearance{}; appearance.cbSize=sizeof(appearance); appearance.fMask=MIM_BACKGROUND;
        appearance.hbrBack=menuBrush; SetMenuInfo(menu,&appearance);
    }
    int command=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,point.x,point.y,0,mainWindow,nullptr);
    DestroyMenu(menu);
    menuLabels.resize(labelStart);
    return command;
}

bool copyText(const std::wstring& text) {
    if(!OpenClipboard(mainWindow)) return false;
    if(!EmptyClipboard()) { CloseClipboard(); return false; }
    auto size=(text.size()+1)*sizeof(wchar_t);
    HGLOBAL data=GlobalAlloc(GMEM_MOVEABLE,size);
    if(!data) { CloseClipboard(); return false; }
    auto* target=static_cast<wchar_t*>(GlobalLock(data));
    if(!target) { GlobalFree(data); CloseClipboard(); return false; }
    memcpy(target,text.c_str(),size);
    GlobalUnlock(data);
    if(!SetClipboardData(CF_UNICODETEXT,data)) { GlobalFree(data); CloseClipboard(); return false; }
    CloseClipboard();
    return true;
}

std::wstring previewSelection(HWND view) {
    CHARRANGE range{}; SendMessageW(view,EM_EXGETSEL,0,reinterpret_cast<LPARAM>(&range));
    if(range.cpMax<=range.cpMin) return L"";
    std::wstring text(static_cast<size_t>(range.cpMax-range.cpMin)+1,L'\0');
    auto length=SendMessageW(view,EM_GETSELTEXT,0,reinterpret_cast<LPARAM>(text.data()));
    text.resize(static_cast<size_t>(length));
    return text;
}

const PreviewAction* previewLinkAt(HWND view,POINT screen) {
    POINT local=screen; ScreenToClient(view,&local);
    POINTL point{local.x,local.y};
    LONG position=static_cast<LONG>(SendMessageW(view,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&point)));
    for(const auto& action:previewActions)
        if(!action.checkbox && position>=action.range.cpMin && position<action.range.cpMax) return &action;
    return nullptr;
}

void searchSelectedText(const std::wstring& text) {
    if(text.empty()) return;
    showFind(false);
    SetWindowTextW(findBox,text.c_str());
}
}

HMENU buildTreeContextMenu(bool folder) {
    HMENU menu=CreatePopupMenu();
    if(folder) {
        AppendMenuW(menu,MF_STRING,TOGGLE_FOLDER,tr(IDS_MUI_CONTEXT_TOGGLE_FOLDER));
        AppendMenuW(menu,MF_STRING,OPEN_AS_VAULT,tr(IDS_MUI_CONTEXT_FOLDER_AS_VAULT));
        AppendMenuW(menu,MF_STRING,ID_RENAME,tr(IDS_MUI_CONTEXT_RENAME));
    } else {
        AppendMenuW(menu,MF_STRING,OPEN_ITEM,tr(IDS_MUI_CONTEXT_OPEN_NEW_TAB));
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
        AppendMenuW(menu,MF_STRING,ID_RENAME,tr(IDS_MUI_CONTEXT_RENAME));
        AppendMenuW(menu,MF_STRING,MOVE_FILE,tr(IDS_MUI_CONTEXT_MOVE_FOLDER));
    }
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,MF_STRING,SHOW_LOCATION,folder?tr(IDS_MUI_CONTEXT_SHOW_FOLDER):tr(IDS_MUI_CONTEXT_SHOW_FILE));
    AppendMenuW(menu,MF_STRING,COPY_PATH,tr(IDS_MUI_CONTEXT_COPY_PATH));
    if(!folder) {
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
        AppendMenuW(menu,MF_STRING,ID_DELETE,tr(IDS_MUI_CONTEXT_TRASH));
        AppendMenuW(menu,MF_STRING,ID_DELETE_FOREVER,tr(IDS_MUI_CONTEXT_DELETE));
    }
    return menu;
}

HMENU buildVaultHeaderMenu() {
    HMENU menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING,PICK_VAULT,tr(IDS_MUI_PICK_VAULT));
    HMENU recent=CreatePopupMenu();
    const auto& paths=recentVaults();
    if(paths.empty()) AppendMenuW(recent,MF_STRING|MF_GRAYED,0,tr(IDS_MUI_NO_RECENT_VAULTS));
    for(size_t i=0;i<paths.size();++i)
        AppendMenuW(recent,MF_STRING|(_wcsicmp(paths[i].c_str(),rootFolder.c_str())==0?MF_CHECKED:0),
                    RECENT_VAULT_BASE+static_cast<UINT>(i),paths[i].c_str());
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(recent),tr(IDS_MUI_RECENT_VAULTS));
    return menu;
}
void showVaultHeaderMenu(POINT point) {
    int command=presentMenu(buildVaultHeaderMenu(),point);
    if(command==PICK_VAULT) chooseFolder();
    else if(command>=static_cast<int>(RECENT_VAULT_BASE) && static_cast<size_t>(command-static_cast<int>(RECENT_VAULT_BASE))<recentVaults().size()) {
        auto path=recentVaults()[command-RECENT_VAULT_BASE];
        std::error_code ec;
        if(std::filesystem::is_directory(path,ec)) openVaultFolder(path);
        else {
            std::wstring prompt=uiFormat(IDS_MUI_VAULT_REMOVE_RECENT_QUESTION,{path});
            if(themedMessageBox(mainWindow,prompt.c_str(),tr(IDS_MUI_RECENT_VAULTS),MB_YESNO|MB_ICONWARNING)==IDYES)
                removeRecentVault(path);
        }
    }
}

HMENU buildEmptyTreeContextMenu() {
    HMENU menu=CreatePopupMenu();
    bool available=!rootFolder.empty() && std::filesystem::is_directory(rootFolder);
    UINT state=available?MF_STRING:MF_STRING|MF_GRAYED;
    AppendMenuW(menu,state,NEW_ROOT_NOTE,tr(IDS_MUI_NEW_NOTE));
    AppendMenuW(menu,state,NEW_ROOT_FOLDER,tr(IDS_MUI_NEW_FOLDER));
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,state,OPEN_ROOT_FOLDER,tr(IDS_MUI_OPEN_ROOT_FOLDER));
    AppendMenuW(menu,MF_STRING,REFRESH_ROOT,tr(IDS_MUI_REFRESH));
    return menu;
}

std::wstring createRootNoteFile() {
    if(rootFolder.empty() || !std::filesystem::is_directory(rootFolder)) return L"";
    for(int number=1;number<10000;++number) {
        auto name=(number==1?uiText(IDS_MUI_NEW_NOTE):uiFormat(IDS_MUI_NUMBERED_NAME,{uiText(IDS_MUI_NEW_NOTE),std::to_wstring(number)}))+L".md";
        auto path=(std::filesystem::path(rootFolder)/name).wstring();
        HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file!=INVALID_HANDLE_VALUE) { CloseHandle(file); return path; }
        if(GetLastError()!=ERROR_FILE_EXISTS && GetLastError()!=ERROR_ALREADY_EXISTS) return L"";
    }
    return L"";
}

std::wstring createRootSubfolder() {
    if(rootFolder.empty() || !std::filesystem::is_directory(rootFolder)) return L"";
    for(int number=1;number<10000;++number) {
        auto name=number==1?uiText(IDS_MUI_NEW_FOLDER):uiFormat(IDS_MUI_NUMBERED_NAME,{uiText(IDS_MUI_NEW_FOLDER),std::to_wstring(number)});
        auto path=(std::filesystem::path(rootFolder)/name).wstring();
        if(CreateDirectoryW(path.c_str(),nullptr)) return path;
        if(GetLastError()!=ERROR_ALREADY_EXISTS) return L"";
    }
    return L"";
}

HMENU buildEditorContextMenu() {
    HMENU menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING,ID_TOOL_UNDO,tr(IDS_MUI_UNDO));
    AppendMenuW(menu,MF_STRING,ID_TOOL_REDO,tr(IDS_MUI_REDO));
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,MF_STRING,ID_EDIT_CUT,tr(IDS_MUI_CUT));
    AppendMenuW(menu,MF_STRING,ID_EDIT_COPY,tr(IDS_MUI_COPY));
    AppendMenuW(menu,MF_STRING,ID_EDIT_PASTE,tr(IDS_MUI_PASTE));
    AppendMenuW(menu,MF_STRING,ID_EDIT_SELECT_ALL,tr(IDS_MUI_SELECT_ALL));
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,MF_STRING,SEARCH_SELECTION,tr(IDS_MUI_CONTEXT_FIND_SELECTION));
    HMENU web=CreatePopupMenu();
    if(webSearchSites.empty()) AppendMenuW(web,MF_STRING|MF_GRAYED,0,tr(IDS_MUI_CONTEXT_NO_SEARCH_SITES));
    for(size_t i=0;i<webSearchSites.size();++i)
        AppendMenuW(web,MF_STRING,WEB_SEARCH_BASE+static_cast<UINT>(i),webSearchSites[i].name.c_str());
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(web),tr(IDS_MUI_CONTEXT_WEB_SEARCH));
    AppendMenuW(menu,MF_STRING,ID_GO_TO_LINE,tr(IDS_MUI_CONTEXT_GOTO_LINE));
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,MF_STRING,ID_BOLD,tr(IDS_MUI_BOLD));
    AppendMenuW(menu,MF_STRING,ID_ITALIC,wikiUiText(IDS_FORMAT_ITALIC).c_str());
    AppendMenuW(menu,MF_STRING,ID_STRIKE,wikiUiText(IDS_FORMAT_STRIKE).c_str());
    AppendMenuW(menu,MF_STRING,ID_INLINE_CODE,wikiUiText(IDS_FORMAT_INLINE_CODE).c_str());
    AppendMenuW(menu,MF_STRING,ID_LIST,tr(IDS_MUI_CONTEXT_TOGGLE_LIST));
    AppendMenuW(menu,MF_STRING,ID_CHECKBOX,tr(IDS_MUI_CONTEXT_TOGGLE_CHECKBOX));
    AppendMenuW(menu,MF_STRING,ID_LINK,tr(IDS_MUI_CONTEXT_INSERT_LINK));
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,MF_GRAYED|MF_STRING,SPELLCHECK_LATER,tr(IDS_MUI_CONTEXT_SPELLCHECK_LATER));
    return menu;
}

HMENU buildPreviewContextMenu(bool hasLink) {
    HMENU menu=CreatePopupMenu();
    if(hasLink) {
        AppendMenuW(menu,MF_STRING,OPEN_LINK,tr(IDS_MUI_CONTEXT_OPEN_LINK));
        AppendMenuW(menu,MF_STRING,COPY_LINK,tr(IDS_MUI_CONTEXT_COPY_LINK));
        AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    }
    AppendMenuW(menu,MF_STRING,ID_EDIT_COPY,tr(IDS_MUI_COPY));
    AppendMenuW(menu,MF_STRING,ID_EDIT_SELECT_ALL,tr(IDS_MUI_SELECT_ALL));
    AppendMenuW(menu,MF_STRING,SEARCH_SELECTION,tr(IDS_MUI_CONTEXT_FIND_SELECTION));
    return menu;
}

bool moveTreeFileToFolder(const std::wstring& path,const std::wstring& folder) {
    std::error_code ec;
    if(!std::filesystem::is_regular_file(path,ec) || !std::filesystem::is_directory(folder,ec)) return false;
    auto destination=(std::filesystem::path(folder)/std::filesystem::path(path).filename()).wstring();
    if(_wcsicmp(path.c_str(),destination.c_str())==0) return true;
    if(std::filesystem::exists(destination,ec)) return false;
    for(size_t i=0;i<documents.size();++i)
        if(_wcsicmp(documents[i].path.c_str(),path.c_str())==0 && documents[i].dirty && !confirmSave(static_cast<int>(i))) return false;
    if(!MoveFileExW(path.c_str(),destination.c_str(),MOVEFILE_COPY_ALLOWED|MOVEFILE_WRITE_THROUGH)) return false;
    for(auto& document:documents)
        if(_wcsicmp(document.path.c_str(),path.c_str())==0) document.path=destination;
    recentFiles.erase(std::remove_if(recentFiles.begin(),recentFiles.end(),[&](const auto& recent){return _wcsicmp(recent.c_str(),path.c_str())==0;}),recentFiles.end());
    rememberRecent(destination);
    updateTitle();
    if(tree) refreshTree();
    writeSession();
    return true;
}

void showTreeContextMenu(const std::wstring& path,POINT point) {
    if(path.empty()) {
        int command=presentMenu(buildEmptyTreeContextMenu(),point);
        if(command==NEW_ROOT_NOTE) {
            auto created=createRootNoteFile();
            if(created.empty()) themedMessageBox(mainWindow,tr(IDS_MUI_NEW_NOTE_FAILED),tr(IDS_MUI_NEW_NOTE),MB_ICONWARNING);
            else { refreshTree(); loadFile(created); }
        } else if(command==NEW_ROOT_FOLDER) {
            auto created=createRootSubfolder();
            if(created.empty()) themedMessageBox(mainWindow,tr(IDS_MUI_NEW_FOLDER_FAILED),tr(IDS_MUI_NEW_FOLDER),MB_ICONWARNING);
            else refreshTree();
        } else if(command==OPEN_ROOT_FOLDER && !rootFolder.empty())
            ShellExecuteW(mainWindow,L"open",rootFolder.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
        else if(command==REFRESH_ROOT) refreshTree(true);
        return;
    }
    std::error_code ec;
    bool folder=std::filesystem::is_directory(path,ec);
    HMENU menu=buildTreeContextMenu(folder);
    int command=presentMenu(menu,point);
    if(command==OPEN_ITEM) loadFile(path);
    else if(command==OPEN_AS_VAULT) openVaultFolder(path);
    else if(command==TOGGLE_FOLDER) {
        auto item=TreeView_GetSelection(tree);
        if(item) TreeView_Expand(tree,item,TVE_TOGGLE);
    } else if(command==MOVE_FILE) {
        BROWSEINFOW browse{}; browse.hwndOwner=mainWindow; browse.lpszTitle=tr(IDS_MUI_PICK_MOVE_FOLDER);
        browse.ulFlags=BIF_RETURNONLYFSDIRS;
        PIDLIST_ABSOLUTE chosen=SHBrowseForFolderW(&browse);
        if(chosen) {
            wchar_t folderPath[MAX_PATH]{};
            bool valid=SHGetPathFromIDListW(chosen,folderPath)!=FALSE;
            CoTaskMemFree(chosen);
            if(valid && !moveTreeFileToFolder(path,folderPath))
                themedMessageBox(mainWindow,tr(IDS_MUI_MOVE_FILE_FAILED),tr(IDS_MUI_MOVE_TO_FOLDER),MB_ICONWARNING);
        }
    } else if(command==SHOW_LOCATION) {
        auto location=folder?std::filesystem::path(path):std::filesystem::path(path).parent_path();
        ShellExecuteW(mainWindow,L"open",location.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
    } else if(command==COPY_PATH) copyText(path);
    else if(command) SendMessageW(mainWindow,WM_COMMAND,command,0);
}

void showEditorContextMenu(HWND editor,POINT point) {
    if(point.x==-1 && point.y==-1) {
        auto position=sci(editor,SCI_GETCURRENTPOS);
        point.x=static_cast<LONG>(sci(editor,SCI_POINTXFROMPOSITION,0,position));
        point.y=static_cast<LONG>(sci(editor,SCI_POINTYFROMPOSITION,0,position))+20;
        ClientToScreen(editor,&point);
    }
    HMENU menu=buildEditorContextMenu();
    bool selected=sci(editor,SCI_GETSELECTIONEMPTY)==0;
    if(!selected) for(int id:{ID_EDIT_CUT,ID_EDIT_COPY,static_cast<int>(SEARCH_SELECTION)}) EnableMenuItem(menu,id,MF_BYCOMMAND|MF_GRAYED);
    if(!selected) {
        for(int i=0;i<GetMenuItemCount(menu);++i) {
            wchar_t label[64]{}; GetMenuStringW(menu,i,label,64,MF_BYPOSITION);
            if(wcscmp(label,tr(IDS_MUI_CONTEXT_WEB_SEARCH))==0) { EnableMenuItem(menu,i,MF_BYPOSITION|MF_GRAYED); break; }
        }
    }
    if(!sci(editor,SCI_CANUNDO)) EnableMenuItem(menu,ID_TOOL_UNDO,MF_BYCOMMAND|MF_GRAYED);
    if(!sci(editor,SCI_CANREDO)) EnableMenuItem(menu,ID_TOOL_REDO,MF_BYCOMMAND|MF_GRAYED);
    if(!IsClipboardFormatAvailable(CF_UNICODETEXT) && !IsClipboardFormatAvailable(CF_TEXT)) EnableMenuItem(menu,ID_EDIT_PASTE,MF_BYCOMMAND|MF_GRAYED);
    int command=presentMenu(menu,point);
    if(command==SEARCH_SELECTION) searchSelectedText(wideUtf8(selectedEditorText(editor)));
    else if(command>=static_cast<int>(WEB_SEARCH_BASE) && static_cast<size_t>(command-static_cast<int>(WEB_SEARCH_BASE))<webSearchSites.size()) {
        auto url=webSearchUrl(webSearchSites[command-WEB_SEARCH_BASE],wideUtf8(selectedEditorText(editor)));
        if(!url.empty()) ShellExecuteW(mainWindow,L"open",url.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
    }
    else if(command) SendMessageW(mainWindow,WM_COMMAND,command,0);
}

void showPreviewContextMenu(HWND view,POINT point) {
    if(point.x==-1 && point.y==-1) GetCursorPos(&point);
    std::optional<PreviewAction> link;
    if(const auto* found=previewLinkAt(view,point)) link=*found;
    HMENU menu=buildPreviewContextMenu(link.has_value());
    auto selection=previewSelection(view);
    if(selection.empty()) for(int id:{ID_EDIT_COPY,static_cast<int>(SEARCH_SELECTION)}) EnableMenuItem(menu,id,MF_BYCOMMAND|MF_GRAYED);
    int command=presentMenu(menu,point);
    if(command==COPY_LINK && link) copyText(link->url);
    else if(command==OPEN_LINK && link) {
        if(link->internal) openInternalPreviewLink(link->url,link->heading,link->broken,link->block);
        else ShellExecuteW(mainWindow,L"open",link->url.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
    } else if(command==SEARCH_SELECTION) searchSelectedText(selection);
    else if(command==ID_EDIT_COPY) SendMessageW(view,WM_COPY,0,0);
    else if(command==ID_EDIT_SELECT_ALL) SendMessageW(view,EM_SETSEL,0,-1);
}
