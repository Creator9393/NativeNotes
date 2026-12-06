#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include <cstdio>

int main() {
    for(int width:{480,640,899,900,1280}) {
        int side=sidebarWidth(width);
        if(side<160 || side>248 || width-side<320) return 1;
        if(side-9>side || side-60<12) return 2;
        if(side-56<side-60 || side-4>=side) return 3;
    }
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_BAR_CLASSES|ICC_TREEVIEW_CLASSES|ICC_TAB_CLASSES}; InitCommonControlsEx(&controls);
    mainWindow=CreateWindowExW(0,L"STATIC",L"",WS_POPUP|WS_CLIPCHILDREN,0,0,700,400,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    toolbar=CreateWindowExW(0,L"STATIC",L"",WS_CHILD,0,0,1,1,mainWindow,nullptr,nullptr,nullptr);
    filterBox=CreateWindowExW(0,L"EDIT",L"",WS_CHILD,0,0,1,1,mainWindow,nullptr,nullptr,nullptr);
    tree=CreateWindowExW(0,WC_TREEVIEWW,L"",WS_CHILD,0,0,1,1,mainWindow,nullptr,nullptr,nullptr);
    tabs=CreateWindowExW(0,WC_TABCONTROLW,L"",WS_CHILD,0,0,1,1,mainWindow,nullptr,nullptr,nullptr);
    statusBar=CreateWindowExW(0,STATUSCLASSNAMEW,L"",WS_CHILD,0,0,1,1,mainWindow,nullptr,nullptr,nullptr);
    preview=CreateWindowExW(0,L"STATIC",L"",WS_CHILD,0,0,1,1,mainWindow,nullptr,nullptr,nullptr);
    if(!mainWindow || !tree || !tabs || !statusBar) return 4;
    sidebarCollapsed=false; layout();
    RECT client{},treeRect{},previewRect{}; GetClientRect(mainWindow,&client);
    GetWindowRect(tree,&treeRect); MapWindowPoints(nullptr,mainWindow,reinterpret_cast<POINT*>(&treeRect),2);
    GetWindowRect(preview,&previewRect); MapWindowPoints(nullptr,mainWindow,reinterpret_cast<POINT*>(&previewRect),2);
    if(treeRect.right!=sidebarWidth(client.right)-2 || previewRect.left!=sidebarWidth(client.right)) return 5;
    sidebarCollapsed=true; layout();
    GetWindowRect(preview,&previewRect); MapWindowPoints(nullptr,mainWindow,reinterpret_cast<POINT*>(&previewRect),2);
    if(previewRect.left!=18 || IsWindowVisible(tree)) return 6;
    std::puts("narrow layout bounds passed");
    return 0;
}
