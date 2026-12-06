#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "ThemePalette.h"
#include "ViewActions.h"
#include <cstdio>

namespace {
struct Frame {
    int width{},height{};
    std::vector<DWORD> pixels;
    bool capture(HWND h) {
        RECT rc{}; GetClientRect(h,&rc); width=rc.right; height=rc.bottom;
        const auto owner=GetParent(h);
        RECT ownerClient{}; GetClientRect(owner,&ownerClient);
        POINT origin{}; MapWindowPoints(h,owner,&origin,1);
        if(origin.x<0 || origin.y<0 || origin.x+width>ownerClient.right || origin.y+height>ownerClient.bottom)
            return false;
        HDC dc=CreateCompatibleDC(nullptr);
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=ownerClient.right; info.bmiHeader.biHeight=-ownerClient.bottom;
        info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
        void* bits=nullptr;
        HBITMAP bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(!dc || !bitmap || !bits) {
            if(bitmap) DeleteObject(bitmap);
            if(dc) DeleteDC(dc);
            return false;
        }
        auto old=SelectObject(dc,bitmap);
        const bool printed=PrintWindow(owner,dc,PW_CLIENTONLY)!=FALSE;
        GdiFlush();
        const auto* start=static_cast<const DWORD*>(bits);
        pixels.clear(); pixels.reserve(static_cast<size_t>(width)*height);
        for(int y=0;y<height;++y) {
            const auto row=start+static_cast<size_t>(y+origin.y)*ownerClient.right+origin.x;
            pixels.insert(pixels.end(),row,row+width);
        }
        SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc);
        return printed;
    }
    DWORD at(int x,int y) const { return pixels[static_cast<size_t>(y)*width+x]&0xFFFFFF; }
};
bool identical(const Frame& a,const Frame& b,RECT r) {
    if(r.left<0 || r.top<0 || r.right>(std::min)(a.width,b.width) || r.bottom>(std::min)(a.height,b.height)) {
        std::printf("region %ld %ld %ld %ld vs frames %d x %d and %d x %d\n",
            r.left,r.top,r.right,r.bottom,a.width,a.height,b.width,b.height);
        return false;
    }
    for(int y=r.top;y<r.bottom;++y)
        for(int x=r.left;x<r.right;++x)
            if(a.at(x,y)!=b.at(x,y)) {
                std::printf("pixel mismatch %d,%d: %06lx vs %06lx\n",x,y,a.at(x,y),b.at(x,y));
                return false;
            }
    return true;
}
LONG find(const wchar_t* word) {
    FINDTEXTEXW f{{0,-1},const_cast<wchar_t*>(word),{-1,-1}};
    SendMessageW(preview,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&f));
    return f.chrgText.cpMin;
}
POINTL at(LONG cp) {
    POINTL point{};
    SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&point),cp);
    return point;
}
HWND guideWindow() {
    HWND result{};
    EnumThreadWindows(GetCurrentThreadId(),[](HWND h,LPARAM value)->BOOL {
        wchar_t name[64]{};
        GetClassNameW(h,name,64);
        if(wcscmp(name,L"NativeNotesTableGuide")!=0 || !IsWindowVisible(h)) return TRUE;
        *reinterpret_cast<HWND*>(value)=h;
        return FALSE;
    },reinterpret_cast<LPARAM>(&result));
    return result;
}
void mouse(UINT msg,int x,int y) {
    SendMessageW(preview,msg,msg==WM_LBUTTONUP?0:MK_LBUTTON,MAKELPARAM(x,y));
}
}
int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.hInstance=instance;
    wc.lpszClassName=L"NativeNotesToolbar"; wc.lpfnWndProc=toolbarProc; RegisterClassW(&wc);
    wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    const auto h=CreateWindowExW(0,wc.lpszClassName,L"NativeNotes table regression",WS_OVERLAPPEDWINDOW,
        0,0,995,720,nullptr,nullptr,instance,nullptr);
    if(!h || !preview || active<0) return 2;
    struct Cleanup { HWND h; ~Cleanup(){DestroyWindow(h);} } cleanup{h};
    ShowWindow(h,SW_SHOWNOACTIVATE);
    auto text=utf8(L"# 제목 안내선 검사\n\n본문은 표 조절의 영향을 받지 않습니다.\n\n"
        L"| 종류 | 크기 | 비고 |\n| --- | --- | --- |\n"
        L"| 첫 행 | 충분한 너비를 가져오는 긴 단어와 문장 | 캡처 확인 |\n"
        L"| 썸네일 | 1216×832 가로 gjpq | 마지막 행 |\n\n표 아래 문장\n");
    for(bool night:{false,true}) {
        applyThemeSelection(h,ThemePreset::Default,night);
        auto& doc=documents[active];
        doc.tableEdges.clear();
        sci(doc.edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(text.c_str()));
        SendMessageW(h,WM_COMMAND,ID_READ,0);
        if(previewTables.size()!=1) return 3;
        auto table=previewTables.front();
        const auto first=at(table.first.cpMin);
        auto divider=first.x-MulDiv(6,table.dpi,96)+MulDiv(table.edges[1],table.dpi,1440);
        auto delta=MulDiv(table.edges[1]-table.edges[0],table.dpi,1440)-65;
        if(delta<=8 || first.y<40) return 4;
        Frame before,during,after,fresh;
        if(!before.capture(preview)) return 5;
        // Skip the native caret at the left margin; the guide travels over the text to its right.
        const RECT heading{30,0,before.width-GetSystemMetrics(SM_CXVSCROLL)-4,first.y-5};
        mouse(WM_LBUTTONDOWN,divider,first.y);
        HWND guide=guideWindow();
        if(!tableDrag.active || !guide || GetParent(guide)!=h ||
           !(GetWindowLongPtrW(guide,GWL_EXSTYLE)&WS_EX_LAYERED)) return 6;
        for(int step=1;step<=4;++step) {
            mouse(WM_MOUSEMOVE,divider-delta*step/4,first.y);
            if(!during.capture(preview) || !identical(before,during,heading)) return 7;
        }
        mouse(WM_LBUTTONUP,divider-delta,first.y);
        if(tableDrag.active || guideWindow() || previewTables.front().edges[1]>=table.edges[1] ||
           !after.capture(preview) || !identical(before,after,heading)) {
            std::printf("release active=%d guide=%p edge=%d old=%d dark=%d\n",tableDrag.active,guideWindow(),
                previewTables.front().edges[1],table.edges[1],night);
            return 8;
        }
        const LONG mark=find(L"gjpq"), row=find(L"썸네일"), next=find(L"표 아래 문장");
        if(mark<0 || row<0 || next<0) return 9;
        auto glyph=at(mark), end=at(mark+4), below=at(next);
        if(glyph.y<=at(row).y || glyph.y>=below.y || glyph.x>=end.x || glyph.y!=end.y) {
            std::printf("dark=%d glyph=%ld,%ld end=%ld,%ld rowY=%ld belowY=%ld\n",night,
                glyph.x,glyph.y,end.x,end.y,at(row).y,below.y);
            return 10;
        }
        updatePreview(true); // Independent fresh layout at the same selected column widths.
        const auto freshGlyph=at(find(L"gjpq"));
        if(!fresh.capture(preview) || freshGlyph.x!=glyph.x || freshGlyph.y!=glyph.y) return 11;
        const RECT finalWord{glyph.x,glyph.y,end.x,((std::min))(below.y,glyph.y+25)};
        if(!identical(fresh,after,finalWord)) return 12;
        size_t ink=0;
        const auto backdrop=fresh.at(end.x+3,glyph.y+1);
        for(int y=finalWord.top;y<finalWord.bottom;++y)
            for(int x=finalWord.left;x<finalWord.right;++x)
                if(fresh.at(x,y)!=backdrop) ++ink;
        if(ink<12) return 13;
        table=previewTables.front();
        divider=first.x-MulDiv(6,table.dpi,96)+MulDiv(table.edges[1],table.dpi,1440);
        for(auto cancellation:{WM_KEYDOWN,WM_MOUSEMOVE,WM_MOUSEWHEEL,WM_CAPTURECHANGED,WM_VSCROLL}) {
            mouse(WM_LBUTTONDOWN,divider,first.y);
            mouse(WM_MOUSEMOVE,divider+8,first.y);
            if(!tableDrag.active || !guideWindow()) return 14;
            if(cancellation==WM_KEYDOWN) SendMessageW(preview,cancellation,VK_ESCAPE,0);
            else if(cancellation==WM_MOUSEMOVE) mouse(cancellation,-8,first.y);
            else if(cancellation==WM_VSCROLL) SendMessageW(preview,cancellation,SB_TOP,0);
            else SendMessageW(preview,cancellation,0,0);
            if(tableDrag.active || guideWindow() || previewTables.front().edges!=table.edges ||
               !during.capture(preview) || !identical(after,during,heading)) return 15;
        }
        SendMessageW(h,WM_COMMAND,ID_READ,0);
    }
    std::puts("light/dark: PrintWindow unchanged heading, wrapped final-row glyph pixels, and guide removal");
    return 0;
}
