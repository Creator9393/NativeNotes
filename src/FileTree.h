#pragma once
#include <windows.h>
#include <commctrl.h>
#include <filesystem>
#include <string>
#include <vector>
#include <atomic>

struct TreeRefreshState { std::vector<std::wstring> expanded; std::wstring selected, firstVisible; };
using FolderEntry=std::pair<std::filesystem::path,bool>;
enum class HiddenItemsMode { FollowExplorer, Show, Hide };
extern std::atomic<HiddenItemsMode> hiddenItemsMode;
bool explorerShowsHiddenItems();
bool shouldDisplayTreeEntry(DWORD attributes,bool showHiddenItems);
HTREEITEM addTreeItem(HTREEITEM parent,const std::filesystem::path& path,bool folder,HTREEITEM after=TVI_SORT);
HTREEITEM findTreePath(HTREEITEM item,const std::wstring& path);
std::wstring treeItemPath(HTREEITEM item);
void collectExpandedTreePaths(HTREEITEM item,std::vector<std::wstring>& paths);
TreeRefreshState captureTreeState();
void restoreTreeState(const TreeRefreshState& state);
void saveTreeState();
void loadTreeState();
void syncTreeSelection();
void sortFolderEntries(std::vector<FolderEntry>& entries);
void fillFolder(HTREEITEM parent,const std::filesystem::path& dir);
void searchWorker();
void refreshTree(bool restartIndex=false);
void refreshTreeIfHiddenSettingChanged();
void chooseFolder();
bool openVaultFolder(const std::wstring& path);
bool openParentVaultFolder();
std::wstring parentVaultFolder();
std::wstring selectedTreePath();
