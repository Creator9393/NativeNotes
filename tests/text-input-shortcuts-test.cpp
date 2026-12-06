#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain

int main() {
    auto instance=GetModuleHandleW(nullptr);
    if(!LoadLibraryW(L"Scintilla.dll")) return 1;
    auto folder=std::filesystem::temp_directory_path()/(L"NativeNotes-input-shortcuts-"+std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(folder);
    { std::ofstream file(folder/L"rename.md"); file<<"file\n"; }
    rootFolder=folder.wstring(); sessionPath=folder/L"session.bin";
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    HWND window=CreateWindowExW(0,L"NativeNotesWindow",L"Input test",WS_OVERLAPPEDWINDOW,
        0,0,800,600,nullptr,nullptr,instance,nullptr);
    if(!window || documents.empty()) return 2;
    HWND document=documents[active].edit;
    sci(document,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("document"));
    HTREEITEM item=findTreePath(TreeView_GetRoot(tree),(folder/L"rename.md").wstring());
    if(!item) return 3;
    TreeView_SelectItem(tree,item);
    NMTVKEYDOWN f2{}; f2.hdr.hwndFrom=tree; f2.hdr.code=TVN_KEYDOWN; f2.wVKey=VK_F2;
    SendMessageW(window,WM_NOTIFY,0,reinterpret_cast<LPARAM>(&f2));
    HWND rename=TreeView_GetEditControl(tree);
    if(!rename) return 4;
    SetFocus(rename);
    if(GetFocus()!=rename || !textInputOwnsShortcut(GetFocus(),WM_KEYDOWN,'V',true,false) ||
       !textInputOwnsShortcut(GetFocus(),WM_KEYDOWN,'A',true,false)) return 5;
    for(WPARAM key:std::array<WPARAM,8>{'C','X','Z','Y',VK_DELETE,VK_BACK,VK_HOME,VK_END})
        if(!textInputOwnsShortcut(rename,WM_KEYDOWN,key,true,false)) return 6;
    SendMessageW(rename,EM_SETSEL,0,-1);
    DWORD start=0,end=0; SendMessageW(rename,EM_GETSEL,reinterpret_cast<WPARAM>(&start),reinterpret_cast<LPARAM>(&end));
    if(end<=start) return 7;
    SendMessageW(rename,EM_REPLACESEL,TRUE,reinterpret_cast<LPARAM>(L"pasted"));
    wchar_t label[64]{}; GetWindowTextW(rename,label,64);
    char text[64]{}; sci(document,SCI_GETTEXT,sizeof(text),reinterpret_cast<LPARAM>(text));
    if(std::wstring(label)!=L"pasted" || std::string(text)!="document") return 8;
    SendMessageW(rename,WM_KEYDOWN,VK_ESCAPE,0);
    for(HWND field:{filterBox,findBox,replaceBox}) {
        SetFocus(field);
        if(GetFocus()!=field || !textInputOwnsShortcut(field,WM_KEYDOWN,'V',true,false)) return 9;
    }
    HWND dialog=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,100,100,window,nullptr,instance,nullptr);
    HWND dialogInput=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE,0,0,80,20,dialog,nullptr,instance,nullptr);
    if(!textInputOwnsShortcut(dialogInput,WM_KEYDOWN,'A',true,false)) return 10;
    if(textInputOwnsShortcut(document,WM_KEYDOWN,'V',true,false) ||
       textInputOwnsShortcut(filterBox,WM_KEYDOWN,'B',true,false) ||
       textInputOwnsShortcut(filterBox,WM_KEYDOWN,'V',true,true)) return 11;
    DestroyWindow(dialog); DestroyWindow(window);
    std::filesystem::remove_all(folder);
    return 0;
}
