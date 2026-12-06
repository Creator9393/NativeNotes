#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "ContextMenus.h"

static bool hasMenuItem(HMENU menu,const wchar_t* name) {
    for(int i=0;i<GetMenuItemCount(menu);++i) {
        wchar_t label[256]{}; GetMenuStringW(menu,i,label,256,MF_BYPOSITION);
        if(wcscmp(label,name)==0) return true;
    }
    return false;
}

int main() {
    auto base=std::filesystem::temp_directory_path()/(L"NativeNotes-vault-folder-test-"+std::to_wstring(GetCurrentProcessId()));
    auto first=base/L"first",child=first/L"child",second=base/L"second";
    std::filesystem::create_directories(child); std::filesystem::create_directory(second);
    sessionPath=base/L"session.bin";
    auto instance=GetModuleHandleW(nullptr);
    if(!LoadLibraryW(L"Scintilla.dll")) return 1;
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    HWND window=CreateWindowExW(0,L"NativeNotesWindow",L"Vault folder test",WS_OVERLAPPEDWINDOW,0,0,800,600,nullptr,nullptr,instance,nullptr);
    if(!window) return 2;
    ShowWindow(window,SW_SHOWNOACTIVATE);
    HMENU treeMenu=buildTreeContextMenu(true);
    bool folderOption=hasMenuItem(treeMenu,L"이 폴더를 보관함으로 열기"); DestroyMenu(treeMenu);
    if(!folderOption || !openVaultFolder(first.wstring()) || rootFolder!=first.wstring()) return 3;
    newDocument(L"열린 탭.md");
    { std::ofstream file(child/L"opened.md"); file<<"content\n"; }
    if(!loadFile((child/L"opened.md").wstring())) return 13;
    rememberRecentVault(child.wstring());
    auto folderItem=findTreePath(TreeView_GetRoot(tree),child.wstring());
    if(!folderItem) return 14;
    TreeView_SelectItem(tree,folderItem);
    NMTVKEYDOWN f2{}; f2.hdr.hwndFrom=tree; f2.hdr.code=TVN_KEYDOWN; f2.wVKey=VK_F2;
    SendMessageW(window,WM_NOTIFY,0,reinterpret_cast<LPARAM>(&f2));
    HWND editor=TreeView_GetEditControl(tree);
    if(!editor) return 15;
    SetFocus(editor);
    SetWindowTextW(editor,L"renamed");
    SendMessageW(editor,WM_KEYDOWN,VK_RETURN,0);
    child=first/L"renamed";
    if(!std::filesystem::is_directory(child) || documents[active].path!=(child/L"opened.md").wstring() ||
       std::find(recentVaults().begin(),recentVaults().end(),child.wstring())==recentVaults().end()) return 16;
    MSG pending{}; while(PeekMessageW(&pending,window,WM_APP+1,WM_APP+1,PM_REMOVE)) DispatchMessageW(&pending);
    int tabCount=static_cast<int>(documents.size());
    if(!openVaultFolder(child.wstring()) || documents.size()!=static_cast<size_t>(tabCount) || rootFolder!=child.wstring()) return 4;
    if(parentVaultFolder()!=first.wstring() || !openParentVaultFolder() || rootFolder!=first.wstring()) return 5;
    if(!openVaultFolder(second.wstring()) || documents.size()!=static_cast<size_t>(tabCount)) return 6;
    HMENU header=buildVaultHeaderMenu();
    HMENU recent=GetSubMenu(header,1);
    bool recentOption=hasMenuItem(header,L"최근 보관함") && recent && GetMenuItemCount(recent)>=3;
    DestroyMenu(header);
    if(!recentOption || recentVaults().front()!=second.wstring()) return 7;
    loadRecentVaults();
    if(recentVaults().size()<3 || recentVaults().front()!=second.wstring()) return 8;
    rootFolder.clear(); loadRootFolder();
    if(rootFolder!=second.wstring() || !std::filesystem::exists(base/L"recent-vaults.bin")) return 9;
    if(openVaultFolder((base/L"missing").wstring()) || rootFolder!=second.wstring()) return 10;
    auto missing=(base/L"없어진폴더").wstring();
    rememberRecentVault(missing); loadRecentVaults();
    if(recentVaults().empty() || recentVaults().front()!=missing) return 11;
    removeRecentVault(missing); loadRecentVaults();
    if(std::find(recentVaults().begin(),recentVaults().end(),missing)!=recentVaults().end()) return 12;
    DestroyWindow(window);
    std::filesystem::remove_all(base);
    return 0;
}
