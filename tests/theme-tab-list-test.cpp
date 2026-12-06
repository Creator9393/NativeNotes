#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain

int main() {
    auto instance=GetModuleHandleW(nullptr);
    if(!LoadLibraryW(L"Scintilla.dll")) return 1;
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc;
    RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc;
    RegisterClassW(&wc);
    HWND h=CreateWindowExW(0,L"NativeNotesWindow",L"Theme test",WS_OVERLAPPEDWINDOW,0,0,800,600,nullptr,nullptr,instance,nullptr);
    struct Cleanup { HWND h; ~Cleanup() { if(IsWindow(h)) DestroyWindow(h); } } cleanup{h};
    if(!h || !IsWindow(tabListButton)) return 2;
    ShowWindow(h,SW_SHOWNOACTIVATE);
    for(int i=0;i<2;++i) {
        bool previous=dark;
        SendMessageW(h,WM_COMMAND,ID_THEME,0);
        HDC dc=GetDC(tabListButton);
        COLORREF background=GetPixel(dc,4,4);
        ReleaseDC(tabListButton,dc);
        if(dark==previous || background!=(dark?RGB(32,32,32):RGB(236,236,236))) return 3;
    }
    return 0;
}
