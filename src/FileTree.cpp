#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/DocumentUiStrings.h"
#include "AppState.h"
#include "ScreenLayout.h"
#include "Ids.h"
#include "FileTree.h"
#include "SettingsSession.h"
#include "VaultSearch.h"
#include "VaultIndex.h"
#include "VaultIndexPolicy.h"
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <fstream>
#include <algorithm>

std::atomic<HiddenItemsMode> hiddenItemsMode{HiddenItemsMode::FollowExplorer};
static bool hiddenSettingObserved=false;
static bool previouslyShowedHidden=false;

bool explorerShowsHiddenItems() {
    SHELLFLAGSTATE settings{};
    SHGetSettings(&settings,SSF_SHOWALLOBJECTS);
    return settings.fShowAllObjects!=0;
}
static bool showHiddenTreeItems() {
    switch(hiddenItemsMode.load()) {
    case HiddenItemsMode::Show: return true;
    case HiddenItemsMode::Hide: return false;
    default: return explorerShowsHiddenItems();
    }
}
bool shouldDisplayTreeEntry(DWORD attributes,bool showHiddenItems) {
    return attributes==INVALID_FILE_ATTRIBUTES || showHiddenItems || (attributes&(FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM))==0;
}

HTREEITEM addTreeItem(HTREEITEM parent,const std::filesystem::path& path,bool folder,HTREEITEM after) {
    treePaths.push_back(std::make_unique<std::wstring>(path.wstring()));
    std::wstring label=path.filename().wstring();
    TVINSERTSTRUCTW ins{}; ins.hParent=parent; ins.hInsertAfter=after;
    ins.item.mask=TVIF_TEXT|TVIF_PARAM|TVIF_CHILDREN|TVIF_IMAGE|TVIF_SELECTEDIMAGE;
    ins.item.pszText=label.data(); ins.item.lParam=reinterpret_cast<LPARAM>(treePaths.back().get()); ins.item.cChildren=folder?1:0;
    ins.item.iImage=ins.item.iSelectedImage=folder?0:1;
    return TreeView_InsertItem(tree,&ins);
}
HTREEITEM findTreePath(HTREEITEM item,const std::wstring& path) {
    for(;item;item=TreeView_GetNextSibling(tree,item)) {
        TVITEMW data{}; data.mask=TVIF_PARAM; data.hItem=item;
        if(TreeView_GetItem(tree,&data)) {
            auto* itemPath=reinterpret_cast<std::wstring*>(data.lParam);
            if(itemPath && _wcsicmp(itemPath->c_str(),path.c_str())==0) return item;
        }
        if(auto found=findTreePath(TreeView_GetChild(tree,item),path)) return found;
    }
    return nullptr;
}
std::wstring treeItemPath(HTREEITEM item) {
    if(!item) return {};
    TVITEMW data{}; data.mask=TVIF_PARAM; data.hItem=item;
    if(!TreeView_GetItem(tree,&data) || !data.lParam) return {};
    return *reinterpret_cast<std::wstring*>(data.lParam);
}
void collectExpandedTreePaths(HTREEITEM item,std::vector<std::wstring>& paths) {
    for(;item;item=TreeView_GetNextSibling(tree,item)) {
        if(TreeView_GetItemState(tree,item,TVIS_EXPANDED)&TVIS_EXPANDED) {
            auto path=treeItemPath(item);
            if(!path.empty()) paths.push_back(std::move(path));
            collectExpandedTreePaths(TreeView_GetChild(tree,item),paths);
        }
    }
}
TreeRefreshState captureTreeState() {
    TreeRefreshState state;
    state.selected=treeItemPath(TreeView_GetSelection(tree));
    state.firstVisible=treeItemPath(TreeView_GetFirstVisible(tree));
    collectExpandedTreePaths(TreeView_GetRoot(tree),state.expanded);
    return state;
}
void restoreTreeState(const TreeRefreshState& state) {
    restoringTree=true;
    for(const auto& path:state.expanded)
        if(auto item=findTreePath(TreeView_GetRoot(tree),path)) TreeView_Expand(tree,item,TVE_EXPAND);
    restoringTree=false;
    auto selected=state.selected.empty()?nullptr:findTreePath(TreeView_GetRoot(tree),state.selected);
    if(selected) TreeView_SelectItem(tree,selected);
    else syncTreeSelection();
    if(!state.firstVisible.empty())
        if(auto item=findTreePath(TreeView_GetRoot(tree),state.firstVisible)) TreeView_SelectSetFirstVisible(tree,item);
}
void saveTreeState() {
    if(sessionPath.empty() || !tree) return;
    auto state=captureTreeState();
    auto selected=state.selected;
    std::error_code ec;
    if(!std::filesystem::is_directory(selected,ec)) selected=lastSelectedFolder;
    auto target=sessionPath.parent_path()/L"tree-state.bin", temp=target; temp+=L".tmp";
    std::ofstream out(temp,std::ios::binary|std::ios::trunc); if(!out) return;
    auto put=[&](const std::wstring& value) {
        uint32_t size=static_cast<uint32_t>(value.size());
        out.write(reinterpret_cast<const char*>(&size),sizeof(size));
        out.write(reinterpret_cast<const char*>(value.data()),size*sizeof(wchar_t));
    };
    out.write("NNT1",4); put(rootFolder); put(selected); put(state.firstVisible);
    uint32_t count=static_cast<uint32_t>(state.expanded.size());
    out.write(reinterpret_cast<const char*>(&count),sizeof(count));
    for(const auto& path:state.expanded) put(path);
    out.flush(); if(!out) return; out.close();
    MoveFileExW(temp.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}
void loadTreeState() {
    if(sessionPath.empty() || rootFolder.empty()) return;
    std::ifstream in(sessionPath.parent_path()/L"tree-state.bin",std::ios::binary); if(!in) return;
    char magic[4]{}; in.read(magic,4); if(std::string(magic,4)!="NNT1") return;
    auto get=[&](std::wstring& value) {
        uint32_t size=0; in.read(reinterpret_cast<char*>(&size),sizeof(size));
        if(!in || size>32767) return false;
        value.resize(size); in.read(reinterpret_cast<char*>(value.data()),size*sizeof(wchar_t));
        return static_cast<bool>(in);
    };
    std::wstring root; TreeRefreshState state;
    if(!get(root) || _wcsicmp(root.c_str(),rootFolder.c_str())!=0 || !get(state.selected) || !get(state.firstVisible)) return;
    uint32_t count=0; in.read(reinterpret_cast<char*>(&count),sizeof(count)); if(!in || count>1000) return;
    for(uint32_t i=0;i<count;++i) {
        std::wstring path; if(!get(path)) return;
        state.expanded.push_back(std::move(path));
    }
    std::error_code ec;
    if(!std::filesystem::is_directory(state.selected,ec)) state.selected.clear();
    if(!state.selected.empty()) {
        std::vector<std::wstring> parents;
        auto parent=std::filesystem::path(state.selected).parent_path();
        for(int depth=0;depth<30 && !parent.empty() && _wcsicmp(parent.c_str(),rootFolder.c_str())!=0;++depth) {
            parents.push_back(parent.wstring());
            auto next=parent.parent_path(); if(next==parent) break; parent=std::move(next);
        }
        std::reverse(parents.begin(),parents.end());
        state.expanded.insert(state.expanded.begin(),parents.begin(),parents.end());
    }
    lastSelectedFolder=state.selected;
    restoreTreeState(state);
}
void syncTreeSelection() {
    if(!tree || active<0) return;
    const auto& path=documents[active].path;
    HTREEITEM item=path.empty()?nullptr:findTreePath(TreeView_GetRoot(tree),path);
    if(TreeView_GetSelection(tree)!=item) TreeView_SelectItem(tree,item);
}
void sortFolderEntries(std::vector<FolderEntry>& entries) {
    std::sort(entries.begin(),entries.end(),[](const auto& a,const auto& b) {
        if (a.second!=b.second) return a.second;
        return _wcsicmp(a.first.filename().c_str(),b.first.filename().c_str())<0;
    });
}
void fillFolder(HTREEITEM parent,const std::filesystem::path& dir) {
    std::vector<FolderEntry> entries;
    std::error_code ec;
    bool showHidden=showHiddenTreeItems();
    for (auto it=std::filesystem::directory_iterator(dir,std::filesystem::directory_options::skip_permission_denied,ec); !ec && it!=std::filesystem::directory_iterator(); it.increment(ec)) {
        if(!shouldDisplayTreeEntry(GetFileAttributesW(it->path().c_str()),showHidden)) continue;
        if (it->is_directory(ec)) entries.emplace_back(it->path(),true);
        else if (it->is_regular_file(ec)) entries.emplace_back(it->path(),false);
    }
    sortFolderEntries(entries);
    for(const auto& entry:entries) addTreeItem(parent,entry.first,entry.second,TVI_LAST);
}
static void publishSearch(const std::vector<std::wstring>& paths,unsigned long long generation) {
    if (searchGeneration.load()!=generation) return;
    {
        std::lock_guard lock(searchMutex);
        if (searchStop || searchGeneration.load()!=generation) return;
        readyPaths=paths; readyGeneration=generation;
    }
    PostMessageW(mainWindow,WM_APP+2,static_cast<WPARAM>(generation),0);
}
static void searchFolder(const std::filesystem::path& dir,const std::wstring& query,int depth,
                         unsigned long long generation,bool showHidden,std::vector<std::wstring>& paths) {
    if (depth>20 || paths.size()>=MAX_SEARCH_RESULTS || searchGeneration.load()!=generation) return;
    auto pattern=(dir/L"*").wstring();
    for (int pass=0;pass<2 && paths.size()<MAX_SEARCH_RESULTS && searchGeneration.load()==generation;++pass) {
        WIN32_FIND_DATAW data{}; HANDLE handle=FindFirstFileW(pattern.c_str(),&data);
        if (handle==INVALID_HANDLE_VALUE) return;
        do {
            if (searchGeneration.load()!=generation) break;
            if (wcscmp(data.cFileName,L".")==0 || wcscmp(data.cFileName,L"..")==0) continue;
            if (!shouldDisplayTreeEntry(data.dwFileAttributes,showHidden)) continue;
            auto path=dir/data.cFileName;
            bool folder=(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)!=0;
            if (pass==0 && !folder && StrStrIW(data.cFileName,query.c_str())) {
                paths.push_back(path.wstring());
                if (paths.size()>=MAX_SEARCH_RESULTS) break;
            }
            if (pass==1 && folder && !(data.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)) searchFolder(path,query,depth+1,generation,showHidden,paths);
        } while (paths.size()<MAX_SEARCH_RESULTS && searchGeneration.load()==generation && FindNextFileW(handle,&data));
        FindClose(handle);
        if (pass==0 && depth==0) publishSearch(paths,generation);
    }
}
void searchWorker() {
    for (;;) {
        std::wstring root,query; unsigned long long generation;
        {
            std::unique_lock lock(searchMutex);
            searchWake.wait(lock,[]{return searchStop || searchPending;});
            if (searchStop) return;
            root=pendingRoot; query=pendingQuery; generation=pendingGeneration; searchPending=false;
        }
        std::vector<std::wstring> paths;
        searchFolder(root,query,0,generation,showHiddenTreeItems(),paths);
        publishSearch(paths,generation);
    }
}
void refreshTree(bool restartIndex) {
    previouslyShowedHidden=showHiddenTreeItems();
    if(mainWindow && GetPropW(mainWindow,L"NativeNotesVaultIndex"))
        startVaultIndex(rootFolder,previouslyShowedHidden,sessionPath.parent_path(),mainWindow,restartIndex);
    hiddenSettingObserved=true;
    auto generation=++searchGeneration;
    refreshState=captureTreeState();
    TreeView_DeleteAllItems(tree); treePaths.clear();
    if (rootFolder.empty() || vaultRootTooBroad(rootFolder)) return;
    wchar_t query[260]{}; GetWindowTextW(filterBox,query,260);
    if (!*query) { fillFolder(TVI_ROOT,rootFolder); restoreTreeState(refreshState); return; }
    {
        std::lock_guard lock(searchMutex);
        pendingRoot=rootFolder; pendingQuery=query; pendingGeneration=generation; searchPending=true;
    }
    searchWake.notify_one();
}
void refreshTreeIfHiddenSettingChanged() {
    if(hiddenSettingObserved && previouslyShowedHidden!=showHiddenTreeItems()) refreshTree();
}
bool openVaultFolder(const std::wstring& path) {
    std::error_code ec;
    if(path.empty() || !std::filesystem::is_directory(path,ec)) return false;
    auto normalized=std::filesystem::path(path).lexically_normal().wstring();
    if(vaultRootTooBroad(normalized)) { warnUnsafeVaultRoot(mainWindow); return false; }
    if(_wcsicmp(rootFolder.c_str(),normalized.c_str())==0) return true;
    if(vaultSearchVisible()) leaveVaultSearch();
    rootFolder=normalized; lastSelectedFolder.clear(); saveRootFolder(); rememberRecentVault(rootFolder);
    if(filterBox) SetWindowTextW(filterBox,L"");
    if(mainWindow) KillTimer(mainWindow,1);
    if(tree) refreshTree();
    layout(); if(mainWindow) InvalidateRect(mainWindow,nullptr,TRUE);
    return true;
}
std::wstring parentVaultFolder() {
    if(rootFolder.empty()) return L"";
    auto folder=std::filesystem::path(rootFolder).lexically_normal();
    auto parent=folder.parent_path();
    if(parent.empty() || parent==folder) return L"";
    std::error_code ec;
    return std::filesystem::is_directory(parent,ec)?parent.wstring():L"";
}
bool openParentVaultFolder() { return openVaultFolder(parentVaultFolder()); }
void chooseFolder() {
    HRESULT initialized=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    if(FAILED(initialized)) return;
    IFileOpenDialog* dialog=nullptr;
    HRESULT hr=CoCreateInstance(CLSID_FileOpenDialog,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog));
    if(FAILED(hr)) { CoUninitialize(); return; }
    DWORD options=0;
    if(SUCCEEDED(dialog->GetOptions(&options)))
        dialog->SetOptions(options|FOS_PICKFOLDERS|FOS_FORCEFILESYSTEM);
    dialog->SetTitle(tr(IDS_DOC_SELECT_VAULT));
    if(!rootFolder.empty() && !vaultRootTooBroad(rootFolder)) {
        IShellItem* initial=nullptr;
        if(SUCCEEDED(SHCreateItemFromParsingName(rootFolder.c_str(),nullptr,IID_PPV_ARGS(&initial)))) {
            dialog->SetFolder(initial);
            initial->Release();
        }
    }
    if(SUCCEEDED(dialog->Show(mainWindow))) {
        IShellItem* selected=nullptr;
        if(SUCCEEDED(dialog->GetResult(&selected))) {
            PWSTR path=nullptr;
            if(SUCCEEDED(selected->GetDisplayName(SIGDN_FILESYSPATH,&path))) {
                openVaultFolder(path);
                CoTaskMemFree(path);
            }
            selected->Release();
        }
    }
    dialog->Release();
    CoUninitialize();
}
std::wstring selectedTreePath() {
    HTREEITEM selected=TreeView_GetSelection(tree); if (!selected) return L"";
    TVITEMW item{}; item.mask=TVIF_PARAM; item.hItem=selected;
    if (!TreeView_GetItem(tree,&item) || !item.lParam) return L"";
    return *reinterpret_cast<std::wstring*>(item.lParam);
}
