#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include <cstdio>

int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    HWND parent=CreateWindowExW(0,L"STATIC",L"",WS_POPUP|WS_VISIBLE,0,0,500,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    HWND edit=CreateWindowExW(0,L"Scintilla",L"",WS_CHILD,0,0,500,200,parent,nullptr,GetModuleHandleW(nullptr),nullptr);
    preview=CreateWindowExW(0,L"RICHEDIT50W",L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL|ES_MULTILINE|ES_READONLY,
                            0,0,500,200,parent,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!parent || !edit || !preview) return 2;
    documents.push_back({edit,L"",false,false}); active=0; readMode=true;
    std::string source;
    for(int i=0;i<150;++i) source+="line "+std::to_string(i)+"\n\n";
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(source.c_str()));
    updatePreview();
    SendMessageW(preview,EM_LINESCROLL,0,120);
    POINT before{}; SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&before));
    POINTL top{20,0};
    LONG first=static_cast<LONG>(SendMessageW(preview,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&top)));
    if(before.y<=0 || first<=0) return 3;
    editorFontSize=16; zoomPreviewKeepingPosition();
    int numerator=0,denominator=0;
    if(!SendMessageW(preview,EM_GETZOOM,reinterpret_cast<WPARAM>(&numerator),reinterpret_cast<LPARAM>(&denominator))) return 5;
    if(numerator*14!=denominator*16) return 6;
    POINT after{}; SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&after));
    LONG second=static_cast<LONG>(SendMessageW(preview,EM_CHARFROMPOS,0,reinterpret_cast<LPARAM>(&top)));
    DestroyWindow(parent);
    if(after.y<=0 || abs(second-first)>12) return 4;
    std::puts("read zoom position passed");
    return 0;
}
