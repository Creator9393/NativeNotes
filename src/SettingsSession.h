#pragma once
#include <filesystem>
#include <string>
#include <vector>

void initSessionPath();
// An explicit portable marker takes priority over the shared user profile.
bool initPortableSessionPath(const std::filesystem::path& executable);
// True only when no saved state exists yet; checked before loading the vault.
bool firstRunWithoutState();
// Creates and selects <documents>/NativeNotes (folder only, no files).
bool createDefaultVault(const std::filesystem::path& documentsFolder);
void loadRootFolder();
void saveRootFolder();
void loadRecentVaults();
void rememberRecentVault(const std::wstring& path);
void removeRecentVault(const std::wstring& path);
void retargetRecentVaults(const std::wstring& oldPath,const std::wstring& newPath);
const std::vector<std::wstring>& recentVaults();
inline bool alwaysNewWindow=false;
void loadSettings();
std::wstring takeMissingFontNotice();
void saveSettings();
void loadWebSearchSites();
void saveWebSearchSites();
void loadLastSaveFolder();
void rememberSaveFolder(const std::wstring& path);
void persistLastSaveFolder();
void refreshRecentMenu();
void persistRecent();
void rememberRecent(const std::wstring& path);
void loadRecent();
void writeSessionTo(const std::filesystem::path& target);
void writeSession();
inline constexpr unsigned sessionRecoveryTimer=0x534e;
void scheduleSessionRecovery();
void finishSessionRecovery();
void restoreSessionFrom(const std::filesystem::path& source);
void saveNamedSession();
void restoreSession();
std::wstring chooseSessionFile(bool save);
bool validSessionFile(const std::wstring& path);
void loadNamedSession();
