#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include <cstdio>

int main() {
    auto base=std::filesystem::temp_directory_path()/(L"NativeNotes-tab-scroll-"+std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(base);
    sessionPath=base/L"session.bin";
    if(!LoadLibraryW(L"Scintilla.dll")) return 1;
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    HWND window=CreateWindowExW(0,L"NativeNotesWindow",L"Tab scroll",WS_OVERLAPPEDWINDOW,0,0,600,500,nullptr,nullptr,instance,nullptr);
    if(!window) return 2;
    auto fail=[&](int code) { std::fprintf(stderr,"tab scroll failure %d\n",code); DestroyWindow(window); std::filesystem::remove_all(base); return code; };
    ShowWindow(window,SW_SHOWNOACTIVATE);
    for(int i=0;i<12;++i) newDocument(L"Tab "+std::to_wstring(i)+L".md");
    HWND arrows=FindWindowExW(tabs,nullptr,UPDOWN_CLASSW,nullptr);
    if(!arrows || !IsWindowVisible(arrows)) return fail(3);
    RECT before{},after{};
    TabCtrl_GetItemRect(tabs,0,&before);
    int selected=active;
    if(!scrollTabList(tabs,-1)) return fail(4);
    TabCtrl_GetItemRect(tabs,0,&after);
    if(after.left<=before.left || active!=selected || TabCtrl_GetCurSel(tabs)!=selected) return fail(5);
    SendMessageW(tabs,WM_MOUSEWHEEL,MAKEWPARAM(0,static_cast<WORD>(-WHEEL_DELTA)),0);
    RECT wheeled{}; TabCtrl_GetItemRect(tabs,0,&wheeled);
    if(wheeled.left>=after.left || active!=selected) return fail(6);
    scrollTabList(tabs,-1);
    RECT beforeHorizontal{}; TabCtrl_GetItemRect(tabs,0,&beforeHorizontal);
    SendMessageW(tabs,WM_MOUSEHWHEEL,MAKEWPARAM(0,static_cast<WORD>(WHEEL_DELTA)),0);
    RECT horizontal{}; TabCtrl_GetItemRect(tabs,0,&horizontal);
    if(horizontal.left>=beforeHorizontal.left || active!=selected) return fail(7);
    SendMessageW(tabs,WM_MOUSEWHEEL,MAKEWPARAM(0,static_cast<WORD>(WHEEL_DELTA)),0);
    RECT up{}; TabCtrl_GetItemRect(tabs,0,&up);
    if(up.left<=horizontal.left || active!=selected) return fail(9);
    for(int i=0;i<2;++i) {
        bool prior=dark;
        SendMessageW(window,WM_COMMAND,ID_THEME,0);
        RedrawWindow(arrows,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ERASE);
        HDC dc=GetDC(arrows);
        COLORREF background=GetPixel(dc,4,4);
        ReleaseDC(arrows,dc);
        if(dark==prior || background!=(dark?RGB(32,32,32):RGB(236,236,236))) return fail(10);
    }
    for(int i=11;i>1;--i) closeDocument(i);
    if(scrollTabList(tabs,1)) return fail(8);
    DestroyWindow(window);
    std::filesystem::remove_all(base);
    return 0;
}
