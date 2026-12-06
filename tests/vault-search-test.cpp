#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "VaultSearch.h"
#include <cstdio>

static bool awaitRows(HWND window,int expected) {
    DWORD until=GetTickCount()+10000;
    bool finished=false;
    while(GetTickCount()<until) {
        MSG message{};
        while(PeekMessageW(&message,window,WM_APP+6,WM_APP+7,PM_REMOVE)) {
            if(message.message==WM_APP+7) finished=true;
            DispatchMessageW(&message);
        }
        if(finished && TreeView_GetCount(vaultResultsTree)==expected) return true;
        Sleep(10);
    }
    return false;
}
static void navigate(HWND window) {
    MSG message{};
    while(PeekMessageW(&message,window,WM_APP+8,WM_APP+8,PM_REMOVE)) DispatchMessageW(&message);
}
static bool awaitCompletion(HWND window,DWORD timeoutMs) {
    DWORD until=GetTickCount()+timeoutMs;
    while(GetTickCount()<until) {
        MSG message{};
        while(PeekMessageW(&message,window,WM_APP+6,WM_APP+7,PM_REMOVE)) {
            bool complete=message.message==WM_APP+7;
            DispatchMessageW(&message);
            if(complete) return true;
        }
        Sleep(10);
    }
    return false;
}

int main() {
    auto instance=GetModuleHandleW(nullptr);
    if(!LoadLibraryW(L"Scintilla.dll")) return 1;
    auto root=std::filesystem::temp_directory_path()/(L"NativeNotes-vault-search-"+std::to_wstring(GetCurrentProcessId()));
    if(std::filesystem::exists(root)) return 2;
    std::filesystem::create_directories(root/L"sub");
    { std::ofstream(root/L"open.md")<<"old text\n";
      std::ofstream(root/L"sub"/L"nested.txt")<<"needle nested\n";
      std::ofstream(root/L"hidden.md")<<"needle hidden\n";
      std::ofstream(root/L"image.png")<<"needle image\n";
      std::ofstream(root/L"noextension")<<"needle extensionless\n";
      std::ofstream(root/L"cache.sst")<<"needle cache\n";
      std::ofstream(root/L"long-line.html")<<std::string(120,'a')<<"targetword"<<std::string(90,'b')<<"\n";
      std::ofstream binary(root/L"binary.txt",std::ios::binary);
      binary<<"needle before NUL"; binary.put('\0'); binary<<"needle after NUL\n";
      std::ofstream large(root/L"large.txt",std::ios::binary);
      large<<"needle too large\n"; large.seekp(5*1024*1024); large.put('x'); }
    {
        std::ofstream bom(root/L"UTF8-BOM-test.md",std::ios::binary);
        auto body=utf8(L"# UTF-8 BOM 테스트\n다음 줄 테스트\n");
        bom.write("\xef\xbb\xbf",3); bom.write(body.data(),static_cast<std::streamsize>(body.size()));
        std::wstring utf16=L"# UTF-16 테스트\n";
        std::ofstream le(root/L"UTF16-LE-test.md",std::ios::binary);
        le.write("\xff\xfe",2);
        le.write(reinterpret_cast<const char*>(utf16.data()),static_cast<std::streamsize>(utf16.size()*sizeof(wchar_t)));
        std::ofstream be(root/L"UTF16-BE-test.md",std::ios::binary);
        be.write("\xfe\xff",2);
        for(wchar_t ch:utf16) { be.put(static_cast<char>(ch>>8)); be.put(static_cast<char>(ch&0xff)); }
    }
    SetFileAttributesW((root/L"hidden.md").c_str(),FILE_ATTRIBUTE_HIDDEN);
    hiddenItemsMode.store(HiddenItemsMode::Hide);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc;
    RegisterClassW(&bar);
    WNDCLASSW window{}; window.hInstance=instance; window.lpszClassName=L"NativeNotesWindow"; window.lpfnWndProc=windowProc;
    RegisterClassW(&window);
    HWND h=CreateWindowExW(0,L"NativeNotesWindow",L"Search test",WS_OVERLAPPEDWINDOW,0,0,800,600,nullptr,nullptr,instance,nullptr);
    if(!h) return 3;
    ShowWindow(h,SW_SHOWNOACTIVATE);
    rootFolder=root.wstring();
    if(!loadFile((root/L"open.md").wstring())) return 4;
    sci(documents[active].edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("needle first\nneedle second\nneedleish\n"));
    if(!documents[active].dirty) return 5;
    showVaultSearch();
    if(GetFocus()!=filterBox || findVisible) return 18;
    SetWindowTextW(filterBox,L"needle"); KillTimer(h,3); runVaultSearch();
    if(!awaitRows(h,6)) return 6; // two file groups, four hits
    if(IsWindowVisible(tree) || !IsWindowVisible(vaultResultsTree)) return 7;
    findWord=true; runVaultSearch();
    if(!awaitRows(h,5)) return 14;
    findWord=false; findCase=true; SetWindowTextW(filterBox,L"NEEDLE"); KillTimer(h,3); runVaultSearch();
    if(!awaitRows(h,0)) return 15;
    findCase=false; findRegex=true; SetWindowTextW(filterBox,L"needle (first|nested)"); KillTimer(h,3); runVaultSearch();
    if(!awaitRows(h,4)) return 16;
    findRegex=false; SetWindowTextW(filterBox,L"needle"); KillTimer(h,3); runVaultSearch();
    if(!awaitRows(h,6)) return 17;
    auto first=TreeView_GetRoot(vaultResultsTree);
    auto hit=TreeView_GetChild(vaultResultsTree,first);
    if(!hit) return 8;
    TreeView_SelectItem(vaultResultsTree,hit);
    navigate(h);
    if(active<0 || documents[active].path.empty()) return 9;
    auto selection=sci(documents[active].edit,SCI_GETSELTEXT);
    std::string selected(static_cast<size_t>(selection)+1,'\0');
    sci(documents[active].edit,SCI_GETSELTEXT,0,reinterpret_cast<LPARAM>(selected.data()));
    if(selected.c_str()!=std::string("needle")) return 10;
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    if(!readMode) return 11;
    auto second=TreeView_GetNextSibling(vaultResultsTree,first);
    TreeView_SelectItem(vaultResultsTree,TreeView_GetChild(vaultResultsTree,second));
    navigate(h);
    TreeView_SelectItem(vaultResultsTree,hit);
    navigate(h);
    if(!readMode || !IsWindowVisible(preview)) return 12;
    SendMessageW(h,WM_COMMAND,ID_VAULT_BACK,0);
    if(vaultSearchVisible() || !IsWindowVisible(tree)) return 13;
    SetWindowTextW(filterBox,L"nested");
    SendMessageW(filterBox,WM_KEYDOWN,VK_RETURN,0);
    if(!vaultSearchVisible() || GetFocus()!=filterBox || findVisible) return 19;
    KillTimer(h,3); runVaultSearch();
    if(!awaitRows(h,2)) return 20;
    SetWindowTextW(filterBox,L"테스트"); KillTimer(h,3); runVaultSearch();
    if(!awaitRows(h,3)) return 22; // UTF-8 BOM 파일의 두 줄만 검색됨. UTF-16 파일은 제외됨.
    auto bomGroup=TreeView_GetRoot(vaultResultsTree);
    auto bomFirst=TreeView_GetChild(vaultResultsTree,bomGroup);
    auto bomSecond=TreeView_GetNextSibling(vaultResultsTree,bomFirst);
    if(!bomFirst || !bomSecond) return 23;
    TreeView_SelectItem(vaultResultsTree,bomFirst); navigate(h);
    if(active<0 || !documents[active].bom || readMode ||
       sci(documents[active].edit,SCI_GETSELECTIONSTART)!=static_cast<LRESULT>(utf8(L"# UTF-8 BOM ").size())) return 24;
    auto selectedBom=sci(documents[active].edit,SCI_GETSELTEXT);
    std::string bomSelection(static_cast<size_t>(selectedBom)+1,'\0');
    sci(documents[active].edit,SCI_GETSELTEXT,0,reinterpret_cast<LPARAM>(bomSelection.data()));
    if(std::string(bomSelection.c_str())!=utf8(L"테스트")) return 25;
    TreeView_SelectItem(vaultResultsTree,bomSecond); navigate(h);
    if(sci(documents[active].edit,SCI_GETSELECTIONSTART)!=
       static_cast<LRESULT>(utf8(L"# UTF-8 BOM 테스트\n다음 줄 ").size())) return 26;
    SetWindowTextW(filterBox,L"targetword"); KillTimer(h,3); runVaultSearch();
    if(!awaitRows(h,2)) return 27;
    auto longGroup=TreeView_GetRoot(vaultResultsTree);
    auto longHit=TreeView_GetChild(vaultResultsTree,longGroup);
    wchar_t shown[256]{};
    TVITEMW item{}; item.mask=TVIF_TEXT; item.hItem=longHit; item.pszText=shown; item.cchTextMax=256;
    if(!TreeView_GetItem(vaultResultsTree,&item) || wcsstr(shown,L"…")!=shown+3 || !wcsstr(shown,L"targetword")) return 28;
    wchar_t tooltip[512]{};
    NMTVGETINFOTIPW info{}; info.hdr.hwndFrom=vaultResultsTree; info.hdr.code=TVN_GETINFOTIPW;
    info.hItem=longHit; info.pszText=tooltip; info.cchTextMax=512;
    handleVaultSearchNotify(&info.hdr);
    if(std::wstring(tooltip)!=std::wstring(120,L'a')+L"targetword"+std::wstring(90,L'b')) return 29;
    RECT resultsRect{},toggleRect{},filterRect{};
    GetWindowRect(vaultResultsTree,&resultsRect); GetWindowRect(sidebarToggle,&toggleRect);
    GetWindowRect(filterBox,&filterRect);
    if(resultsRect.right>=toggleRect.left || std::abs(resultsRect.left-filterRect.left)>3) return 30;
    wchar_t benchRoot[MAX_PATH]{};
    if(GetEnvironmentVariableW(L"NATIVENOTES_BENCH_ROOT",benchRoot,MAX_PATH)>0) {
        rootFolder=benchRoot;
        SetWindowTextW(filterBox,L"__NativeNotesSearchBenchmark_447731__");
        KillTimer(h,3);
        DWORD started=GetTickCount();
        runVaultSearch();
        bool completed=awaitCompletion(h,180000);
        std::fwprintf(stderr,L"Documents search finished=%d elapsed_ms=%lu status=%ls\n",
                      completed,GetTickCount()-started,vaultSearchStatusLine().c_str());
        if(!completed) return 21;
    }
    DestroyWindow(h);
    std::filesystem::remove_all(root);
    std::puts("vault search flow passed");
    return 0;
}
