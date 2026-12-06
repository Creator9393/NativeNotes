#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain

int main() {
    if(statusCharacterCount("A B\r\nC\nD\rE")!=9) return 1;
    if(statusCharacterCount("\xED\x95\x9C\xEA\xB8\x80 \xF0\x9F\x98\x80\r\n")!=5) return 2;
    if(statusCharacterCount("")!=0) return 3;
    if(!LoadLibraryW(L"Scintilla.dll")) return 4;
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_BAR_CLASSES}; InitCommonControlsEx(&controls);
    HWND edit=CreateWindowExW(0,L"Scintilla",L"",WS_POPUP,0,0,400,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    statusBar=CreateWindowExW(0,STATUSCLASSNAMEW,L"",WS_POPUP,0,0,400,20,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!edit || !statusBar) return 5;
    documents.push_back({edit,L"",false,false}); active=0;
    sci(edit,SCI_SETCODEPAGE,SC_CP_UTF8);
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("A B\r\nC"));
    updateStatus();
    if(statusFields[1]!=L"5자") return 6;
    return 0;
}
