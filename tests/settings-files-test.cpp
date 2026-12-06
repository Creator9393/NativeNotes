#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include <thread>

static HWND findSettingsWindow() {
    for(int attempt=0;attempt<300;++attempt) {
        HWND dialog=FindWindowW(L"#32770",L"NativeNotes 설정");
        if(dialog) return dialog;
        Sleep(10);
    }
    return nullptr;
}

int main() {
    auto base=std::filesystem::temp_directory_path()/(L"NativeNotes-settings-files-"+std::to_wstring(GetCurrentProcessId()));
    auto vault=base/L"vault",target=base/L"target",last=base/L"last";
    std::filesystem::create_directories(vault);
    std::filesystem::create_directories(target);
    std::filesystem::create_directories(last);
    std::ofstream(vault/L"visible.md")<<"visible";
    std::ofstream(vault/L"hidden.md")<<"hidden";
    std::ofstream(vault/L"system.md")<<"system";
    SetFileAttributesW((vault/L"hidden.md").c_str(),FILE_ATTRIBUTE_HIDDEN);
    SetFileAttributesW((vault/L"system.md").c_str(),FILE_ATTRIBUTE_SYSTEM);
    sessionPath=base/L"session.bin"; rootFolder=vault.wstring(); lastSaveFolder=last.wstring();
    persistLastSaveFolder();
    hiddenItemsMode.store(HiddenItemsMode::Hide); defaultSaveFolder.clear();
    if(!LoadLibraryW(L"Scintilla.dll")) return 1;
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    HMENU menu=CreateMenu(),view=CreatePopupMenu(),symbols=CreatePopupMenu();
    for(int i=0;i<3;++i) AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(CreatePopupMenu()),L"기타");
    AppendMenuW(view,MF_STRING,ID_THEME,L"테마"); AppendMenuW(view,MF_STRING,ID_READ,L"읽기");
    AppendMenuW(view,MF_STRING,ID_VIEW_WRAP,L"자동 줄바꿈");
    AppendMenuW(view,MF_POPUP,reinterpret_cast<UINT_PTR>(symbols),L"기호 보기");
    AppendMenuW(view,MF_STRING,ID_VIEW_ALWAYS_ON_TOP,L"항상 위");
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(view),L"보기");
    HWND window=CreateWindowExW(0,L"NativeNotesWindow",L"Settings files test",WS_OVERLAPPEDWINDOW,0,0,800,600,nullptr,menu,instance,nullptr);
    if(!window) return 2;
    ShowWindow(window,SW_SHOWNOACTIVATE);
    if(TreeView_GetCount(tree)!=1) return 3;
    auto editSettings=[&](int mode,const std::wstring& folder,bool apply) {
        std::thread driver([&] {
            HWND dialog=findSettingsWindow(); if(!dialog) return;
            SendMessageW(dialog,WM_COMMAND,5102,0);
            SendMessageW(GetDlgItem(dialog,5140),CB_SETCURSEL,mode,0);
            SetWindowTextW(GetDlgItem(dialog,5141),folder.c_str());
            if(apply) PostMessageW(dialog,WM_COMMAND,5116,0);
            PostMessageW(dialog,WM_COMMAND,IDCANCEL,0);
        });
        showSettingsDialog(window); driver.join();
    };
    editSettings(1,target.wstring(),true);
    if(hiddenItemsMode.load()!=HiddenItemsMode::Show || TreeView_GetCount(tree)!=3 || defaultSaveFolder!=target.wstring()) return 4;
    auto expected=(last/L"새 노트").wstring();
    if(saveDialogInitialPath()!=expected) return 5;
    hiddenItemsMode.store(HiddenItemsMode::Hide); defaultSaveFolder.clear();
    loadSettings(); refreshTree();
    if(hiddenItemsMode.load()!=HiddenItemsMode::Show || defaultSaveFolder!=target.wstring() || TreeView_GetCount(tree)!=3) return 6;
    editSettings(2,L"",false);
    if(hiddenItemsMode.load()!=HiddenItemsMode::Show || defaultSaveFolder!=target.wstring() || TreeView_GetCount(tree)!=3) return 7;
    editSettings(2,target.wstring(),true);
    if(hiddenItemsMode.load()!=HiddenItemsMode::Hide || TreeView_GetCount(tree)!=1) return 8;
    editSettings(0,L"",true);
    if(hiddenItemsMode.load()!=HiddenItemsMode::FollowExplorer ||
       TreeView_GetCount(tree)!=(explorerShowsHiddenItems()?3:1) || !defaultSaveFolder.empty() ||
       saveDialogInitialPath()!=(last/L"새 노트").wstring()) return 9;
    DestroyWindow(window);
    SetFileAttributesW((vault/L"hidden.md").c_str(),FILE_ATTRIBUTE_NORMAL);
    SetFileAttributesW((vault/L"system.md").c_str(),FILE_ATTRIBUTE_NORMAL);
    std::filesystem::remove_all(base);
    return 0;
}
