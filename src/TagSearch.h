#pragma once
#include <windows.h>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

using VaultTags = std::map<std::filesystem::path,std::vector<std::wstring>>;
VaultTags currentVaultTags();
std::map<std::wstring,size_t> tagUsage(const VaultTags& catalog,bool parents);
std::vector<std::filesystem::path> notesWithTag(const VaultTags& catalog,const std::wstring& tag);
std::vector<std::wstring> tagCompletionOptions(const std::wstring& query);
void showTagSearch(const std::wstring& tag={});
void refreshTagSearch();
void scheduleTagSearchRefresh();
void rethemeTagSearch();
bool openEditorTagAt(HWND edit,LPARAM point);
inline constexpr UINT tagSearchRefreshMessage=WM_APP+12;
