#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include <cstdio>

int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 2;
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_TAB_CLASSES|ICC_BAR_CLASSES}; InitCommonControlsEx(&controls);
    mainWindow=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,500,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    tabs=CreateWindowExW(0,WC_TABCONTROLW,L"",WS_CHILD|WS_VISIBLE,0,0,500,34,mainWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
    statusBar=CreateWindowExW(0,STATUSCLASSNAMEW,L"",WS_CHILD,0,0,500,24,mainWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
    preview=CreateWindowExW(0,L"RICHEDIT50W",L"",WS_CHILD|WS_VISIBLE|WS_VSCROLL|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,
                            0,34,500,100,mainWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!mainWindow || !tabs || !statusBar || !preview) return 3;
    for(int i=0;i<2;++i) {
        HWND edit=CreateWindowExW(0,L"Scintilla",L"",WS_CHILD,0,0,500,100,mainWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!edit) return 4;
        std::string lines;
        for(int line=0;line<150;++line) lines+="line "+std::to_string(i)+" "+std::to_string(line)+"\n";
        sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(lines.c_str()));
        documents.push_back({edit,L"",false,false});
        TCITEMW item{}; item.mask=TCIF_TEXT; item.pszText=const_cast<LPWSTR>(L"tab"); TabCtrl_InsertItem(tabs,i,&item);
    }
    readMode=false; active=-1; selectDocument(0);
    sci(documents[0].edit,SCI_SETFIRSTVISIBLELINE,50);
    sci(documents[1].edit,SCI_SETFIRSTVISIBLELINE,30);
    handleCommand(mainWindow,ID_READ,0);
    POINT wanted{0,600}, first{},second{},restored{};
    SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&first));
    if(first.y<100 || !documents[0].previewScrollValid || !documents[0].readMode) return 9;
    SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&wanted));
    SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&first));
    if(first.y<100) return 5;
    TabCtrl_SetCurSel(tabs,1);
    NMHDR selectedTab{}; selectedTab.hwndFrom=tabs; selectedTab.code=TCN_SELCHANGE;
    windowMessageProc(mainWindow,WM_NOTIFY,0,reinterpret_cast<LPARAM>(&selectedTab));
    if(active!=1 || readMode || documents[1].readMode || !(GetWindowLongPtrW(documents[1].edit,GWL_STYLE)&WS_VISIBLE)) return 10;
    handleCommand(mainWindow,ID_READ,0);
    SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&second));
    if(second.y<100 || !documents[1].previewScrollValid || !documents[1].readMode || documents[0].previewScroll.y!=first.y) return 6;
    wanted.y=300;
    SendMessageW(preview,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&wanted));
    SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&second));
    handleCommand(mainWindow,ID_TAB_NEXT,0);
    SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&restored));
    if(active!=0 || !readMode || restored.y!=first.y || documents[1].previewScroll.y!=second.y) return 7;
    handleCommand(mainWindow,ID_TAB_PREVIOUS,0);
    SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&restored));
    if(active!=1 || !readMode || restored.y!=second.y) return 8;
    handleCommand(mainWindow,ID_READ,0);
    if(readMode || documents[1].readMode) return 11;
    selectDocument(0);
    if(active!=0 || !readMode) return 12;
    selectDocument(1);
    if(active!=1 || readMode || !(GetWindowLongPtrW(documents[1].edit,GWL_STYLE)&WS_VISIBLE)) return 13;
    auto folder=std::filesystem::temp_directory_path()/L"native-notes-preview-tab-scroll-test";
    std::filesystem::create_directories(folder);
    for(int i=0;i<2;++i) {
        auto path=folder/(std::to_wstring(i)+L".md");
        std::ofstream(path,std::ios::binary|std::ios::trunc)<<"test\n";
        documents[i].path=path.wstring();
    }
    auto session=folder/L"session.bin";
    writeSessionTo(session);
    for(auto& document:documents) DestroyWindow(document.edit);
    documents.clear(); TabCtrl_DeleteAllItems(tabs); active=-1;
    restoreSessionFrom(session);
    if(documents.size()!=2 || !documents[0].readMode || documents[1].readMode || readMode) return 14;
    selectDocument(0);
    if(!readMode || !(GetWindowLongPtrW(preview,GWL_STYLE)&WS_VISIBLE)) return 15;
    std::filesystem::remove_all(folder);
    std::puts("preview tab scroll passed");
    return 0;
}
