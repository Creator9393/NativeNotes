#include <fstream>
#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain

static bool linkInk(HWND view,const CHARRANGE& range) {
    wchar_t label[32]{};
    TEXTRANGEW text{range,label};
    if(range.cpMax-range.cpMin!=6 || SendMessageW(view,EM_GETTEXTRANGE,0,(LPARAM)&text)!=6 ||
       std::wstring(label)!=L"오늘 할 일") return false;
    RECT r{}; GetClientRect(view,&r);
    HDC screen=GetDC(view),dc=CreateCompatibleDC(screen);
    auto bitmap=CreateCompatibleBitmap(screen,r.right,r.bottom);
    auto old=SelectObject(dc,bitmap);
    SendMessageW(view,WM_PRINTCLIENT,(WPARAM)dc,PRF_CLIENT);
    bool ok=true;
    for(int i:{0,1,3,5}) {
        POINTL a{},b{};
        SendMessageW(view,EM_POSFROMCHAR,(WPARAM)&a,range.cpMin+i);
        SendMessageW(view,EM_POSFROMCHAR,(WPARAM)&b,range.cpMin+i+1);
        int closest=255,white=0;
        const COLORREF expected=dark?RGB(76,162,230):RGB(15,108,189);
        for(int y=a.y;y<a.y+MulDiv(editorFontSize,GetDpiForWindow(view),72);++y)
            for(int x=a.x;x<b.x;++x) {
                auto px=GetPixel(dc,x,y);
                int distance=max(abs(GetRValue(px)-GetRValue(expected)),max(abs(GetGValue(px)-GetGValue(expected)),abs(GetBValue(px)-GetBValue(expected))));
                closest=min(closest,distance);
                if(dark && GetRValue(px)>160 && abs(GetRValue(px)-GetBValue(px))<25) ++white;
            }
        printf("dark=%d pos=%ld glyph=%d xy=%ld,%ld colorError=%d white=%d\n",dark,range.cpMin,i,a.x,a.y,closest,white);
        if(closest>4 || white>0) ok=false;
    }
    SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc); ReleaseDC(view,screen);
    return ok;
}
int main() {
    auto instance=GetModuleHandleW(nullptr);
    if(!LoadLibraryW(L"Scintilla.dll")) return 1;
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    HWND window=CreateWindowExW(0,L"NativeNotesWindow",L"Preview theme",WS_OVERLAPPEDWINDOW,0,0,1200,700,nullptr,nullptr,instance,nullptr);
    struct Cleanup { HWND window; ~Cleanup() { if(IsWindow(window)) DestroyWindow(window); } } cleanup{window};
    if(!window || !preview) return 2;
    ShowWindow(window,SW_SHOWNOACTIVATE);
    std::string content;
    for(int i=0;i<200;++i) content+="A line for scrollbar theme testing.\n";
    sci(documents[active].edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(content.c_str()));
    SendMessageW(window,WM_COMMAND,ID_READ,0);
    SendMessageW(window,WM_COMMAND,ID_FOCUS_MODE,0);
    if(!readMode || !focusMode || !IsWindowVisible(preview) || !(GetWindowLongPtrW(preview,GWL_STYLE)&WS_VSCROLL)) return 3;
    SendMessageW(preview,EM_LINESCROLL,0,40);
    POINT before{}; SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&before));
    if(before.y<=0) return 5;
    for(int i=0;i<2;++i) {
        bool previous=dark;
        SendMessageW(window,WM_COMMAND,ID_THEME,0);
        POINT after{}; SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&after));
        if(dark==previous || !IsWindowVisible(preview) || abs(after.y-before.y)>40) return 4;
        before=after;
    }
    auto folder=std::filesystem::temp_directory_path()/(L"NativeNotes-link-"+std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(folder);
    auto target=folder/L"오늘 할 일.md";
    std::ofstream(target).close();
    struct FixtureCleanup { std::filesystem::path file; ~FixtureCleanup() { std::error_code ec; std::filesystem::remove(file,ec); std::filesystem::remove(file.parent_path(),ec); } } fixture{target};
    documents[active].path=(folder/L"여행 계획.md").wstring();
    auto sample=utf8(L"> 출발 전에 [[오늘 할 일]]에서 숙소 예약 확인하기\n\n본문 [[오늘 할 일]] 확인");
    sci(documents[active].edit,SCI_SETREADONLY,FALSE);
    sci(documents[active].edit,SCI_SETTEXT,0,(LPARAM)sample.c_str());
    for(int i=0;i<2;++i) {
        SendMessageW(window,WM_COMMAND,ID_THEME,0);
        updatePreview();
        for(int zoom:{79,100}) {
            SendMessageW(preview,EM_SETZOOM,zoom,100);
            POINT origin{}; SendMessageW(preview,EM_SETSCROLLPOS,0,(LPARAM)&origin);
            if(previewActions.size()!=2) return 6;
            for(auto& action:previewActions) if(!linkInk(preview,action.range)) return dark?8:7;
        }
    }
    return 0;
}
