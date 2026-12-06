#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include <cstdio>

int main() {
    if(!LoadLibraryW(L"Scintilla.dll")) return 2;
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_TAB_CLASSES|ICC_BAR_CLASSES}; InitCommonControlsEx(&controls);
    mainWindow=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,700,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    tabs=CreateWindowExW(0,WC_TABCONTROLW,L"",WS_CHILD|WS_VISIBLE,0,0,650,34,mainWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
    statusBar=CreateWindowExW(0,STATUSCLASSNAMEW,L"",WS_CHILD,0,0,650,24,mainWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!mainWindow || !tabs || !statusBar) return 3;
    auto folder=std::filesystem::temp_directory_path()/L"native-notes-tab-drag-test";
    std::filesystem::create_directories(folder);
    auto saved=folder/L"session.bin";
    for(wchar_t letter:{L'A',L'B',L'C',L'D'}) {
        auto path=folder/(std::wstring(1,letter)+L".md");
        std::ofstream(path,std::ios::binary|std::ios::trunc) << "test";
        auto edit=CreateWindowExW(0,L"Scintilla",L"",WS_CHILD,0,0,300,200,mainWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!edit) return 4;
        documents.push_back({edit,path.wstring(),false,false});
        TCITEMW item{}; item.mask=TCIF_TEXT; auto label=std::wstring(1,letter); item.pszText=label.data(); TabCtrl_InsertItem(tabs,TabCtrl_GetItemCount(tabs),&item);
    }
    active=0; TabCtrl_SetCurSel(tabs,0);
    HWND selected=documents[0].edit;
    setTabPinned(2,true);
    setTabPinned(2,true);
    if(documents[0].path.find(L"C.md")==std::wstring::npos || documents[1].path.find(L"B.md")==std::wstring::npos || !documents[0].pinned || !documents[1].pinned) return 5;
    if(moveTab(0,2) || moveTab(2,0) || moveTab(2,1)) return 6;
    if(!moveTab(3,2) || documents[2].path.find(L"D.md")==std::wstring::npos || documents[3].path.find(L"A.md")==std::wstring::npos) return 7;
    if(active!=3 || documents[active].edit!=selected || TabCtrl_GetCurSel(tabs)!=3) return 8;
    RECT first{},last{}; TabCtrl_GetItemRect(tabs,1,&first); TabCtrl_GetItemRect(tabs,3,&last);
    if(tabDropSlotAtX(tabs,first.left)!=2 || tabDropSlotAtX(tabs,last.right+20)!=4) return 9;
    SetWindowSubclass(tabs,tabPaintProc,1,0);
    int start=last.left+10, y=(last.top+last.bottom)/2;
    SendMessageW(tabs,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(start,y));
    SendMessageW(tabs,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(start+1,y));
    SendMessageW(tabs,WM_LBUTTONUP,0,MAKELPARAM(start+1,y));
    if(documents[3].path.find(L"A.md")==std::wstring::npos) return 12;
    RECT destination{}; TabCtrl_GetItemRect(tabs,2,&destination);
    SendMessageW(tabs,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(start,y));
    SendMessageW(tabs,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(destination.left+2,y));
    SendMessageW(tabs,WM_LBUTTONUP,0,MAKELPARAM(destination.left+2,y));
    if(documents[2].path.find(L"A.md")==std::wstring::npos) return 13;
    if(!moveTab(2,3)) return 14;
    writeSessionTo(saved);
    for(auto& doc:documents) DestroyWindow(doc.edit);
    documents.clear(); active=-1; TabCtrl_DeleteAllItems(tabs);
    restoreSessionFrom(saved);
    if(documents.size()!=4 || !documents[0].pinned || !documents[1].pinned || documents[2].pinned || documents[3].pinned) return 10;
    const wchar_t* expected[]={L"C.md",L"B.md",L"D.md",L"A.md"};
    for(int i=0;i<4;++i) if(documents[i].path.find(expected[i])==std::wstring::npos) return 11;
    std::puts("tab reorder and session restore passed");
    return 0;
}
