#include "UiLanguage.h"
#include "../resources/DocumentUiStrings.h"
#include "AppState.h"
#include "Ids.h"
#include "TextUtil.h"
#include "SettingsSession.h"
#include "StoreBuild.h"
#include "VaultIndexPolicy.h"
#include "CorruptStateBackup.h"
#include "SettingsPersistenceInternal.h"
#include <shlobj.h>
#include <fstream>
#include <algorithm>
#include <cstdint>
#include <utility>

static std::vector<std::wstring> recentVaultPaths;
static bool portableSession=false;

const std::vector<std::wstring>& recentVaults() { return recentVaultPaths; }
void loadRecentVaults() {
    recentVaultPaths.clear();
    if(sessionPath.empty()) return;
    auto target=sessionPath.parent_path()/L"recent-vaults.bin";
    std::ifstream in(target,std::ios::binary);
    if(!in) return;
    auto invalid=[&]{recentVaultPaths.clear(); in.close(); backupCorruptState(target);};
    uint32_t count=0; in.read(reinterpret_cast<char*>(&count),sizeof(count));
    if(!in || count>10) { invalid(); return; }
    for(uint32_t i=0;i<count;++i) {
        uint32_t length=0; in.read(reinterpret_cast<char*>(&length),sizeof(length));
        if(!in || length==0 || length>32767) { invalid(); return; }
        std::wstring path(length,L'\0');
        in.read(reinterpret_cast<char*>(path.data()),length*sizeof(wchar_t));
        if(!in || path.find(L'\0')!=std::wstring::npos) { invalid(); return; }
        recentVaultPaths.push_back(std::move(path));
    }
    if(in.peek()!=std::char_traits<char>::eof()) invalid();
}
static void persistRecentVaults() {
    if(sessionPath.empty()) return;
    auto target=sessionPath.parent_path()/L"recent-vaults.bin",temp=target; temp+=L".tmp";
    std::ofstream out(temp,std::ios::binary|std::ios::trunc); if(!out) return;
    uint32_t count=static_cast<uint32_t>(recentVaultPaths.size());
    out.write(reinterpret_cast<const char*>(&count),sizeof(count));
    for(const auto& item:recentVaultPaths) {
        uint32_t length=static_cast<uint32_t>(item.size());
        out.write(reinterpret_cast<const char*>(&length),sizeof(length));
        out.write(reinterpret_cast<const char*>(item.data()),length*sizeof(wchar_t));
    }
    out.flush(); if(!out) return; out.close();
    MoveFileExW(temp.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}
void rememberRecentVault(const std::wstring& path) {
    if(path.empty()) return;
    if(!recentVaultPaths.empty() && recentVaultPaths.front()==path) return;
    recentVaultPaths.erase(std::remove_if(recentVaultPaths.begin(),recentVaultPaths.end(),
        [&](const auto& item){ return _wcsicmp(item.c_str(),path.c_str())==0; }),recentVaultPaths.end());
    recentVaultPaths.insert(recentVaultPaths.begin(),path);
    if(recentVaultPaths.size()>10) recentVaultPaths.resize(10);
    persistRecentVaults();
}
void removeRecentVault(const std::wstring& path) {
    auto end=std::remove_if(recentVaultPaths.begin(),recentVaultPaths.end(),
        [&](const auto& item){ return _wcsicmp(item.c_str(),path.c_str())==0; });
    if(end==recentVaultPaths.end()) return;
    recentVaultPaths.erase(end,recentVaultPaths.end());
    persistRecentVaults();
}
void retargetRecentVaults(const std::wstring& oldPath,const std::wstring& newPath) {
    bool changed=false;
    for(auto& path:recentVaultPaths) {
        if(_wcsicmp(path.c_str(),oldPath.c_str())==0 ||
           (path.size()>oldPath.size() && _wcsnicmp(path.c_str(),oldPath.c_str(),oldPath.size())==0 &&
            (path[oldPath.size()]==L'\\' || path[oldPath.size()]==L'/'))) {
            path=newPath+path.substr(oldPath.size()); changed=true;
        }
    }
    if(changed) persistRecentVaults();
}

bool initPortableSessionPath(const std::filesystem::path& executable) {
    if constexpr(storeBuild) return false;
    std::error_code ec;
    portableSession=!executable.empty() &&
        std::filesystem::is_regular_file(executable.parent_path()/L"NativeNotes.portable",ec);
    if(!portableSession) return false;
    sessionPath.clear();
    auto dir=executable.parent_path()/L"NativeNotes-data";
    ec.clear(); std::filesystem::create_directories(dir,ec);
    if(!ec) sessionPath=dir/L"session.bin";
    // Never fall back to installed settings, even if the portable directory
    // is unwritable. A portable copy must stay independent of installed copies.
    return true;
}

void initSessionPath() {
    if constexpr(storeBuild) {
        // Keep the same profile even when directory creation is temporarily denied.
        // Never probe portable markers or use a directory next to the Store binary.
        sessionPath.clear();
        wchar_t local[MAX_PATH]{};
        if(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,local)!=S_OK || !*local) return;
        sessionPath=std::filesystem::path(local)/settingsFolderName/L"session.bin";
        std::error_code ec;
        std::filesystem::create_directories(sessionPath.parent_path(),ec);
        return;
    }
    wchar_t executable[32768]{};
    const auto length=GetModuleFileNameW(nullptr,executable,static_cast<DWORD>(std::size(executable)));
    std::filesystem::path executablePath;
    if(length && length<std::size(executable)) executablePath=executable;
    if(initPortableSessionPath(executablePath)) return;
    wchar_t local[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,SHGFP_TYPE_CURRENT,local))) {
        auto dir=std::filesystem::path(local)/settingsFolderName;
        std::error_code ec; std::filesystem::create_directories(dir,ec);
        if (!ec) {
            auto probe=dir/L"write-test.tmp";
            std::ofstream test(probe,std::ios::binary|std::ios::trunc);
            if (test) { test.close(); std::filesystem::remove(probe,ec); sessionPath=dir/L"session.bin"; }
        }
    }
    if (sessionPath.empty()) {
        if(executablePath.empty()) return;
        auto dir=executablePath.parent_path()/L"NativeNotes-data";
        std::error_code ec; std::filesystem::create_directories(dir,ec);
        if (!ec) sessionPath=dir/L"session.bin";
    }
}
bool firstRunWithoutState() {
    if(sessionPath.empty()) return false;
    // Any state file means an existing user, including one who never picked a
    // vault and has been using Documents. Unreadable state is not a first run.
    for(const auto* name:{L"folder.bin",L"recent-vaults.bin",L"session.bin",L"settings.txt"}) {
        std::error_code ec;
        if(std::filesystem::status(sessionPath.parent_path()/name,ec).type()!=std::filesystem::file_type::not_found) return false;
    }
    return true;
}
bool createDefaultVault(const std::filesystem::path& documentsFolder) {
    const auto vault=documentsFolder/L"NativeNotes";
    std::error_code ec;
    std::filesystem::create_directories(vault,ec);
    if(!std::filesystem::is_directory(vault,ec)) return false;
    rootFolder=vault.wstring();
    saveRootFolder(); // later runs must find this choice
    rememberRecentVault(rootFolder);
    return true;
}
void loadRootFolder() {
    const bool firstRun=firstRunWithoutState();
    loadRecentVaults();
    if (!sessionPath.empty()) {
        auto target=sessionPath.parent_path()/L"folder.bin";
        std::ifstream in(target,std::ios::binary);
        uint32_t count=0; in.read(reinterpret_cast<char*>(&count),sizeof(count));
        if (in && count>0 && count<32768) {
            std::wstring path(count,L'\0'); in.read(reinterpret_cast<char*>(path.data()),count*sizeof(wchar_t));
            std::error_code ec;
            if(in && path.find(L'\0')==std::wstring::npos && in.peek()==std::char_traits<char>::eof()) {
                if(std::filesystem::is_directory(path,ec)) {
                rootFolder=std::move(path);
                if(!vaultRootTooBroad(rootFolder)) rememberRecentVault(rootFolder);
                return;
                }
                // The folder could have been moved or removed; it is not corruption.
                in.close();
            }
        }
        if(in.is_open()) { in.close(); backupCorruptState(target); }
    }
    if(portableSession) { rootFolder.clear(); return; }
    wchar_t personalFolder[MAX_PATH]{};
    if(SUCCEEDED(SHGetFolderPathW(nullptr,CSIDL_PERSONAL,nullptr,SHGFP_TYPE_CURRENT,personalFolder))) {
        if(firstRun && createDefaultVault(personalFolder)) return;
        rootFolder=personalFolder;
    }
    rememberRecentVault(rootFolder);
}
void saveRootFolder() {
    if(sessionPath.empty() || rootFolder.empty()) return;
    auto target=sessionPath.parent_path()/L"folder.bin", temp=target; temp+=L".tmp";
    std::ofstream out(temp,std::ios::binary|std::ios::trunc); if(!out) return;
    uint32_t count=static_cast<uint32_t>(rootFolder.size());
    out.write(reinterpret_cast<const char*>(&count),sizeof(count));
    out.write(reinterpret_cast<const char*>(rootFolder.data()),count*sizeof(wchar_t));
    out.flush(); if(!out) return; out.close();
    MoveFileExW(temp.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}

void loadLastSaveFolder() {
    lastSaveFolder.clear();
    if(sessionPath.empty()) return;
    auto target=sessionPath.parent_path()/L"last-save-folder.txt";
    std::ifstream in(target,std::ios::binary);
    if(!in) return;
    std::string bytes(32768*4,'\0'); in.read(bytes.data(),bytes.size());
    bytes.resize(static_cast<size_t>(in.gcount()));
    if(bytes.size()>=32768*4 || in.bad() || !validStateUtf8(bytes)) { in.close(); backupCorruptState(target); return; }
    if(bytes.empty()) return;
    auto folder=wideUtf8(bytes);
    std::error_code ec;
    if(std::filesystem::is_directory(folder,ec)) lastSaveFolder=std::move(folder);
}
void rememberSaveFolder(const std::wstring& path) {
    auto folder=std::filesystem::path(path).parent_path();
    if(folder.empty()) return;
    lastSaveFolder=folder.wstring();
    persistLastSaveFolder();
}
void persistLastSaveFolder() {
    if(sessionPath.empty()) return;
    auto target=sessionPath.parent_path()/L"last-save-folder.txt",temp=target;
    temp+=L".tmp";
    std::ofstream out(temp,std::ios::binary|std::ios::trunc);
    if(!out) return;
    auto bytes=utf8(lastSaveFolder);
    out.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    out.flush(); if(!out) return; out.close();
    MoveFileExW(temp.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}

void refreshRecentMenu() {
    if(!recentMenu) return;
    while(GetMenuItemCount(recentMenu)>0) DeleteMenu(recentMenu,0,MF_BYPOSITION);
    recentMenuLabels.clear();
    if(recentFiles.empty()) AppendMenuW(recentMenu,MF_GRAYED,0,tr(IDS_DOC_NO_RECENT_FILE));
    for(size_t i=0;i<recentFiles.size();++i)
        AppendMenuW(recentMenu,MF_STRING,ID_RECENT_BASE+static_cast<UINT>(i),recentFiles[i].c_str());
    for(int i=0;i<GetMenuItemCount(recentMenu);++i) {
        wchar_t label[1024]{};
        GetMenuStringW(recentMenu,i,label,1024,MF_BYPOSITION);
        auto name=std::make_unique<std::wstring>(label);
        MENUITEMINFOW item{}; item.cbSize=sizeof(item); item.fMask=MIIM_FTYPE|MIIM_DATA;
        item.fType=MFT_OWNERDRAW; item.dwItemData=reinterpret_cast<ULONG_PTR>(name.get());
        if(SetMenuItemInfoW(recentMenu,i,TRUE,&item)) recentMenuLabels.push_back(std::move(name));
    }
    if(menuBrush) {
        MENUINFO appearance{}; appearance.cbSize=sizeof(appearance); appearance.fMask=MIM_BACKGROUND;
        appearance.hbrBack=menuBrush; SetMenuInfo(recentMenu,&appearance);
    }
}
void persistRecent() {
    if(sessionPath.empty()) return;
    auto target=sessionPath.parent_path()/L"recent.txt",temp=target; temp+=L".tmp";
    std::ofstream out(temp,std::ios::binary|std::ios::trunc);
    for(const auto& value:recentFiles) out<<utf8(value)<<'\n';
    out.flush(); out.close();
    if(!out) return;
    MoveFileExW(temp.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}
void rememberRecent(const std::wstring& path) {
    if(path.empty()) return;
    recentFiles.erase(std::remove_if(recentFiles.begin(),recentFiles.end(),[&](const auto& value){return _wcsicmp(value.c_str(),path.c_str())==0;}),recentFiles.end());
    recentFiles.insert(recentFiles.begin(),path);
    if(recentFiles.size()>10) recentFiles.resize(10);
    refreshRecentMenu(); persistRecent();
}
void loadRecent() {
    if(sessionPath.empty()) return;
    auto target=sessionPath.parent_path()/L"recent.txt";
    std::error_code ec;
    auto size=std::filesystem::file_size(target,ec);
    if(ec) return;
    if(size>10ull*32768*4) { backupCorruptState(target); return; }
    std::ifstream in(target,std::ios::binary);
    std::string line;
    while(recentFiles.size()<10 && std::getline(in,line)) {
        if(!validStateUtf8(line) || line.size()>32768*4) {
            recentFiles.clear(); in.close(); backupCorruptState(target); break;
        }
        auto value=wideUtf8(line);
        if(!value.empty()) recentFiles.push_back(value);
    }
    refreshRecentMenu();
}
