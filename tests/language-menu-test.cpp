#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain

int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(!lexillaLibrary) return 2;
    createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer"));
    if(!createLexer) return 3;
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_TAB_CLASSES|ICC_BAR_CLASSES}; InitCommonControlsEx(&controls);
    auto instance=GetModuleHandleW(nullptr);
    auto folder=std::filesystem::temp_directory_path()/(L"NativeNotes-language-test-"+std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(folder);
    auto first=folder/L"one.txt",second=folder/L"two.py";
    { std::ofstream(first,std::ios::binary)<<"int main() { return 1; }\n";
      std::ofstream(second,std::ios::binary)<<"print('hello')\n"; }
    sessionPath=folder/L"session.bin"; rootFolder.clear();
    mainWindow=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,700,500,nullptr,nullptr,instance,nullptr);
    tabs=CreateWindowExW(0,WC_TABCONTROLW,L"",WS_CHILD,0,0,500,30,mainWindow,nullptr,instance,nullptr);
    statusBar=CreateWindowExW(0,STATUSCLASSNAMEW,L"",WS_CHILD,0,0,500,25,mainWindow,nullptr,instance,nullptr);
    preview=CreateWindowExW(0,L"RICHEDIT50W",L"",WS_CHILD|ES_MULTILINE|ES_READONLY,0,0,500,300,mainWindow,nullptr,instance,nullptr);
    if(!mainWindow || !tabs || !statusBar || !preview) return 4;
    HMENU menu=createLanguageMenu(); setMainLanguageMenu(menu);
    if(GetMenuItemCount(menu)!=8) return 5;
    newDocument(first.wstring(),"int main() { return 1; }\n");
    if(statusFields[2]!=L"일반 텍스트") return 6;
    handleCommand(mainWindow,ID_LANGUAGE_BASE+static_cast<int>(SyntaxLanguage::Cpp)+1,0);
    if(documents[0].languageOverride!=SyntaxLanguage::Cpp || statusFields[2]!=L"C++" ||
       sci(documents[0].edit,SCI_GETLEXER)!=SCLEX_CPP ||
       !(GetMenuState(menu,ID_LANGUAGE_BASE+static_cast<int>(SyntaxLanguage::Cpp)+1,MF_BYCOMMAND)&MF_CHECKED)) return 7;
    newDocument(second.wstring(),"print('hello')\n");
    if(statusFields[2]!=L"Python" || documents[1].languageOverride!=SyntaxLanguage::Auto) return 8;
    switchTab(-1);
    if(active!=0 || statusFields[2]!=L"C++") return 9;
    switchTab(1);
    if(active!=1 || statusFields[2]!=L"Python") return 10;
    setDocumentLanguage(1,SyntaxLanguage::Json);
    if(statusFields[2]!=L"JSON" || sci(documents[1].edit,SCI_GETLEXER)!=SCLEX_JSON) return 11;
    writeSession();
    if(!validSessionFile(sessionPath.wstring())) return 15;
    for(auto& document:documents) DestroyWindow(document.edit);
    documents.clear(); TabCtrl_DeleteAllItems(tabs); active=-1;
    restoreSession();
    if(documents.size()!=2 || documents[0].languageOverride!=SyntaxLanguage::Cpp ||
       documents[1].languageOverride!=SyntaxLanguage::Json ||
       sci(documents[0].edit,SCI_GETLEXER)!=SCLEX_CPP || sci(documents[1].edit,SCI_GETLEXER)!=SCLEX_JSON ||
       statusFields[2]!=L"JSON") return 12;
    selectDocument(0);
    if(statusFields[2]!=L"C++") return 13;
    setDocumentLanguage(0,SyntaxLanguage::Auto);
    if(statusFields[2]!=L"일반 텍스트" || sci(documents[0].edit,SCI_GETLEXER)!=SCLEX_CONTAINER) return 14;
    auto legacy=folder/L"legacy.nnsession";
    {
        std::ofstream old(legacy,std::ios::binary|std::ios::trunc);
        uint32_t count=1,pathLength=static_cast<uint32_t>(first.wstring().size());
        uint8_t flags=0; uint64_t length=0;
        old.write("NNS1",4);
        old.write(reinterpret_cast<const char*>(&count),sizeof(count));
        old.write(reinterpret_cast<const char*>(&pathLength),sizeof(pathLength));
        old.write(reinterpret_cast<const char*>(&flags),sizeof(flags));
        old.write(reinterpret_cast<const char*>(&length),sizeof(length));
        auto path=first.wstring(); old.write(reinterpret_cast<const char*>(path.data()),pathLength*sizeof(wchar_t));
    }
    if(!validSessionFile(legacy.wstring())) return 16;
    for(auto& document:documents) DestroyWindow(document.edit);
    documents.clear(); TabCtrl_DeleteAllItems(tabs); active=-1;
    restoreSessionFrom(legacy);
    if(documents.size()!=1 || documents[0].languageOverride!=SyntaxLanguage::Auto || statusFields[2]!=L"일반 텍스트") return 17;
    setMainLanguageMenu(nullptr); DestroyMenu(menu);
    for(auto& document:documents) DestroyWindow(document.edit);
    documents.clear(); DestroyWindow(mainWindow);
    std::filesystem::remove_all(folder);
    return 0;
}
