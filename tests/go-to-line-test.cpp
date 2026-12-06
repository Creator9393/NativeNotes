#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain

int main() {
    if(!LoadLibraryW(L"Scintilla.dll")) return 1;
    HWND edit=CreateWindowExW(0,L"Scintilla",L"",WS_POPUP,0,0,400,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!edit) return 2;
    documents.push_back({edit,L"",false,false}); active=0;
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("first\r\nsecond\r\nthird"));
    goToLineNumber(2);
    if(sci(edit,SCI_LINEFROMPOSITION,sci(edit,SCI_GETCURRENTPOS))!=1) return 3;
    goToLineNumber(999);
    if(sci(edit,SCI_LINEFROMPOSITION,sci(edit,SCI_GETCURRENTPOS))!=2) return 4;
    goToLineNumber(0);
    if(sci(edit,SCI_LINEFROMPOSITION,sci(edit,SCI_GETCURRENTPOS))!=0) return 5;
    return 0;
}
