#define UNICODE
#define _UNICODE
#include "ThemePalette.h"
#include "VaultIndex.h"
#include "AppState.h"
#include "UiLanguage.h"
#include "../resources/VaultIndexStrings.h"
#include <commctrl.h>
#include <cwchar>
#include <algorithm>

namespace {
HWND toastWindow{};
LRESULT CALLBACK toastProc(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if(msg==WM_ERASEBKGND) return 1;
    if(msg==WM_NCHITTEST) return HTTRANSPARENT;
    if(msg!=WM_PAINT) return DefSubclassProc(h,msg,w,l);
    PAINTSTRUCT paint{};
    HDC dc=BeginPaint(h,&paint);
    RECT area{}; GetClientRect(h,&area);
    HBRUSH background=CreateSolidBrush(themeColor(Tone::Surface,dark?RGB(39,52,65):RGB(230,241,252),dark));
    HBRUSH border=CreateSolidBrush(themeColor(Tone::Link,dark?RGB(76,162,230):RGB(15,108,189),dark));
    FillRect(dc,&area,background); FrameRect(dc,&area,border);
    DeleteObject(background); DeleteObject(border);
    SetBkMode(dc,TRANSPARENT);
    SetTextColor(dc,themeColor(Tone::Text,dark?RGB(240,244,249):RGB(27,52,77),dark));
    auto old=SelectObject(dc,uiFont?uiFont:GetStockObject(DEFAULT_GUI_FONT));
    wchar_t caption[160]{}; GetWindowTextW(h,caption,160);
    InflateRect(&area,-12,0);
    DrawTextW(dc,caption,-1,&area,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);
    SelectObject(dc,old); EndPaint(h,&paint);
    return 0;
}
}
void positionVaultIndexToast(HWND owner) {
    if(!IsWindow(toastWindow)) return;
    RECT area{}; GetClientRect(owner,&area);
    HWND body=readMode?preview:(active>=0?documents[active].edit:nullptr);
    RECT bounds{};
    if(body && GetWindowRect(body,&bounds)) {
        MapWindowPoints(nullptr,owner,reinterpret_cast<POINT*>(&bounds),2);
        RECT intersection{};
        if(IntersectRect(&intersection,&area,&bounds)) area=intersection;
    }
    int dpi=GetDpiForWindow(owner);
    int inset=MulDiv(12,dpi,96),height=MulDiv(34,dpi,96);
    int width=(std::max)(1,(std::min)(static_cast<int>(area.right-area.left)-2*inset,MulDiv(330,dpi,96)));
    SetWindowPos(toastWindow,HWND_TOP,area.right-width-inset,(std::max)(area.top,area.bottom-height-inset),
                 width,height,SWP_NOACTIVATE);
}
void dismissVaultIndexToast(HWND owner) {
    KillTimer(owner,vaultIndexToastTimer);
    if(IsWindow(toastWindow)) ShowWindow(toastWindow,SW_HIDE);
}
void showNoteToast(HWND owner,const std::wstring& text);
void showVaultIndexToast(HWND owner,size_t done,size_t total,bool complete) {
    wchar_t caption[160]{};
    const auto& format=uiText(complete?IDS_VAULT_INDEX_COMPLETE:IDS_VAULT_INDEX_PROGRESS);
    if(format.empty()) return;
    if(complete) swprintf_s(caption,format.c_str(),done);
    else swprintf_s(caption,format.c_str(),done,total);
    showNoteToast(owner,caption);
    if(!complete) KillTimer(owner,vaultIndexToastTimer);
}
void showNoteToast(HWND owner,const std::wstring& text) {
    if(!owner || text.empty()) return;
    if(!IsWindow(toastWindow)) {
        toastWindow=CreateWindowExW(WS_EX_NOACTIVATE,L"STATIC",L"",WS_CHILD|WS_CLIPSIBLINGS,0,0,0,0,
                                    owner,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!toastWindow) return;
        SetWindowSubclass(toastWindow,toastProc,1,0);
    }
    SetWindowTextW(toastWindow,text.c_str());
    positionVaultIndexToast(owner);
    ShowWindow(toastWindow,SW_SHOWNOACTIVATE);
    InvalidateRect(toastWindow,nullptr,FALSE);
    SetTimer(owner,vaultIndexToastTimer,3000,nullptr);
}
