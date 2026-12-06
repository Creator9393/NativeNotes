#pragma once
#include "DialogAppearance.h"
#include <array>
#include <algorithm>

// Compare actual icon resources in memory, not window or desktop screenshots.
// STATIC controls may copy an alpha-blended HICON, so comparing handles alone
// would not reliably identify the assigned resource.
inline bool noticeIconPixels(HICON icon,COLORREF background,std::array<DWORD,32*32>& pixels) {
    if(!icon) return false;
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=32; info.bmiHeader.biHeight=-32;
    info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32; info.bmiHeader.biCompression=BI_RGB;
    void* bits{};
    auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    auto dc=CreateCompatibleDC(nullptr);
    if(!bitmap || !dc || !bits) {
        if(bitmap) DeleteObject(bitmap);
        if(dc) DeleteDC(dc);
        return false;
    }
    auto old=SelectObject(dc,bitmap);
    const DWORD bg=static_cast<DWORD>(GetRValue(background))<<16 |
                   static_cast<DWORD>(GetGValue(background))<<8 | GetBValue(background);
    std::fill_n(static_cast<DWORD*>(bits),pixels.size(),bg);
    const bool drawn=DrawIconEx(dc,0,0,icon,32,32,0,nullptr,DI_NORMAL)!=FALSE;
    GdiFlush();
    auto data=static_cast<const DWORD*>(bits);
    for(size_t i=0;i<pixels.size();++i) pixels[i]=data[i]&0xffffff;
    SelectObject(dc,old); DeleteDC(dc); DeleteObject(bitmap);
    return drawn;
}
inline bool noticeIconMatches(HICON actual,HICON expected) {
    if(!actual || !expected) return false;
    if(actual==expected) return true;
    std::array<DWORD,32*32> a{},b{};
    for(auto background:{RGB(0,0,0),RGB(255,255,255)})
        if(!noticeIconPixels(actual,background,a) || !noticeIconPixels(expected,background,b) || a!=b)
            return false;
    return true;
}
inline HICON noticeBodyIcon(HWND dialog) {
    for(HWND child=nullptr;(child=FindWindowExW(dialog,child,L"STATIC",nullptr));)
        if((GetWindowLongPtrW(child,GWL_STYLE)&SS_TYPEMASK)==SS_ICON)
            return reinterpret_cast<HICON>(SendMessageW(child,STM_GETICON,0,0));
    return nullptr;
}
inline bool questionNoticeAppearance(HWND dialog,bool night) {
    auto module=GetModuleHandleW(nullptr);
    auto resource=MAKEINTRESOURCEW(night?1:2);
    auto dpi=GetDpiForWindow(dialog);
    auto size=MulDiv(32,dpi?dpi:96,96);
    auto expected=reinterpret_cast<HICON>(LoadImageW(module,resource,IMAGE_ICON,size,size,LR_SHARED));
    auto icon=noticeBodyIcon(dialog);
    if(!noticeIconMatches(icon,expected) || noticeIconMatches(icon,LoadIconW(nullptr,IDI_QUESTION))) return false;
    auto smallIcon=reinterpret_cast<HICON>(SendMessageW(dialog,WM_GETICON,ICON_SMALL,0));
    auto bigIcon=reinterpret_cast<HICON>(SendMessageW(dialog,WM_GETICON,ICON_BIG,0));
    if(!noticeIconMatches(smallIcon,reinterpret_cast<HICON>(LoadImageW(module,resource,IMAGE_ICON,16,16,LR_SHARED))) ||
       !noticeIconMatches(bigIcon,reinterpret_cast<HICON>(LoadImageW(module,resource,IMAGE_ICON,32,32,LR_SHARED)))) return false;
    // Read back the control-palette response in an offscreen DC.
    auto body=GetDlgItem(dialog,2605);
    auto dc=CreateCompatibleDC(nullptr);
    if(!body || !dc) { if(dc) DeleteDC(dc); return false; }
    auto brush=SendMessageW(dialog,WM_CTLCOLORSTATIC,reinterpret_cast<WPARAM>(dc),reinterpret_cast<LPARAM>(body));
    const bool themed=brush && GetBkColor(dc)==dialogBackground(night) && GetTextColor(dc)==dialogText(night);
    DeleteDC(dc);
    if(!themed) return false;
    // Caption attributes may be unsupported on older Windows releases.
    COLORREF caption=CLR_INVALID,text=CLR_INVALID;
    if(SUCCEEDED(DwmGetWindowAttribute(dialog,DWMWA_CAPTION_COLOR,&caption,sizeof(caption))) &&
       caption!=themeColor(Tone::Chrome,night?RGB(39,39,39):RGB(239,239,239))) return false;
    if(SUCCEEDED(DwmGetWindowAttribute(dialog,DWMWA_TEXT_COLOR,&text,sizeof(text))) && text!=dialogText(night)) return false;
    return true;
}
