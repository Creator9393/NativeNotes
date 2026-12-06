#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain

int main() {
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_TREEVIEW_CLASSES};
    InitCommonControlsEx(&controls);
    auto instance=GetModuleHandleW(nullptr);
    mainWindow=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,400,300,nullptr,nullptr,instance,nullptr);
    tree=CreateWindowExW(0,WC_TREEVIEWW,L"",WS_CHILD,0,0,300,200,mainWindow,nullptr,instance,nullptr);
    if(!mainWindow || !tree) return 1;
    auto folder=std::filesystem::temp_directory_path()/(L"NativeNotes-vault-files-"+std::to_wstring(GetCurrentProcessId()));
    if(std::filesystem::exists(folder)) return 2;
    std::filesystem::create_directory(folder);
    auto regular=folder/L"regular.md", hidden=folder/L"hidden.md", system=folder/L"desktop.ini", hiddenFolder=folder/L"hidden-folder";
    { std::ofstream(regular)<<"regular"; std::ofstream(hidden)<<"hidden"; std::ofstream(system)<<"system"; }
    std::filesystem::create_directory(hiddenFolder);
    if(!SetFileAttributesW(hidden.c_str(),FILE_ATTRIBUTE_HIDDEN) ||
       !SetFileAttributesW(system.c_str(),FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM) ||
       !SetFileAttributesW(hiddenFolder.c_str(),FILE_ATTRIBUTE_HIDDEN)) return 3;
    hiddenItemsMode.store(HiddenItemsMode::Hide);
    fillFolder(TVI_ROOT,folder);
    if(!findTreePath(TreeView_GetRoot(tree),regular.wstring()) ||
       findTreePath(TreeView_GetRoot(tree),hidden.wstring()) ||
       findTreePath(TreeView_GetRoot(tree),system.wstring()) ||
       findTreePath(TreeView_GetRoot(tree),hiddenFolder.wstring())) return 4;
    TreeView_DeleteAllItems(tree); treePaths.clear();
    hiddenItemsMode.store(HiddenItemsMode::Show);
    fillFolder(TVI_ROOT,folder);
    if(!findTreePath(TreeView_GetRoot(tree),hidden.wstring()) ||
       !findTreePath(TreeView_GetRoot(tree),system.wstring()) ||
       !findTreePath(TreeView_GetRoot(tree),hiddenFolder.wstring())) return 5;
    SHELLFLAGSTATE settings{}; SHGetSettings(&settings,SSF_SHOWALLOBJECTS);
    if(explorerShowsHiddenItems()!=(settings.fShowAllObjects!=0)) return 6;
    if(shouldDisplayTreeEntry(FILE_ATTRIBUTE_HIDDEN,false) ||
       shouldDisplayTreeEntry(FILE_ATTRIBUTE_SYSTEM,false) ||
       !shouldDisplayTreeEntry(FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM,true) ||
       !shouldDisplayTreeEntry(INVALID_FILE_ATTRIBUTES,false)) return 7;
    if(classifyFileOpen(L"note.md")!=FileOpenKind::Text || classifyFileOpen(L"note.txt")!=FileOpenKind::Text ||
       classifyFileOpen(L"data.json")!=FileOpenKind::Text || classifyFileOpen(L"data.csv")!=FileOpenKind::Text ||
       classifyFileOpen(L"archive.zip")!=FileOpenKind::External || classifyFileOpen(L"document.pdf")!=FileOpenKind::External ||
       classifyFileOpen(L"image.png")!=FileOpenKind::External) return 8;
    for(const auto* name:{L"run.exe",L"run.bat",L"run.cmd",L"run.ps1",L"run.lnk"})
        if(classifyFileOpen(name)!=FileOpenKind::Executable) return 9;
    auto script=folder/L"would-run.cmd";
    { std::ofstream(script)<<"@echo off\r\n"; }
    HHOOK hook=SetWindowsHookExW(WH_CBT,[](int code,WPARAM w,LPARAM l)->LRESULT {
        if(code==HCBT_ACTIVATE) PostMessageW(reinterpret_cast<HWND>(w),WM_COMMAND,IDNO,0);
        return CallNextHookEx(nullptr,code,w,l);
    },nullptr,GetCurrentThreadId());
    if(!hook) return 10;
    bool opened=loadFile(script.wstring());
    UnhookWindowsHookEx(hook);
    if(opened || !documents.empty()) return 11;
    hiddenItemsMode.store(HiddenItemsMode::FollowExplorer);
    DestroyWindow(mainWindow);
    std::filesystem::remove_all(folder);
    return 0;
}
