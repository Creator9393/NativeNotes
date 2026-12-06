#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "PreviewNative.h"
#include <algorithm>

Microsoft::WRL::ComPtr<ITextDocument> previewNativeDocument(HWND reader) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IRichEditOle> ole; ComPtr<ITextDocument> document;
    SendMessageW(reader,EM_GETOLEINTERFACE,0,reinterpret_cast<LPARAM>(ole.GetAddressOf()));
    if(ole) ole.As(&document);
    return document;
}
std::wstring nativePreviewRawText(HWND reader) {
    // GT_RAWTEXT returns the native character positions, including pictures
    // (U+FFFC) and table separators, instead of expanding CR into CRLF.
    size_t capacity=static_cast<size_t>(std::max(0,GetWindowTextLengthW(reader)))+256;
    for(;;) {
        std::wstring text(capacity,L'\0');
        GETTEXTEX info{static_cast<DWORD>(text.size()*sizeof(wchar_t)),GT_RAWTEXT,1200,nullptr,nullptr};
        auto count=SendMessageW(reader,EM_GETTEXTEX,reinterpret_cast<WPARAM>(&info),reinterpret_cast<LPARAM>(text.data()));
        if(count<0) return {};
        if(static_cast<size_t>(count)+1<capacity || capacity>=16*1024*1024) { text.resize(count); return text; }
        capacity*=2;
    }
}
POINTL previewNativePosition(HWND reader,LONG cp) {
    POINTL p{}; SendMessageW(reader,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&p),cp); return p;
}
int previewDpi(HWND reader) {
    int dpi=GetDpiForWindow(reader); return dpi>0?dpi:96;
}
int previewZoomedDpi(int dpi,int numerator,int denominator) {
    return numerator>0 && denominator>0?std::max(1,MulDiv(dpi,numerator,denominator)):dpi;
}
int previewEffectiveDpi(HWND reader,int baseDpi) {
    int num=0,den=0;
    SendMessageW(reader,EM_GETZOOM,reinterpret_cast<WPARAM>(&num),reinterpret_cast<LPARAM>(&den));
    return previewZoomedDpi(baseDpi,num,den);
}
