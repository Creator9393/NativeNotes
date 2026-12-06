#pragma once
#include <windows.h>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct IndexedVaultFile {
    std::filesystem::path path;
    long long modified{};
    uintmax_t size{};
    std::string text;
    std::vector<std::wstring> headings, links, tags;
    bool searchable{};
};
struct VaultIndexSnapshot {
    std::wstring root;
    bool showHidden{};
    std::unordered_map<std::wstring,std::shared_ptr<const IndexedVaultFile>> files;
    std::unordered_set<std::wstring> directories;
    size_t notes{}, readFiles{};
};
enum class VaultIndexState { Ready, UnsafeRoot, LimitReached };
VaultIndexState vaultIndexState();
std::wstring vaultIndexNotice();
void warnUnsafeVaultRoot(HWND owner);
void startVaultIndex(const std::wstring& root,bool showHidden,const std::filesystem::path& dataDir,HWND owner,bool restart=false);
void stopVaultIndex();
std::shared_ptr<const VaultIndexSnapshot> vaultIndexSnapshot(const std::wstring& root,bool showHidden);
void receiveVaultIndexToast(HWND owner,WPARAM token);
void dismissVaultIndexToast(HWND owner);
void positionVaultIndexToast(HWND owner);
inline constexpr UINT vaultIndexToastMessage=WM_APP+9;
inline constexpr UINT vaultIndexStateMessage=WM_APP+14;
inline constexpr UINT_PTR vaultIndexToastTimer=4;
