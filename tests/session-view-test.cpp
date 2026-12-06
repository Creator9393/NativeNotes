#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain

int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_TAB_CLASSES|ICC_BAR_CLASSES}; InitCommonControlsEx(&controls);
    auto instance=GetModuleHandleW(nullptr);
    auto folder=std::filesystem::temp_directory_path()/(L"NativeNotes-session-view-"+std::to_wstring(GetCurrentProcessId()));
    if(std::filesystem::exists(folder)) return 2;
    std::filesystem::create_directories(folder);
    sessionPath=folder/L"session.bin";
    mainWindow=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,800,600,nullptr,nullptr,instance,nullptr);
    tabs=CreateWindowExW(0,WC_TABCONTROLW,L"",WS_CHILD|WS_VISIBLE,0,0,800,34,mainWindow,nullptr,instance,nullptr);
    toolbar=CreateWindowExW(0,L"STATIC",L"",WS_CHILD,0,0,800,34,mainWindow,nullptr,instance,nullptr);
    statusBar=CreateWindowExW(0,STATUSCLASSNAMEW,L"",WS_CHILD,0,0,800,24,mainWindow,nullptr,instance,nullptr);
    preview=CreateWindowExW(0,L"RICHEDIT50W",L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,
        0,34,800,180,mainWindow,nullptr,instance,nullptr);
    if(!mainWindow || !tabs || !preview) return 3;
    std::string body="# Heading\n";
    for(int line=0;line<100;++line) body+="line "+std::to_string(line)+"\n";
    for(int i=0;i<3;++i) {
        auto path=folder/(L"note"+std::to_wstring(i)+L".md");
        { std::ofstream out(path,std::ios::binary); out<<body; }
        newDocument(path.wstring(),body);
    }
    sci(documents[0].edit,SCI_FOLDLINE,0,SC_FOLDACTION_CONTRACT);
    if(sci(documents[0].edit,SCI_GETFOLDEXPANDED,0)) return 4;
    selectDocument(1);
    sci(documents[1].edit,SCI_GOTOLINE,60);
    auto cursor=sci(documents[1].edit,SCI_GETCURRENTPOS);
    sci(documents[1].edit,SCI_SETFIRSTVISIBLELINE,40);
    auto first=sci(documents[1].edit,SCI_GETFIRSTVISIBLELINE);
    writeSession();
    if(!validSessionFile(sessionPath.wstring())) return 5;
    for(auto& document:documents) DestroyWindow(document.edit);
    documents.clear(); TabCtrl_DeleteAllItems(tabs); active=-1;
    restoreSession();
    if(documents.size()!=3 || active!=1 || TabCtrl_GetCurSel(tabs)!=1) return 6;
    if(sci(documents[0].edit,SCI_GETFOLDEXPANDED,0)) return 7;
    if(sci(documents[1].edit,SCI_GETCURRENTPOS)!=cursor ||
       sci(documents[1].edit,SCI_GETFIRSTVISIBLELINE)!=first) return 8;
    selectDocument(2);
    documents[2].readMode=true;
    selectDocument(2);
    POINT wanted{0,500}, before{}, after{};
    SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&wanted));
    SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&before));
    writeSession();
    for(auto& document:documents) DestroyWindow(document.edit);
    documents.clear(); TabCtrl_DeleteAllItems(tabs); active=-1; readMode=false;
    restoreSession();
    SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&after));
    if(active!=2 || !readMode || after.y!=before.y) return 9;
    { std::ofstream out(folder/L"note0.md",std::ios::binary|std::ios::app); out<<"external edit\n"; }
    writeSession();
    for(auto& document:documents) DestroyWindow(document.edit);
    documents.clear(); TabCtrl_DeleteAllItems(tabs); active=-1; readMode=false;
    restoreSession();
    if(documents.size()!=3 || !sci(documents[0].edit,SCI_GETFOLDEXPANDED,0)) return 10;
    for(auto& document:documents) DestroyWindow(document.edit);
    documents.clear(); active=-1;
    DestroyWindow(mainWindow);
    std::filesystem::remove_all(folder);
    return 0;
}
