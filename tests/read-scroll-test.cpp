#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include <cstdio>

int main() {
    if(!LoadLibraryW(L"Msftedit.dll")) return 1;
    HWND parent=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,400,200,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    preview=CreateWindowExW(0,L"RICHEDIT50W",L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL|ES_MULTILINE|ES_AUTOVSCROLL,
                            0,0,400,100,parent,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!parent || !preview) return 2;
    std::wstring lines;
    for(int i=0;i<200;++i) lines+=L"line\r\n";
    SetWindowTextW(preview,lines.c_str());
    POINT before{},after{};
    SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&before));
    previewProc(preview,WM_MOUSEWHEEL,MAKEWPARAM(0,static_cast<WORD>(-WHEEL_DELTA)),0,0,0);
    SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&after));
    DestroyWindow(parent);
    if(after.y<=before.y) return 3;
    std::puts("read wheel scrolling passed");
    return 0;
}
