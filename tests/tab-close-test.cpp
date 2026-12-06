#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include <cstdio>

int main() {
    if(!LoadLibraryW(L"Scintilla.dll")) return 2;
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_TAB_CLASSES|ICC_BAR_CLASSES}; InitCommonControlsEx(&controls);
    mainWindow=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,600,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    tabs=CreateWindowExW(0,WC_TABCONTROLW,L"",WS_CHILD|WS_VISIBLE,0,0,600,34,mainWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
    statusBar=CreateWindowExW(0,STATUSCLASSNAMEW,L"",WS_CHILD,0,0,600,24,mainWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!mainWindow || !tabs || !statusBar) return 3;
    for(int i=0;i<3;++i) {
        auto edit=CreateWindowExW(0,L"Scintilla",L"",WS_CHILD,0,0,300,200,mainWindow,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!edit) return 4;
        documents.push_back({edit,L"",false,false});
        TCITEMW item{}; item.mask=TCIF_TEXT; item.pszText=const_cast<LPWSTR>(L"tab"); TabCtrl_InsertItem(tabs,i,&item);
    }
    active=1; TabCtrl_SetCurSel(tabs,active);
    HWND kept=documents[1].edit;
    closeDocument(0);
    if(documents.size()!=2 || active!=0 || documents[active].edit!=kept || TabCtrl_GetItemCount(tabs)!=2) return 5;
    RECT rect{}; TabCtrl_GetItemRect(tabs,1,&rect);
    tabPaintProc(tabs,WM_MBUTTONUP,0,MAKELPARAM((rect.left+rect.right)/2,(rect.top+rect.bottom)/2),0,0);
    if(documents.size()!=1 || active!=0 || documents[active].edit!=kept || TabCtrl_GetItemCount(tabs)!=1) return 6;
    std::puts("tab close flow passed");
    return 0;
}
