#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include <cstdio>

static LRESULT CALLBACK acceptRecovery(int code,WPARAM w,LPARAM l) {
    if(code==HCBT_ACTIVATE) {
        wchar_t title[64]{};
        GetWindowTextW(reinterpret_cast<HWND>(w),title,64);
        if(wcscmp(title,L"작업 복구")==0)
            PostMessageW(reinterpret_cast<HWND>(w),WM_COMMAND,IDYES,0);
    }
    return CallNextHookEx(nullptr,code,w,l);
}

int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_TAB_CLASSES|ICC_BAR_CLASSES};
    InitCommonControlsEx(&controls);
    auto instance=GetModuleHandleW(nullptr);
    auto folder=std::filesystem::temp_directory_path()/(L"NativeNotes-full-flow-test-"+std::to_wstring(GetCurrentProcessId()));
    if(std::filesystem::exists(folder)) return 13;
    std::filesystem::create_directories(folder);
    auto note=folder/L"flow.md";
    sessionPath=folder/L"session.bin";
    rootFolder.clear();
    mainWindow=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,700,500,nullptr,nullptr,instance,nullptr);
    tabs=CreateWindowExW(0,WC_TABCONTROLW,L"",WS_CHILD,0,0,100,30,mainWindow,nullptr,instance,nullptr);
    statusBar=CreateWindowExW(0,STATUSCLASSNAMEW,L"",WS_CHILD,0,0,100,20,mainWindow,nullptr,instance,nullptr);
    toolbar=CreateWindowExW(0,L"STATIC",L"",WS_CHILD,0,0,100,30,mainWindow,nullptr,instance,nullptr);
    preview=CreateWindowExW(0,L"RICHEDIT50W",L"",WS_CHILD|ES_MULTILINE|ES_READONLY,0,0,500,300,mainWindow,nullptr,instance,nullptr);
    if(!mainWindow || !tabs || !statusBar || !preview) return 2;
    newDocument(note.wstring(),"# Flow\n",false);
    if(documents.size()!=1) return 3;
    for(bool useDark:{false,true}) {
        dark=useDark;
        themeEditor(documents[active].edit);
        if(sci(documents[active].edit,SCI_STYLEGETBACK,STYLE_DEFAULT)!=(useDark?RGB(26,26,26):RGB(255,255,255))) return 4;
        auto addition=useDark?"dark edit\n":"light edit\n";
        sci(documents[active].edit,SCI_APPENDTEXT,strlen(addition),reinterpret_cast<LPARAM>(addition));
        documents[active].dirty=true;
        readMode=true;
        themeEditor(documents[active].edit);
        updatePreview();
        std::wstring displayed(GetWindowTextLengthW(preview)+1,L'\0');
        GetWindowTextW(preview,displayed.data(),static_cast<int>(displayed.size()));
        if(displayed.find(useDark?L"dark edit":L"light edit")==std::wstring::npos) return 5;
        if(sci(documents[active].edit,SCI_GETREADONLY)!=1) return 6;
        readMode=false;
        themeEditor(documents[active].edit);
        if(sci(documents[active].edit,SCI_GETREADONLY)!=0) return 7;
        if(!saveDocument(active)) return 8;
        std::ifstream saved(note,std::ios::binary);
        std::string content((std::istreambuf_iterator<char>(saved)),{});
        if(content.find(useDark?"dark edit":"light edit")==std::string::npos || documents[active].dirty) return 9;
    }
    const char* unsaved="unsaved recovery\n";
    sci(documents[active].edit,SCI_APPENDTEXT,strlen(unsaved),reinterpret_cast<LPARAM>(unsaved));
    documents[active].dirty=true;
    writeSession();
    if(!std::filesystem::exists(sessionPath)) return 10;
    DestroyWindow(documents[0].edit);
    documents.clear(); TabCtrl_DeleteAllItems(tabs); active=-1;
    HHOOK hook=SetWindowsHookExW(WH_CBT,acceptRecovery,nullptr,GetCurrentThreadId());
    restoreSession();
    if(hook) UnhookWindowsHookEx(hook);
    if(documents.size()!=1 || !documents[0].dirty || !documents[0].recovered) return 11;
    auto length=static_cast<size_t>(sci(documents[0].edit,SCI_GETLENGTH));
    std::string recovered(length+1,'\0');
    sci(documents[0].edit,SCI_GETTEXT,length+1,reinterpret_cast<LPARAM>(recovered.data()));
    if(recovered.find(unsaved)==std::string::npos) return 12;
    DestroyWindow(mainWindow);
    std::filesystem::remove_all(folder);
    std::puts("light/dark edit, read, save, recovery passed");
    return 0;
}
