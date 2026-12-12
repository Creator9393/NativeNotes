#include "AppState.h"
#include "SettingsSession.h"
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <string>

namespace fs=std::filesystem;
namespace {
struct Cleanup {
    fs::path folder;
    ~Cleanup() { std::error_code ec; fs::remove_all(folder,ec); }
};
bool put(const fs::path& path) { std::ofstream out(path,std::ios::binary); out<<"x"; return bool(out); }
}

// Uses only a private temporary folder in place of Documents and settings.
int main() {
    const auto base=fs::canonical(fs::temp_directory_path())/
        (L"NativeNotes-first-run-test-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!fs::create_directory(base)) return 1;
    Cleanup cleanup{base};
    const auto state=base/L"state",documentsFolder=base/L"Documents",vault=documentsFolder/L"NativeNotes";
    fs::create_directory(state); fs::create_directory(documentsFolder);
    sessionPath.clear();
    if(firstRunWithoutState()) return 2;
    sessionPath=state/L"session.bin";
    if(!firstRunWithoutState()) return 3;
    for(const auto* name:{L"folder.bin",L"recent-vaults.bin",L"session.bin",L"settings.txt"}) {
        if(!put(state/name) || firstRunWithoutState()) return 4; // existing users keep their vault
        fs::remove(state/name);
    }
    if(!createDefaultVault(documentsFolder) || rootFolder!=vault.wstring() ||
       !fs::is_directory(vault) || !fs::is_empty(vault)) return 5;
    if(firstRunWithoutState()) return 6;
    rootFolder.clear(); loadRootFolder(); // second run restores the same vault
    if(rootFolder!=vault.wstring() || recentVaults().size()!=1 || recentVaults().front()!=vault.wstring()) return 7;
    const auto chosen=base/L"Notes";
    fs::create_directory(chosen);
    rootFolder=chosen.wstring(); saveRootFolder();
    rootFolder.clear(); loadRootFolder();
    if(rootFolder!=chosen.wstring()) return 8;
    // An existing folder with notes is reused untouched; a file in the way is refused.
    if(!put(vault/L"kept.md") || !createDefaultVault(documentsFolder) || fs::file_size(vault/L"kept.md")!=1) return 9;
    const auto blocked=base/L"Blocked";
    fs::create_directory(blocked);
    if(!put(blocked/L"NativeNotes") || createDefaultVault(blocked) || rootFolder!=vault.wstring()) return 10;
    std::puts("First run creates an empty default vault once; saved and implicit vaults are kept.");
    return 0;
}
