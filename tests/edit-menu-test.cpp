#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include <cstdio>

int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_TAB_CLASSES|ICC_BAR_CLASSES}; InitCommonControlsEx(&controls);
    auto instance=GetModuleHandleW(nullptr);
    auto folder=std::filesystem::temp_directory_path()/(L"NativeNotes-edit-menu-test-"+std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(folder); sessionPath=folder/L"session.bin"; rootFolder.clear();
    mainWindow=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,700,500,nullptr,nullptr,instance,nullptr);
    tabs=CreateWindowExW(0,WC_TABCONTROLW,L"",WS_CHILD,0,0,100,30,mainWindow,nullptr,instance,nullptr);
    statusBar=CreateWindowExW(0,STATUSCLASSNAMEW,L"",WS_CHILD,0,0,100,20,mainWindow,nullptr,instance,nullptr);
    toolbar=CreateWindowExW(0,L"STATIC",L"",WS_CHILD,0,0,100,30,mainWindow,nullptr,instance,nullptr);
    preview=CreateWindowExW(0,L"RICHEDIT50W",L"",WS_CHILD|ES_MULTILINE|ES_READONLY,0,0,500,300,mainWindow,nullptr,instance,nullptr);
    if(!mainWindow || !tabs || !statusBar || !preview) return 2;
    std::wstring menuLabel=L"현재 줄 삭제\tCtrl+Shift+L";
    MEASUREITEMSTRUCT measure{}; measure.CtlType=ODT_MENU; measure.itemData=reinterpret_cast<ULONG_PTR>(&menuLabel);
    windowProc(mainWindow,WM_MEASUREITEM,0,reinterpret_cast<LPARAM>(&measure));
    HDC dc=GetDC(mainWindow); SIZE action{},shortcut{};
    GetTextExtentPoint32W(dc,L"현재 줄 삭제",7,&action);
    GetTextExtentPoint32W(dc,L"Ctrl+Shift+L",12,&shortcut);
    ReleaseDC(mainWindow,dc);
    if(measure.itemWidth<static_cast<UINT>(action.cx+shortcut.cx+52)) return 9;
    newDocument((folder/L"edit.md").wstring(),"alpha\nbeta\n");
    HWND editor=documents[active].edit;
    auto command=[](int id){ windowProc(mainWindow,WM_COMMAND,id,0); };
    auto content=[&] { auto size=static_cast<size_t>(sci(editor,SCI_GETLENGTH)); std::string text(size+1,'\0'); sci(editor,SCI_GETTEXT,size+1,reinterpret_cast<LPARAM>(text.data())); text.resize(size); return text; };
    sci(editor,SCI_GOTOPOS,0); command(ID_EDIT_LINE_DUPLICATE);
    if(content()!="alpha\nalpha\nbeta\n") return 3;
    command(ID_TOOL_UNDO); if(content()!="alpha\nbeta\n") return 4;
    command(ID_TOOL_REDO); if(content()!="alpha\nalpha\nbeta\n") return 5;
    sci(editor,SCI_SETSEL,0,5); command(ID_EDIT_UPPER);
    if(content().substr(0,5)!="ALPHA") return 6;
    command(ID_EDIT_EOL_CRLF);
    if(sci(editor,SCI_GETEOLMODE)!=SC_EOL_CRLF || documents[active].lineEnding!=L"CRLF" || content().find("\r\n")==std::string::npos) return 7;
    readMode=true; auto before=content(); command(ID_EDIT_LINE_DELETE);
    if(content()!=before) return 8;
    DestroyWindow(mainWindow); std::filesystem::remove_all(folder);
    std::puts("edit menu line, undo, case, EOL, read mode passed");
    return 0;
}
