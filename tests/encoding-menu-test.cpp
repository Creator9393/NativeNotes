#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain

static std::string editorText(HWND edit) {
    auto length=static_cast<size_t>(sci(edit,SCI_GETLENGTH));
    std::string text(length+1,'\0');
    sci(edit,SCI_GETTEXT,length+1,reinterpret_cast<LPARAM>(text.data()));
    text.resize(length); return text;
}

int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_TAB_CLASSES|ICC_BAR_CLASSES}; InitCommonControlsEx(&controls);
    auto instance=GetModuleHandleW(nullptr);
    auto sample=std::filesystem::path(__FILE__).parent_path()/L"test-data"/L"shift-jis.txt";
    std::ifstream source(sample,std::ios::binary);
    if(!source) return 2;
    std::string raw((std::istreambuf_iterator<char>(source)),{}); source.close();
    mainWindow=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,700,500,nullptr,nullptr,instance,nullptr);
    tabs=CreateWindowExW(0,WC_TABCONTROLW,L"",WS_CHILD,0,0,100,30,mainWindow,nullptr,instance,nullptr);
    statusBar=CreateWindowExW(0,STATUSCLASSNAMEW,L"",WS_CHILD,0,0,700,20,mainWindow,nullptr,instance,nullptr);
    toolbar=CreateWindowExW(0,L"STATIC",L"",WS_CHILD,0,0,100,30,mainWindow,nullptr,instance,nullptr);
    preview=CreateWindowExW(0,L"RICHEDIT50W",L"",WS_CHILD|ES_MULTILINE|ES_READONLY,0,0,500,300,mainWindow,nullptr,instance,nullptr);
    if(!mainWindow || !tabs || !statusBar || !preview) return 3;
    HMENU menu=createEncodingMenu();
    if(GetMenuItemCount(menu)!=2 || GetMenuItemID(GetSubMenu(menu,0),5)!=ID_ENCODING_REOPEN_BASE+5 ||
       GetMenuItemID(GetSubMenu(menu,1),5)!=ID_ENCODING_CONVERT_BASE+5) return 4;
    DestroyMenu(menu);
    auto temp=std::filesystem::temp_directory_path()/(L"NativeNotes-encoding-menu-"+std::to_wstring(GetCurrentProcessId())+L".txt");
    { std::ofstream out(temp,std::ios::binary); out.write(raw.data(),raw.size()); }
    newDocument(temp.wstring(),"",false);
    if(!reopenCurrentAs(TextEncoding::ShiftJis,false) || editorText(documents[active].edit)!=u8"日本語のテスト\r\n" || statusFields[3]!=L"Shift-JIS") return 5;
    menu=createEncodingMenu();
    if(!(GetMenuState(GetSubMenu(menu,0),ID_ENCODING_REOPEN_BASE+5,MF_BYCOMMAND)&MF_CHECKED) ||
       !(GetMenuState(GetSubMenu(menu,1),ID_ENCODING_CONVERT_BASE+5,MF_BYCOMMAND)&MF_CHECKED) ||
       (GetMenuState(GetSubMenu(menu,0),ID_ENCODING_REOPEN_BASE,MF_BYCOMMAND)&MF_CHECKED)) return 13;
    DestroyMenu(menu);
    if(!convertCurrentEncoding(TextEncoding::Utf16Be,false) || !documents[active].dirty || statusFields[3]!=L"UTF-16 BE") return 6;
    if(!saveDocument(active)) return 7;
    { std::ifstream in(temp,std::ios::binary); std::string bytes((std::istreambuf_iterator<char>(in)),{}); if(bytes.compare(0,2,"\xfe\xff")!=0) return 8; }
    if(!reopenCurrentAs(TextEncoding::Utf16Be,false) || editorText(documents[active].edit)!=u8"日本語のテスト\r\n") return 9;
    if(!convertCurrentEncoding(TextEncoding::ShiftJis,false) || !saveDocument(active)) return 10;
    { std::ifstream in(temp,std::ios::binary); std::string bytes((std::istreambuf_iterator<char>(in)),{}); if(bytes!=raw) return 11; }
    if(!reopenCurrentAs(TextEncoding::ShiftJis,false) || editorText(documents[active].edit)!=u8"日本語のテスト\r\n") return 12;
    DestroyWindow(mainWindow); std::filesystem::remove(temp);
    return 0;
}
