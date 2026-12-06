#pragma once
#include <windows.h>
#include <algorithm>
#include <string>

namespace uiLayout {
inline int dpi(HWND window) {
    const auto value=GetDpiForWindow(window);
    return value?static_cast<int>(value):96;
}
inline int scale(int value,int dpiValue) { return MulDiv(value,dpiValue,96); }
inline int logical(int value,int dpiValue) { return (value*96+dpiValue-1)/dpiValue; }
inline HFONT defaultFont(HFONT font) {
    return font?font:static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
}
inline SIZE measure(HDC dc,HFONT font,const wchar_t* text,int wrapWidth=0,UINT flags=DT_NOPREFIX) {
    auto old=SelectObject(dc,defaultFont(font));
    RECT rect{0,0,wrapWidth,0};
    DrawTextW(dc,text?text:L"",-1,&rect,DT_CALCRECT|flags|(wrapWidth?DT_WORDBREAK:DT_SINGLELINE));
    SelectObject(dc,old);
    return {rect.right-rect.left,rect.bottom-rect.top};
}
inline SIZE measureWindow(HWND window,HFONT font,const wchar_t* text,int wrapWidth=0,UINT flags=DT_NOPREFIX) {
    HDC dc=GetDC(window);
    if(!dc) return {};
    const auto size=measure(dc,font,text,wrapWidth,flags);
    ReleaseDC(window,dc);
    return size;
}
inline std::wstring windowText(HWND window) {
    const int len=GetWindowTextLengthW(window);
    std::wstring text(static_cast<size_t>(len)+1,L'\0');
    GetWindowTextW(window,text.data(),len+1);
    text.resize(static_cast<size_t>(len));
    return text;
}
inline int buttonWidth(HDC dc,HFONT font,const wchar_t* label,int minimum,int dpiValue) {
    return (std::max)(scale(minimum,dpiValue),static_cast<int>(measure(dc,font,label,0,0).cx)+scale(24,dpiValue));
}
inline void sizeClient(HWND window,int width,int height,int dpiValue) {
    RECT area{0,0,width,height};
    AdjustWindowRectExForDpi(&area,static_cast<DWORD>(GetWindowLongPtrW(window,GWL_STYLE)),FALSE,
                            static_cast<DWORD>(GetWindowLongPtrW(window,GWL_EXSTYLE)),dpiValue);
    SetWindowPos(window,nullptr,0,0,area.right-area.left,area.bottom-area.top,
                 SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
}
struct InputDialog {
    int width{},height{},margin{},labelHeight{},entryY{},entryHeight{},buttonY{},buttonHeight{},okWidth{},cancelWidth{},gap{};
};
inline InputDialog inputDialog(HDC dc,HFONT font,int dpiValue,int minimumWidth,
                               const wchar_t* label,const wchar_t* ok,const wchar_t* cancel) {
    auto s=[&](int value){return scale(value,dpiValue);};
    InputDialog layout;
    layout.margin=s(12); layout.gap=s(8);
    const auto text=measure(dc,font,label);
    layout.okWidth=buttonWidth(dc,font,ok,80,dpiValue);
    layout.cancelWidth=buttonWidth(dc,font,cancel,76,dpiValue);
    layout.width=(std::max)({minimumWidth,static_cast<int>(text.cx)+2*layout.margin,
        layout.okWidth+layout.cancelWidth+layout.gap+2*layout.margin});
    layout.labelHeight=(std::max)(s(20),static_cast<int>(text.cy)+s(2));
    layout.entryY=layout.margin+layout.labelHeight+s(4);
    layout.entryHeight=(std::max)(s(25),static_cast<int>(text.cy)+s(8));
    layout.buttonY=layout.entryY+layout.entryHeight+s(11);
    layout.buttonHeight=(std::max)(s(26),static_cast<int>(text.cy)+s(8));
    layout.height=layout.buttonY+layout.buttonHeight+layout.margin;
    return layout;
}
}
