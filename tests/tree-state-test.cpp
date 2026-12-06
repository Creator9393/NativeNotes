#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include <cstdio>

int main() {
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_TREEVIEW_CLASSES}; InitCommonControlsEx(&controls);
    auto base=std::filesystem::temp_directory_path()/(L"NativeNotes-tree-state-test-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!std::filesystem::create_directory(base)) return 1;
    struct Cleanup { std::filesystem::path path; ~Cleanup(){std::error_code ec;std::filesystem::remove_all(path,ec);} } cleanup{base};
    auto root=base/L"root", parent=root/L"Parent", child=parent/L"Child";
    std::filesystem::create_directories(child);
    sessionPath=base/L"session.bin"; rootFolder=root.wstring();
    tree=CreateWindowExW(0,WC_TREEVIEWW,L"",WS_POPUP|TVS_HASBUTTONS,0,0,300,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!tree) return 1;
    fillFolder(TVI_ROOT,root);
    auto parentItem=findTreePath(TreeView_GetRoot(tree),parent.wstring());
    if(!parentItem) return 2;
    fillFolder(parentItem,parent);
    TreeView_Expand(tree,parentItem,TVE_EXPAND);
    auto childItem=findTreePath(TreeView_GetRoot(tree),child.wstring());
    if(!childItem) return 3;
    TreeView_SelectItem(tree,childItem);
    saveTreeState();
    TreeView_DeleteAllItems(tree); treePaths.clear(); fillFolder(TVI_ROOT,root);
    fillFolder(findTreePath(TreeView_GetRoot(tree),parent.wstring()),parent);
    loadTreeState();
    if(treeItemPath(TreeView_GetSelection(tree))!=child.wstring()) return 4;
    auto restoredParent=findTreePath(TreeView_GetRoot(tree),parent.wstring());
    if(!restoredParent || !(TreeView_GetItemState(tree,restoredParent,TVIS_EXPANDED)&TVIS_EXPANDED)) return 5;
    DestroyWindow(tree);
    std::puts("tree selection restored");
    return 0;
}
