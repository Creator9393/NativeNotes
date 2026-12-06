#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include <cstdio>

int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_TAB_CLASSES|ICC_BAR_CLASSES}; InitCommonControlsEx(&controls);
    auto instance=GetModuleHandleW(nullptr);
    auto folder=std::filesystem::temp_directory_path()/(L"NativeNotes-file-menu-test-"+std::to_wstring(GetCurrentProcessId()));
    if(std::filesystem::exists(folder)) return 2;
    std::filesystem::create_directories(folder);
    sessionPath=folder/L"session.bin"; rootFolder.clear();
    mainWindow=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,700,500,nullptr,nullptr,instance,nullptr);
    tabs=CreateWindowExW(0,WC_TABCONTROLW,L"",WS_CHILD,0,0,100,30,mainWindow,nullptr,instance,nullptr);
    statusBar=CreateWindowExW(0,STATUSCLASSNAMEW,L"",WS_CHILD,0,0,100,20,mainWindow,nullptr,instance,nullptr);
    toolbar=CreateWindowExW(0,L"STATIC",L"",WS_CHILD,0,0,100,30,mainWindow,nullptr,instance,nullptr);
    preview=CreateWindowExW(0,L"RICHEDIT50W",L"",WS_CHILD|ES_MULTILINE|ES_READONLY,0,0,500,300,mainWindow,nullptr,instance,nullptr);
    recentMenu=CreatePopupMenu();
    if(!mainWindow || !tabs || !statusBar || !preview) return 3;
    HMENU accessMenu=CreateMenu(), accessPopup=CreatePopupMenu();
    AppendMenuW(accessMenu,MF_POPUP,reinterpret_cast<UINT_PTR>(accessPopup),L"파일(&F)");
    styleMenuItems(accessMenu);
    if(windowProc(mainWindow,WM_MENUCHAR,MAKEWPARAM(L'F',0),reinterpret_cast<LPARAM>(accessMenu))!=MAKELRESULT(0,MNC_EXECUTE)) return 16;
    DestroyMenu(accessMenu);
    for(int i=0;i<3;++i) {
        newDocument((folder/(L"note"+std::to_wstring(i)+L".md")).wstring(),"content\n");
        documents.back().dirty=true;
    }
    saveAllDocuments();
    if(documents.size()!=3 || recentFiles.size()!=3) return 4;
    for(int i=0;i<3;++i) if(documents[i].dirty || !std::filesystem::exists(folder/(L"note"+std::to_wstring(i)+L".md"))) return 5;
    selectDocument(0);
    std::thread renameInput([] {
        for(int attempt=0;attempt<200;++attempt) {
            HWND dialog=FindWindowW(nullptr,L"이름 변경");
            HWND edit=dialog?GetDlgItem(dialog,1001):nullptr;
            if(edit && GetWindow(dialog,GW_OWNER)==mainWindow && IsWindowVisible(dialog)) {
                SetWindowTextW(edit,L"renamed.md");
                SendMessageW(dialog,WM_COMMAND,IDOK,0);
                return;
            }
            Sleep(10);
        }
    });
    renameCurrent(); renameInput.join();
    if(std::filesystem::exists(folder/L"note0.md") || !std::filesystem::exists(folder/L"renamed.md") ||
       std::filesystem::path(documents[0].path).filename()!=L"renamed.md" ||
       std::any_of(recentFiles.begin(),recentFiles.end(),[&](const auto& path){return std::filesystem::path(path).filename()==L"note0.md";})) return 18;
    recentFiles.clear(); loadRecent();
    if(recentFiles.size()!=3) return 6;
    for(int i=0;i<GetMenuItemCount(recentMenu);++i) {
        MENUITEMINFOW item{}; item.cbSize=sizeof(item); item.fMask=MIIM_FTYPE|MIIM_DATA;
        if(!GetMenuItemInfoW(recentMenu,i,TRUE,&item) || !(item.fType&MFT_OWNERDRAW) || !item.dwItemData) return 17;
    }
    selectDocument(1);
    { std::ofstream changed(folder/L"note1.md",std::ios::binary|std::ios::trunc); changed<<"reloaded\n"; }
    reloadCurrent();
    char reloaded[64]{}; sci(documents[1].edit,SCI_GETTEXT,sizeof(reloaded),reinterpret_cast<LPARAM>(reloaded));
    if(std::string(reloaded)!="reloaded\n") return 12;
    RECT pinBox{}; TabCtrl_GetItemRect(tabs,1,&pinBox);
    int pinX=pinBox.right-37,pinY=(pinBox.top+pinBox.bottom)/2;
    if(tabPinHit(tabs,pinX,pinY)!=1) return 14;
    tabPaintProc(tabs,WM_LBUTTONUP,0,MAKELPARAM(pinX,pinY),0,0);
    if(!documents[0].pinned || std::filesystem::path(documents[0].path).filename()!=L"note1.md") return 15;
    writeSession();
    if(!validSessionFile(sessionPath.wstring())) return 9;
    { std::ofstream invalid(folder/L"invalid.nnsession",std::ios::binary|std::ios::trunc); invalid<<"NNS1"; }
    if(validSessionFile((folder/L"invalid.nnsession").wstring())) return 13;
    for(auto& doc:documents) DestroyWindow(doc.edit);
    documents.clear(); TabCtrl_DeleteAllItems(tabs); active=-1;
    restoreSession();
    if(documents.size()!=3 || !documents[0].pinned) return 7;
    selectDocument(0);
    closeDocuments(ID_CLOSE_UNPINNED);
    if(documents.size()!=1 || !documents[0].pinned || std::filesystem::path(documents[0].path).filename()!=L"note1.md") return 8;
    if(recentlyClosedFiles.size()!=2) return 10;
    newDocument((folder/L"extra.md").wstring(),"extra\n");
    selectDocument(0);
    closeDocuments(ID_CLOSE_RIGHT);
    if(documents.size()!=1 || !documents[0].pinned) return 11;
    DestroyWindow(mainWindow);
    std::filesystem::remove_all(folder);
    std::puts("file menu save, recent, pin restore, close passed");
    return 0;
}
