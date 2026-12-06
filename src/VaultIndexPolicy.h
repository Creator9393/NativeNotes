#pragma once
#include <windows.h>
#include <shlobj.h>
#include <filesystem>
#include <string>
#include <vector>
#include "VaultIndex.h"
#pragma comment(lib,"uuid.lib")

inline constexpr size_t vaultNoteLimit=5000;
inline constexpr size_t vaultEntryLimit=100000;
inline constexpr size_t vaultDirectoryLimit=10000;
inline constexpr uint64_t vaultTextBudget=32ull*1024*1024;
inline constexpr size_t vaultMetadataLimit=4096; // Per kind, per note.
inline constexpr size_t vaultMetadataCharLimit=4096;
inline constexpr uint64_t vaultIndexBudget=64ull*1024*1024;
inline uint64_t vaultIndexFootprint(const IndexedVaultFile& file) {
    uint64_t bytes=sizeof(file)+512+file.path.native().size()*sizeof(wchar_t)*2+file.text.capacity();
    for(const auto* list:{&file.headings,&file.links,&file.tags}) {
        bytes+=list->capacity()*sizeof(std::wstring);
        for(const auto& value:*list) bytes+=value.capacity()*sizeof(wchar_t);
    }
    return bytes;
}

inline std::wstring vaultCheckedPath(const std::filesystem::path& path) {
    std::error_code ec;
    auto absolute=std::filesystem::absolute(path,ec).lexically_normal();
    if(ec) absolute=path.lexically_normal();
    std::wstring name=absolute.wstring();
    HANDLE folder=CreateFileW(name.c_str(),0,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                             nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if(folder!=INVALID_HANDLE_VALUE) {
        DWORD size=GetFinalPathNameByHandleW(folder,nullptr,0,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
        if(size && size<32768) {
            std::wstring normalized(size,L'\0');
            DWORD length=GetFinalPathNameByHandleW(folder,normalized.data(),size,FILE_NAME_NORMALIZED|VOLUME_NAME_DOS);
            if(length && length<size) { normalized.resize(length); name=std::move(normalized); }
        }
        CloseHandle(folder);
    }
    if(name.compare(0,8,L"\\\\?\\UNC\\")==0) name=L"\\\\"+name.substr(8);
    else if(name.compare(0,4,L"\\\\?\\")==0) name.erase(0,4);
    for(auto& ch:name) if(ch==L'/') ch=L'\\';
    while(name.size()>3 && name.back()==L'\\') name.pop_back();
    return name;
}
inline bool vaultPathUnder(const std::wstring& path,const std::wstring& parent) {
    return !parent.empty() && path.size()>=parent.size() &&
           _wcsnicmp(path.c_str(),parent.c_str(),parent.size())==0 &&
           (path.size()==parent.size() || parent.back()==L'\\' || path[parent.size()]==L'\\');
}
inline bool vaultRootTooBroad(const std::filesystem::path& root) {
    if(root.empty()) return false;
    // Check the final directory too: a junction or mapped drive must not bypass this.
    const auto name=vaultCheckedPath(root);
    if(name.size()==3 && name[1]==L':' && name.back()==L'\\') return true;
    if(name.compare(0,2,L"\\\\")==0) {
        auto share=name.find(L'\\',2);
        if(share!=std::wstring::npos && name.find(L'\\',share+1)==std::wstring::npos) return true;
    }
    struct ProtectedPaths { std::vector<std::wstring> system; std::wstring profiles,profile; };
    static const auto protectedPaths=[] {
        auto known=[](REFKNOWNFOLDERID id) {
            PWSTR path=nullptr;
            std::wstring result;
            if(SUCCEEDED(SHGetKnownFolderPath(id,KF_FLAG_DONT_VERIFY,nullptr,&path)) && path)
                result=vaultCheckedPath(path);
            CoTaskMemFree(path);
            return result;
        };
        ProtectedPaths result;
        for(auto id:{&FOLDERID_Windows,&FOLDERID_ProgramFiles,&FOLDERID_ProgramFilesX64,
                     &FOLDERID_ProgramFilesX86,&FOLDERID_ProgramData})
            result.system.push_back(known(*id));
        result.profiles=known(FOLDERID_UserProfiles);
        result.profile=known(FOLDERID_Profile);
        return result;
    }();
    for(const auto& system:protectedPaths.system) if(vaultPathUnder(name,system)) return true;
    const auto& profiles=protectedPaths.profiles;
    if(vaultPathUnder(name,profiles) &&
       (name.size()==profiles.size() || name.find(L'\\',profiles.size()+1)==std::wstring::npos)) return true;
    return !protectedPaths.profile.empty() && _wcsicmp(name.c_str(),protectedPaths.profile.c_str())==0;
}
inline bool vaultIndexNote(const std::filesystem::path& file) {
    const auto ext=file.extension().wstring();
    return _wcsicmp(ext.c_str(),L".md")==0;
}
inline bool vaultExcludedDirectory(const std::filesystem::path& path,DWORD attrs) {
    if(attrs!=INVALID_FILE_ATTRIBUTES &&
       (attrs&(FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_SYSTEM|FILE_ATTRIBUTE_REPARSE_POINT))) return true;
    const auto name=path.filename().wstring();
    for(auto skipped:{L".git",L".hg",L".svn",L"node_modules",L"$Recycle.Bin",L"System Volume Information"})
        if(_wcsicmp(name.c_str(),skipped)==0) return true;
    return false;
}
