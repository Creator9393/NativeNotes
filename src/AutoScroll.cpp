#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "AutoScroll.h"
#include "ThemePalette.h"
#include "Scintilla.h"
#include <commctrl.h>
#include <richedit.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>

namespace {
constexpr UINT interval=20;
constexpr wchar_t indicatorClass[]=L"NativeNotesAutoScrollIndicator";
struct Session {
    HWND target{},indicator{};
    AutoScrollSurface surface{};
    POINT anchor{},pointer{};
    UINT dpi=96;
    bool held{},dragged{};
    double fraction{};
} state;
HWND dismissTarget{};
UINT dismissUp{};
WPARAM dismissXButton{};

int scaled(int value,UINT dpi) { return std::max(1,MulDiv(value,dpi,96)); }
double rate(POINT from,POINT to,UINT dpi) {
    const double distance=(to.y-from.y)*96.0/dpi;
    const double excess=std::max(0.0,std::abs(distance)-9.0);
    if(excess==0) return 0;
    return std::copysign(std::min(100.0,excess/6.0+excess*excess/900.0),distance);
}
void drawIndicator(HDC dc,RECT rect,UINT dpi) {
    const auto fill=activePaletteTone(Tone::Body),ink=activePaletteTone(Tone::Text);
    HBRUSH brush=CreateSolidBrush(fill);
    HPEN pen=CreatePen(PS_SOLID,scaled(1,dpi),ink);
    auto oldBrush=SelectObject(dc,brush),oldPen=SelectObject(dc,pen);
    Ellipse(dc,rect.left,rect.top,rect.right,rect.bottom);
    const int x=(rect.left+rect.right)/2,y=(rect.top+rect.bottom)/2;
    const int half=scaled(4,dpi),inner=scaled(5,dpi),outer=scaled(11,dpi);
    SelectObject(dc,GetStockObject(DC_BRUSH));
    SetDCBrushColor(dc,ink);
    POINT up[]={{x,y-outer},{x-half,y-inner},{x+half,y-inner}};
    POINT down[]={{x,y+outer},{x-half,y+inner},{x+half,y+inner}};
    Polygon(dc,up,3); Polygon(dc,down,3);
    const int dot=scaled(2,dpi);
    Ellipse(dc,x-dot,y-dot,x+dot+1,y+dot+1);
    SelectObject(dc,oldPen); SelectObject(dc,oldBrush);
    DeleteObject(pen); DeleteObject(brush);
}
LRESULT CALLBACK indicatorProc(HWND h,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCHITTEST) return HTTRANSPARENT;
    if(msg==WM_ERASEBKGND) return 1;
    if(msg==WM_PAINT || msg==WM_PRINTCLIENT) {
        PAINTSTRUCT ps{};
        HDC dc=msg==WM_PAINT?BeginPaint(h,&ps):reinterpret_cast<HDC>(w);
        RECT area{}; GetClientRect(h,&area);
        if(dc) drawIndicator(dc,area,state.dpi);
        if(msg==WM_PAINT) EndPaint(h,&ps);
        return 0;
    }
    return DefWindowProcW(h,msg,w,l);
}
HWND createIndicator(HWND owner,POINT at,UINT dpi) {
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance=instance; wc.lpfnWndProc=indicatorProc; wc.lpszClassName=indicatorClass;
    if(!RegisterClassW(&wc) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return nullptr;
    const int size=scaled(34,dpi);
    auto h=CreateWindowExW(WS_EX_LAYERED|WS_EX_TRANSPARENT|WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,
        indicatorClass,nullptr,WS_POPUP,at.x-size/2,at.y-size/2,size,size,GetAncestor(owner,GA_ROOT),
        nullptr,instance,nullptr);
    if(!h) return nullptr;
    auto region=CreateEllipticRgn(0,0,size,size);
    if(!region || !SetWindowRgn(h,region,FALSE)) {
        if(region) DeleteObject(region);
        DestroyWindow(h); return nullptr;
    }
    if(!SetLayeredWindowAttributes(h,0,255,LWA_ALPHA)) { DestroyWindow(h); return nullptr; }
    SetWindowPos(h,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
    UpdateWindow(h);
    return h;
}
void stop(bool release) {
    auto previous=state;
    state={}; // Clear before ReleaseCapture, which sends WM_CAPTURECHANGED synchronously.
    if(previous.target) KillTimer(previous.target,autoScrollTimer);
    if(previous.indicator) DestroyWindow(previous.indicator);
    if(release && previous.target && GetCapture()==previous.target) ReleaseCapture();
}
void clearDismiss(bool release) {
    auto h=dismissTarget;
    dismissTarget=nullptr; dismissUp=0; dismissXButton=0;
    if(release && h && GetCapture()==h) ReleaseCapture();
}
bool begin(HWND h,AutoScrollSurface surface,LPARAM l) {
    if(!IsWindowVisible(h) || !IsWindowEnabled(h) || GetCapture()) return false;
    POINT at{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
    RECT area{}; GetClientRect(h,&area);
    if(!PtInRect(&area,at)) return false;
    ClientToScreen(h,&at);
    SetFocus(h);
    SetCapture(h);
    if(GetCapture()!=h) return false;
    state.target=h; state.surface=surface; state.anchor=state.pointer=at;
    state.dpi=GetDpiForWindow(h); if(!state.dpi) state.dpi=96;
    state.held=true;
    state.indicator=createIndicator(h,at,state.dpi);
    if(!state.indicator || !SetTimer(h,autoScrollTimer,interval,nullptr)) {
        stop(true); return false;
    }
    return true;
}
void recordPointer(POINT now) {
    state.pointer=now;
    if(state.held && (std::abs(now.x-state.anchor.x)>=scaled(4,state.dpi) ||
                      std::abs(now.y-state.anchor.y)>=scaled(4,state.dpi))) state.dragged=true;
}
void updatePointer(HWND h,LPARAM l) {
    POINT now{GET_X_LPARAM(l),GET_Y_LPARAM(l)}; ClientToScreen(h,&now);
    recordPointer(now);
}
void scrollLines(HWND h,AutoScrollSurface surface,int lines) {
    if(surface==AutoScrollSurface::Editor) {
        SendMessageW(h,SCI_LINESCROLL,0,lines);
    } else if(surface==AutoScrollSurface::Reader) {
        SendMessageW(h,EM_LINESCROLL,0,lines);
    } else if(surface==AutoScrollSurface::List) {
        const int first=static_cast<int>(SendMessageW(h,LB_GETTOPINDEX,0,0));
        const int count=static_cast<int>(SendMessageW(h,LB_GETCOUNT,0,0));
        if(first>=0 && count>0) SendMessageW(h,LB_SETTOPINDEX,std::clamp(first+lines,0,count-1),0);
    } else {
        const UINT direction=lines>0?SB_LINEDOWN:SB_LINEUP;
        for(int i=0;i<std::abs(lines);++i) SendMessageW(h,WM_VSCROLL,direction,0);
    }
}
UINT upFor(UINT msg) {
    switch(msg) {
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: return WM_LBUTTONUP;
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: return WM_RBUTTONUP;
    case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: return WM_MBUTTONUP;
    case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK: return WM_XBUTTONUP;
    default: return 0;
    }
}
LRESULT CALLBACK autoScrollProc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data) {
    if(dismissTarget==h) {
        if(msg==dismissUp && (msg!=WM_XBUTTONUP || GET_XBUTTON_WPARAM(w)==dismissXButton)) {
            clearDismiss(true); return msg==WM_XBUTTONUP?TRUE:0;
        }
        if(msg==WM_CAPTURECHANGED || msg==WM_CANCELMODE || msg==WM_KILLFOCUS ||
           msg==WM_DESTROY || (msg==WM_SHOWWINDOW && !w)) clearDismiss(msg!=WM_CAPTURECHANGED);
        else if(upFor(msg) || msg==WM_MOUSEMOVE) return 0;
    }
    if(state.target==h) {
        if(auto up=upFor(msg)) {
            // Eat the whole click, including button-up; don't activate a checkbox/link underneath it.
            dismissTarget=h; dismissUp=up; dismissXButton=GET_XBUTTON_WPARAM(w);
            stop(false); return up==WM_XBUTTONUP?TRUE:0;
        }
        if(msg==WM_MOUSEMOVE) { updatePointer(h,l); return 0; }
        if(msg==WM_MBUTTONUP && state.held) {
            updatePointer(h,l); state.held=false;
            if(state.dragged) stop(true);
            return 0;
        }
        if(msg==WM_TIMER && w==autoScrollTimer) {
            // Without a pressed button, capture does not deliver movement over other processes.
            POINT pointer=state.pointer; GetCursorPos(&pointer);
            advanceAutoScroll(h,pointer);
            return 0;
        }
        if(msg==WM_KEYDOWN && w==VK_ESCAPE) { stop(true); return 0; }
        if(msg==WM_SETCURSOR) { SetCursor(LoadCursorW(nullptr,IDC_SIZENS)); return TRUE; }
        if(msg==WM_CAPTURECHANGED || msg==WM_CANCELMODE || msg==WM_KILLFOCUS || msg==WM_DESTROY ||
           msg==WM_SIZE || msg==WM_MOUSEWHEEL || msg==WM_MOUSEHWHEEL || (msg==WM_SHOWWINDOW && !w))
            stop(msg!=WM_CAPTURECHANGED);
    }
    if(msg==WM_MBUTTONDOWN && !state.target && !dismissTarget &&
       begin(h,static_cast<AutoScrollSurface>(data),l)) return 0;
    if(msg==WM_NCDESTROY) {
        if(state.target==h) stop(true);
        if(dismissTarget==h) clearDismiss(true);
        RemoveWindowSubclass(h,autoScrollProc,81);
    }
    return DefSubclassProc(h,msg,w,l);
}
}

void advanceAutoScroll(HWND window,POINT pointer) {
    if(state.target!=window || !window) return;
    if(!IsWindowVisible(window) || IsIconic(GetAncestor(window,GA_ROOT)) || GetCapture()!=window) {
        stop(true); return;
    }
    recordPointer(pointer);
    const double speed=rate(state.anchor,state.pointer,state.dpi);
    if(speed==0 || state.fraction*speed<0) state.fraction=0;
    state.fraction+=speed*interval/1000.0;
    const int lines=static_cast<int>(state.fraction);
    state.fraction-=lines;
    if(lines) scrollLines(window,state.surface,lines);
}

void installAutoScroll(HWND window,AutoScrollSurface surface) {
    if(window) SetWindowSubclass(window,autoScrollProc,81,static_cast<DWORD_PTR>(surface));
}
void cancelAutoScroll() { stop(true); clearDismiss(true); }
void refreshAutoScrollIndicator() {
    if(state.indicator) {
        InvalidateRect(state.indicator,nullptr,FALSE);
        UpdateWindow(state.indicator);
    }
}
