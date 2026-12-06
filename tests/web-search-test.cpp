#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "WebSearch.h"
#include "ContextMenus.h"
#include <thread>

static HWND waitSettings() {
    for(int i=0;i<300;++i) { HWND dialog=FindWindowW(L"#32770",L"NativeNotes 설정"); if(dialog) return dialog; Sleep(10); }
    return nullptr;
}

static HMENU webSubmenu(HMENU menu) {
    for(int i=0;i<GetMenuItemCount(menu);++i) {
        wchar_t label[80]{}; GetMenuStringW(menu,i,label,80,MF_BYPOSITION);
        if(wcscmp(label,L"웹에서 검색")==0) return GetSubMenu(menu,i);
    }
    return nullptr;
}

int main() {
    if(webSearchSites.size()!=3 || webSearchSites[0].name!=L"Google" ||
       webSearchSites[1].name!=L"네이버 사전" || webSearchSites[2].name!=L"위키백과") return 1;
    WebSearchSite sample{L"시험",L"https://example.com/?q={q}"};
    if(webSearchUrl(sample,L"한글 a&b?#")!=L"https://example.com/?q=%ED%95%9C%EA%B8%80%20a%26b%3F%23") return 2;
    if(validWebSearchSite({L"위험",L"javascript:alert({q})"}) || validWebSearchSite({L"누락",L"https://example.com"})) return 3;
    auto base=std::filesystem::temp_directory_path()/(L"NativeNotes-web-search-"+std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(base);
    sessionPath=base/L"session.bin";
    if(!LoadLibraryW(L"Scintilla.dll")) return 4;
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
    HWND window=CreateWindowExW(0,L"NativeNotesWindow",L"Web search test",WS_OVERLAPPEDWINDOW,0,0,800,600,nullptr,menu,instance,nullptr);
    if(!window) return 5;
    ShowWindow(window,SW_SHOWNOACTIVATE);
    std::thread driver([] {
        HWND dialog=waitSettings(); if(!dialog) return;
        SendMessageW(dialog,WM_COMMAND,5103,0);
        SetWindowTextW(GetDlgItem(dialog,5161),L"시험 사이트");
        SetWindowTextW(GetDlgItem(dialog,5162),L"https://example.com/?q={q}");
        SendMessageW(dialog,WM_COMMAND,5163,0);
        PostMessageW(dialog,WM_COMMAND,5116,0);
        PostMessageW(dialog,WM_COMMAND,IDCANCEL,0);
    });
    showSettingsDialog(window); driver.join();
    if(webSearchSites.size()!=4 || webSearchSites.back().name!=L"시험 사이트") return 6;
    HMENU editor=buildEditorContextMenu(),web=webSubmenu(editor);
    if(!web || GetMenuItemCount(web)!=4) return 7;
    wchar_t label[80]{}; GetMenuStringW(web,3,label,80,MF_BYPOSITION);
    if(wcscmp(label,L"시험 사이트")!=0) return 8;
    DestroyMenu(editor);
    webSearchSites.clear(); loadWebSearchSites();
    if(webSearchSites.size()!=4 || webSearchSites.back().name!=L"시험 사이트") return 9;
    DestroyWindow(window);
    std::filesystem::remove_all(base);
    return 0;
}
