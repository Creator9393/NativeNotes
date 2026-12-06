#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "AutoScroll.h"
#include "BacklinkPanel.h"
#include "ThemePalette.h"
#include "ViewActions.h"
#include "VaultSearch.h"
#include <cstdio>
#include <cmath>

namespace {
HWND indicator() {
    HWND result{};
    EnumThreadWindows(GetCurrentThreadId(),[](HWND h,LPARAM param)->BOOL {
        wchar_t cls[80]{};
        GetClassNameW(h,cls,80);
        if(wcscmp(cls,L"NativeNotesAutoScrollIndicator") || !IsWindowVisible(h)) return TRUE;
        *reinterpret_cast<HWND*>(param)=h; return FALSE;
    },reinterpret_cast<LPARAM>(&result));
    return result;
}
void mouse(HWND h,UINT msg,POINT p,WPARAM keys=0) {
    SendMessageW(h,msg,keys,MAKELPARAM(p.x,p.y));
}
void ticks(HWND h,POINT pointer,int count=50) {
    ClientToScreen(h,&pointer);
    for(int i=0;i<count;++i) advanceAutoScroll(h,pointer);
}
LONG position(HWND h,AutoScrollSurface surface) {
    switch(surface) {
    case AutoScrollSurface::Editor: return static_cast<LONG>(sci(h,SCI_GETFIRSTVISIBLELINE));
    case AutoScrollSurface::Reader: {
        POINT scroll{}; SendMessageW(h,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll)); return scroll.y;
    }
    case AutoScrollSurface::List: return static_cast<LONG>(SendMessageW(h,LB_GETTOPINDEX,0,0));
    case AutoScrollSurface::Tree: {
        auto visible=TreeView_GetFirstVisible(h);
        LONG i=0;
        for(auto node=TreeView_GetRoot(h);node;node=TreeView_GetNextSibling(h,node),++i)
            if(node==visible) return i;
        return -1;
    }
    }
    return -1;
}
bool start(HWND h,POINT p,bool release=true) {
    mouse(h,WM_MBUTTONDOWN,p,MK_MBUTTON);
    auto icon=indicator();
    if(!icon || GetCapture()!=h) return false;
    RECT bounds{}; GetWindowRect(icon,&bounds); POINT screen=p; ClientToScreen(h,&screen);
    if(abs((bounds.left+bounds.right)/2-screen.x)>1 || abs((bounds.top+bounds.bottom)/2-screen.y)>1)
        return false;
    if(release) mouse(h,WM_MBUTTONUP,p);
    return indicator()!=nullptr;
}
bool checkSurface(HWND h,AutoScrollSurface surface) {
    if(!IsWindowVisible(h)) return false;
    RECT rc{}; GetClientRect(h,&rc);
    const POINT p{rc.right/2,rc.bottom/2};
    const LONG slowOffset=MulDiv(32,GetDpiForWindow(h),96);
    const LONG fastOffset=MulDiv(125,GetDpiForWindow(h),96);
    if(!start(h,p)) { std::printf("start failed surface=%d\n",static_cast<int>(surface)); return false; }
    const auto initial=position(h,surface);
    mouse(h,WM_MOUSEMOVE,{p.x,p.y+slowOffset}); ticks(h,{p.x,p.y+slowOffset});
    const auto slow=position(h,surface);
    if(slow<=initial) { std::printf("slow failed surface=%d %ld -> %ld\n",static_cast<int>(surface),initial,slow); return false; }
    mouse(h,WM_MOUSEMOVE,{p.x,p.y+fastOffset}); ticks(h,{p.x,p.y+fastOffset});
    const auto fast=position(h,surface);
    if(fast-slow<=slow-initial) { std::printf("acceleration failed surface=%d %ld %ld %ld\n",static_cast<int>(surface),initial,slow,fast); return false; }
    mouse(h,WM_MOUSEMOVE,{p.x,p.y+3}); ticks(h,{p.x,p.y+3});
    if(position(h,surface)!=fast) return false;
    mouse(h,WM_MOUSEMOVE,{p.x,p.y-fastOffset}); ticks(h,{p.x,p.y-fastOffset});
    if(position(h,surface)>=fast) return false;
    SendMessageW(h,WM_KEYDOWN,VK_ESCAPE,0);
    if(indicator() || GetCapture()==h) return false;
    auto stopped=position(h,surface); ticks(h,{p.x,p.y+fastOffset});
    SendMessageW(h,WM_TIMER,autoScrollTimer,0);
    if(position(h,surface)!=stopped) return false;
    // Held-drag and release, including returning to the anchor before releasing.
    if(!start(h,p,false)) return false;
    mouse(h,WM_MOUSEMOVE,{p.x,p.y+fastOffset},MK_MBUTTON); ticks(h,{p.x,p.y+fastOffset},20);
    mouse(h,WM_MOUSEMOVE,p,MK_MBUTTON);
    mouse(h,WM_MBUTTONUP,p);
    if(indicator() || GetCapture()==h) return false;
    for(const auto pair:{std::pair<UINT,UINT>{WM_LBUTTONDOWN,WM_LBUTTONUP},
                         {WM_RBUTTONDOWN,WM_RBUTTONUP},{WM_MBUTTONDOWN,WM_MBUTTONUP},
                         {WM_XBUTTONDOWN,WM_XBUTTONUP}}) {
        if(!start(h,p)) return false;
        mouse(h,pair.first,p,pair.first==WM_XBUTTONDOWN?MAKEWPARAM(0,XBUTTON1):0);
        if(indicator()) return false;
        mouse(h,pair.second,p,pair.second==WM_XBUTTONUP?MAKEWPARAM(0,XBUTTON1):0);
        if(GetCapture()==h || indicator()) return false;
    }
    if(!start(h,p)) return false;
    ReleaseCapture();
    return !indicator();
}
bool colors(HWND icon) {
    RECT rc{}; GetClientRect(icon,&rc);
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP bitmap=CreateBitmap(rc.right,rc.bottom,1,32,nullptr);
    if(!dc || !bitmap) { if(dc) DeleteDC(dc); if(bitmap) DeleteObject(bitmap); return false; }
    HGDIOBJ old=SelectObject(dc,bitmap);
    SendMessageW(icon,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT);
    const auto fg=activePaletteTone(Tone::Text),bg=activePaletteTone(Tone::Body);
    const int x=rc.right/2,y=rc.bottom/2,dpi=GetDpiForWindow(icon);
    const int offset=MulDiv(7,dpi,96),side=MulDiv(10,dpi,96);
    bool ok=GetPixel(dc,x,y)==fg && GetPixel(dc,x,y-offset)==fg &&
        GetPixel(dc,x,y+offset)==fg && GetPixel(dc,x+side,y)==bg;
    auto luminance=[](COLORREF c) {
        auto channel=[](double v) { v/=255.0; return v<=0.04045?v/12.92:std::pow((v+0.055)/1.055,2.4); };
        return 0.2126*channel(GetRValue(c))+0.7152*channel(GetGValue(c))+0.0722*channel(GetBValue(c));
    };
    double a=luminance(fg),b=luminance(bg);
    ok=ok && ((std::max)(a,b)+0.05)/((std::min)(a,b)+0.05)>=4.5;
    SelectObject(dc,old); DeleteObject(bitmap); DeleteDC(dc);
    return ok;
}
void fillTree(HWND h) {
    TreeView_DeleteAllItems(h);
    for(int i=0;i<240;++i) {
        auto title=L"Test row "+std::to_wstring(i);
        TVINSERTSTRUCTW row{};
        row.hParent=TVI_ROOT; row.hInsertAfter=TVI_LAST;
        row.item.mask=TVIF_TEXT; row.item.pszText=title.data();
        TreeView_InsertItem(h,&row);
    }
}
}
int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    const auto instance=GetModuleHandleW(nullptr);
    const auto folder=std::filesystem::temp_directory_path()/(L"NativeNotes-auto-scroll-"+std::to_wstring(GetCurrentProcessId()));
    if(!std::filesystem::create_directory(folder)) return 1;
    struct Cleanup { HWND h{}; std::filesystem::path folder; ~Cleanup() {
        cancelAutoScroll(); if(h) DestroyWindow(h); std::error_code ec; std::filesystem::remove_all(folder,ec);
    } } cleanup{nullptr,folder};
    rootFolder=folder.wstring();
    WNDCLASSW wc{}; wc.hInstance=instance;
    wc.lpszClassName=L"NativeNotesToolbar"; wc.lpfnWndProc=toolbarProc; RegisterClassW(&wc);
    wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    auto h=CreateWindowExW(0,wc.lpszClassName,L"Auto-scroll test",WS_OVERLAPPEDWINDOW,0,0,1100,780,nullptr,nullptr,instance,nullptr);
    if(!h || active<0) return 2;
    cleanup.h=h; ShowWindow(h,SW_SHOWNOACTIVATE);
    auto edit=documents[active].edit;
    std::string contents;
    for(int i=0;i<250;++i) contents+="Line "+std::to_string(i)+" [[note]]\n\n";
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(contents.c_str()));
    sci(edit,SCI_GOTOPOS,0);
    if(!checkSurface(edit,AutoScrollSurface::Editor) || sci(edit,SCI_GETCURRENTPOS)!=0) return 3;
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    if(!checkSurface(preview,AutoScrollSurface::Reader)) return 4;
    fillTree(tree);
    if(!checkSurface(tree,AutoScrollSurface::Tree)) return 5;
    toggleBacklinks(h);
    auto panel=GetDlgItem(h,ID_BACKLINK_LIST);
    if(!panel) return 6;
    SendMessageW(panel,LB_RESETCONTENT,0,0);
    for(int i=0;i<240;++i)
        SendMessageW(panel,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"backlink test"));
    if(!checkSurface(panel,AutoScrollSurface::List)) return 7;
    // Test actual search-result tree registration without searching user files.
    ShowWindow(vaultResultsTree,SW_SHOWNOACTIVATE);
    fillTree(vaultResultsTree);
    if(!checkSurface(vaultResultsTree,AutoScrollSurface::Tree)) return 8;
    ShowWindow(vaultResultsTree,SW_HIDE);
    RECT rc{}; GetClientRect(preview,&rc);
    const POINT p{rc.right/2,rc.bottom/2};
    if(!start(preview,p)) return 9;
    for(int i=0;i<themePresetCount;++i) for(bool night:{false,true}) {
        themePreset=static_cast<ThemePreset>(i); dark=night;
        refreshAutoScrollIndicator();
        auto icon=indicator();
        if(!icon || !colors(icon)) { std::printf("icon preset %d dark %d\n",i,night); return 10; }
    }
    ShowWindow(preview,SW_HIDE);
    if(indicator() || GetCapture()==preview) return 11;
    std::puts("Auto-scroll: five surfaces, acceleration, dead zone, both directions, held drag, all buttons, Escape/capture/hide, 12 palette icons");
    return 0;
}
