#pragma once
#include <windows.h>
#include <atomic>
#include <filesystem>
#include <fstream>

// Quarantine only an existing, readable state file. Never overwrite an older
// diagnostic copy, and do not remove an unreadable/locked file.
inline bool backupCorruptState(const std::filesystem::path& path) {
    std::error_code ec;
    if(path.empty() || !std::filesystem::is_regular_file(path,ec)) return false;
    { std::ifstream probe(path,std::ios::binary); if(!probe) return false; }
    static std::atomic<unsigned long> serial{0};
    auto backup=path;
    backup+=L".corrupt."+std::to_wstring(GetCurrentProcessId())+L"."+
        std::to_wstring(GetTickCount64())+L"."+std::to_wstring(++serial)+L".bak";
    return MoveFileExW(path.c_str(),backup.c_str(),MOVEFILE_WRITE_THROUGH)!=0;
}
