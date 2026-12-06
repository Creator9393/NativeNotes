#pragma once
#include "ThemePalette.h"
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <algorithm>

inline COLORREF dialogBackground(bool darkMode) { return themeColor(Tone::Chrome,darkMode?RGB(33,33,33):RGB(246,246,246),darkMode); }
inline COLORREF dialogInputBackground(bool darkMode) { return themeColor(Tone::Body,darkMode?RGB(26,26,26):RGB(255,255,255),darkMode); }
inline COLORREF dialogText(bool darkMode) { return themeColor(Tone::Text,darkMode?RGB(232,232,232):RGB(30,30,30),darkMode); }
inline COLORREF dialogSelection(bool darkMode) { return themeColor(Tone::Selection,darkMode?RGB(44,75,103):RGB(210,232,251),darkMode); }
inline COLORREF dialogButtonBackground(bool darkMode) { return themeColor(Tone::Surface,darkMode?RGB(48,48,48):RGB(236,236,236),darkMode); }

void setNativeNotesDialogIcon(HWND window,bool darkMode);
int themedMessageBox(HWND owner,LPCWSTR text,LPCWSTR caption,UINT flags);
// Native trees retain selection/navigation; only the XOR system focus
// mark is replaced by our full-color focus rectangle.
void useThemedTreeFocus(HWND tree);
void drawThemedTreeFocus(HWND tree,HDC dc,HTREEITEM item);
inline COLORREF dialogFocusColor(bool darkMode) {
    return themeColor(Tone::Link,darkMode?RGB(76,162,230):RGB(15,108,189),darkMode);
}
inline void drawThemedFocusRect(HDC dc,const RECT& rect,bool darkMode) {
    auto old=SetDCBrushColor(dc,dialogFocusColor(darkMode));
    FrameRect(dc,&rect,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SetDCBrushColor(dc,old);
}

inline void themeOwnedDialogCaption(HWND window,bool darkMode,bool useSystemDefault=false) {
    BOOL immersive=darkMode;
    DwmSetWindowAttribute(window,DWMWA_USE_IMMERSIVE_DARK_MODE,&immersive,sizeof(immersive));
    COLORREF background=themeColor(Tone::Chrome,useSystemDefault?0xffffffffu:(darkMode?RGB(39,39,39):RGB(239,239,239)),darkMode);
    COLORREF text=themeColor(Tone::Text,useSystemDefault?0xffffffffu:(darkMode?RGB(232,232,232):RGB(30,30,30)),darkMode);
    DwmSetWindowAttribute(window,DWMWA_CAPTION_COLOR,&background,sizeof(background));
    DwmSetWindowAttribute(window,DWMWA_TEXT_COLOR,&text,sizeof(text));
    if(!useSystemDefault) setNativeNotesDialogIcon(window,darkMode);
}

inline void centerOwnedDialog(HWND window,HWND owner,int width,int height,bool fitOwner) {
    RECT area{};
    GetClientRect(owner,&area);
    MapWindowPoints(owner,nullptr,reinterpret_cast<POINT*>(&area),2);
    MONITORINFO monitor{sizeof(monitor)};
    if(GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&monitor)) {
        RECT clipped{};
        if(IntersectRect(&clipped,&area,&monitor.rcWork)) area=clipped;
        else area=monitor.rcWork;
    }
    if(fitOwner) {
        width=(std::min)(width,static_cast<int>(area.right-area.left));
        height=(std::min)(height,static_cast<int>(area.bottom-area.top));
    }
    SetWindowPos(window,nullptr,(area.left+area.right-width)/2,(area.top+area.bottom-height)/2,
                 width,height,SWP_NOACTIVATE|SWP_NOZORDER);
}
inline void drawDialogButton(const DRAWITEMSTRUCT& item,bool darkMode) {
    auto rect=item.rcItem;
    HBRUSH brush=static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
    const bool disabled=(item.itemState&ODS_DISABLED)!=0;
    const bool pressed=(item.itemState&ODS_SELECTED)!=0;
    SetDCBrushColor(item.hDC,disabled?dialogBackground(darkMode):
        (pressed?dialogSelection(darkMode):dialogButtonBackground(darkMode)));
    FillRect(item.hDC,&rect,brush);
    SetDCBrushColor(item.hDC,themeColor(Tone::Border,darkMode?RGB(99,99,99):RGB(173,174,176),darkMode));
    FrameRect(item.hDC,&rect,brush);
    SetBkMode(item.hDC,TRANSPARENT);
    SetTextColor(item.hDC,disabled?(themeColor(Tone::Muted,darkMode?RGB(145,145,145):RGB(108,108,108),darkMode)):dialogText(darkMode));
    auto font=reinterpret_cast<HFONT>(SendMessageW(item.hwndItem,WM_GETFONT,0,0));
    HGDIOBJ old=font?SelectObject(item.hDC,font):nullptr;
    wchar_t text[128]{};
    GetWindowTextW(item.hwndItem,text,128);
    DrawTextW(item.hDC,text,-1,&rect,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
    if(old) SelectObject(item.hDC,old);
    if((item.itemState&ODS_FOCUS) && !(item.itemState&ODS_NOFOCUSRECT)) {
        InflateRect(&rect,-3,-3); drawThemedFocusRect(item.hDC,rect,darkMode);
    }
}

inline void themeOwnedModal(HWND window,bool darkMode,int defaultButton) {
    themeOwnedDialogCaption(window,darkMode);
    RECT rect{};
    GetWindowRect(window,&rect);
    centerOwnedDialog(window,GetWindow(window,GW_OWNER),rect.right-rect.left,rect.bottom-rect.top,false);
    SendMessageW(window,DM_SETDEFID,defaultButton,0);
}

inline INT_PTR paintOwnedModal(HWND window,UINT msg,WPARAM w,LPARAM l,bool darkMode,int inputId) {
    if(msg==WM_CTLCOLORDLG || msg==WM_CTLCOLORSTATIC || msg==WM_CTLCOLOREDIT) {
        const auto dc=reinterpret_cast<HDC>(w);
        const auto background=inputId && reinterpret_cast<HWND>(l)==GetDlgItem(window,inputId)?
                              dialogInputBackground(darkMode):dialogBackground(darkMode);
        SetTextColor(dc,dialogText(darkMode));
        SetBkColor(dc,background);
        SetDCBrushColor(dc,background);
        return reinterpret_cast<INT_PTR>(GetStockObject(DC_BRUSH));
    }
    if(msg==WM_DRAWITEM && (w==IDOK || w==IDCANCEL || w==IDYES || w==IDNO)) {
        drawDialogButton(*reinterpret_cast<const DRAWITEMSTRUCT*>(l),darkMode);
        return TRUE;
    }
    return FALSE;
}
