#define UNICODE
#define _UNICODE
#include "ThemePalette.h"
#include "PanelSplitter.h"
#include "AppState.h"
#include <commctrl.h>
#include <windowsx.h>

namespace {
struct DragState {
    SplitterDrag apply;
    void (*finished)();
    LONG lastX{};
    bool changed{}, dragging{}, hot{};
    RECT damage{};
};
RECT splitterBounds(HWND h) {
    RECT rect{};
    GetWindowRect(h,&rect);
    MapWindowPoints(nullptr,GetParent(h),reinterpret_cast<POINT*>(&rect),2);
    return rect;
}
void setHot(HWND h,DragState& state,bool hot) {
    if(state.hot==hot) return;
    state.hot=hot;
    InvalidateRect(h,nullptr,FALSE);
}
void finishDrag(HWND h,DragState& state) {
    const bool changed=state.changed;
    const auto damage=state.damage;
    state.dragging=false;
    state.changed=false;
    state.damage={};
    setHot(h,state,false);
    if(GetCapture()==h) ReleaseCapture();
    if(changed && state.finished) state.finished();
    if(!IsRectEmpty(&damage))
        RedrawWindow(GetParent(h),&damage,nullptr,RDW_INVALIDATE|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    RedrawWindow(h,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);
}
void paintSplitter(HWND h,HDC dc,const DragState& state) {
    RECT rect{}; GetClientRect(h,&rect);
    auto brush=static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    const auto normal=themeColor(Tone::Border,dark?RGB(71,71,71):RGB(181,181,181),dark);
    const bool emphasized=state.hot || state.dragging;
    SetDCBrushColor(dc,emphasized?(themeColor(Tone::Divider,dark?RGB(113,138,161):RGB(110,144,176),dark)):
                                  (themeColor(Tone::Chrome,dark?RGB(32,32,32):RGB(243,243,243),dark)));
    FillRect(dc,&rect,brush);
    if(!emphasized) {
        rect.left=(rect.left+rect.right)/2;
        rect.right=rect.left+1;
        SetDCBrushColor(dc,normal);
        FillRect(dc,&rect,brush);
    }
}
LRESULT CALLBACK splitterProc(HWND h,UINT message,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR data) {
    auto& state=*reinterpret_cast<DragState*>(data);
    switch(message) {
    case WM_SETCURSOR:
        SetCursor(LoadCursorW(nullptr,IDC_SIZEWE)); return TRUE;
    case WM_LBUTTONDOWN: {
        POINT point{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
        ClientToScreen(h,&point);
        state.lastX=point.x;
        state.changed=false;
        state.damage=splitterBounds(h);
        SetCapture(h);
        state.dragging=GetCapture()==h;
        InvalidateRect(h,nullptr,FALSE);
        return 0;
    }
    case WM_MOUSEMOVE:
        if(state.dragging && GetCapture()==h) {
            POINT point{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
            ClientToScreen(h,&point);
            RECT owner{}; GetWindowRect(GetParent(h),&owner);
            if(!PtInRect(&owner,point)) { finishDrag(h,state); return 0; }
            auto delta=point.x-state.lastX;
            state.lastX=point.x;
            if(delta) {
                state.changed=true;
                state.apply(GetParent(h),delta);
                const auto bounds=splitterBounds(h);
                UnionRect(&state.damage,&state.damage,&bounds);
            }
        } else if(!state.hot) {
            TRACKMOUSEEVENT event{sizeof(event),TME_LEAVE,h,0};
            if(TrackMouseEvent(&event)) setHot(h,state,true);
        }
        return 0;
    case WM_MOUSELEAVE: {
        setHot(h,state,false);
        if(state.dragging) {
            POINT cursor{}; RECT owner{};
            GetWindowRect(GetParent(h),&owner);
            if(GetCursorPos(&cursor) && !PtInRect(&owner,cursor)) finishDrag(h,state);
        }
        return 0;
    }
    case WM_LBUTTONUP:
    case WM_CANCELMODE:
        finishDrag(h,state); return 0;
    case WM_CAPTURECHANGED:
        if(state.dragging || state.hot) finishDrag(h,state);
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT:
        paintSplitter(h,reinterpret_cast<HDC>(w),state); return 0;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        auto dc=BeginPaint(h,&paint);
        paintSplitter(h,dc,state);
        EndPaint(h,&paint); return 0;
    }
    case WM_NCDESTROY:
        RemoveWindowSubclass(h,splitterProc,1);
        delete &state;
        break;
    }
    return DefSubclassProc(h,message,w,l);
}
}
HWND createVerticalSplitter(HWND owner,SplitterDrag drag,void (*finished)()) {
    auto window=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_CLIPSIBLINGS|SS_NOTIFY,0,0,0,0,
                                owner,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!window) return nullptr;
    auto* state=new DragState{drag,finished};
    if(!SetWindowSubclass(window,splitterProc,1,reinterpret_cast<DWORD_PTR>(state))) {
        delete state; DestroyWindow(window); return nullptr;
    }
    return window;
}

void redrawPanelSplitters(HWND owner) {
    for(HWND child=GetWindow(owner,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)) {
        DWORD_PTR data{};
        if(IsWindowVisible(child) && GetWindowSubclass(child,splitterProc,1,&data))
            RedrawWindow(child,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW);
    }
}
