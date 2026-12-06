#pragma once
#include <windows.h>
#include "Scintilla.h"
#include "../resources/LargeDocumentStrings.h"
#include <string_view>
#include <cstdint>

inline constexpr uint64_t maxEditableFileBytes=128ULL*1024*1024;
inline constexpr size_t maxRichDocumentBytes=2*1024*1024;
inline constexpr size_t maxRichDocumentLines=30000;
inline constexpr size_t maxRichLineBytes=64*1024;
inline bool exceedsRichDocumentLimits(std::string_view bytes) {
    if(bytes.size()>maxRichDocumentBytes) return true;
    size_t lines=1,column=0;
    for(size_t i=0;i<bytes.size();++i) {
        if(bytes[i]=='\r' || bytes[i]=='\n') {
            if(bytes[i]=='\r' && i+1<bytes.size() && bytes[i+1]=='\n') ++i;
            if(++lines>maxRichDocumentLines) return true;
            column=0;
        } else if(++column>maxRichLineBytes) return true;
    }
    return false;
}
inline constexpr wchar_t largeDocumentProperty[]=L"NativeNotes.LargeDocument";
inline constexpr UINT largeDocumentMessage=WM_APP+0x65;
inline bool markedLargeDocument(HWND edit) { return edit && GetPropW(edit,largeDocumentProperty)!=nullptr; }
inline void markLargeDocument(HWND edit) {
    if(edit) SetPropW(edit,largeDocumentProperty,reinterpret_cast<HANDLE>(1));
}
inline bool largeDocument(HWND edit) {
    return edit && (markedLargeDocument(edit) ||
        static_cast<uint64_t>(SendMessageW(edit,SCI_GETLENGTH,0,0))>maxRichDocumentBytes ||
        static_cast<uint64_t>(SendMessageW(edit,SCI_GETLINECOUNT,0,0))>maxRichDocumentLines);
}
inline bool largeDocumentLine(HWND edit,intptr_t position) {
    auto line=SendMessageW(edit,SCI_LINEFROMPOSITION,position,0);
    return SendMessageW(edit,SCI_GETLINEENDPOSITION,line,0)-SendMessageW(edit,SCI_POSITIONFROMLINE,line,0)>
        static_cast<LRESULT>(maxRichLineBytes);
}
