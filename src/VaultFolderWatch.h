#pragma once
#include "VaultIndexPolicy.h"
#include "VaultIndex.h"
#include <algorithm>
#include <array>
#include <cstddef>

class VaultFolderWatch {
    std::filesystem::path root;
    HANDLE directory=INVALID_HANDLE_VALUE,event{};
    OVERLAPPED operation{};
    // 64 KiB is also the maximum change buffer for remote directories.
    alignas(DWORD) std::array<BYTE,64*1024> buffer{};
    bool pending{},rootChanged{};
    ULONGLONG nextProbe{};
    static constexpr DWORD probeInterval=1000;

    HANDLE openRoot() const {
        auto attrs=GetFileAttributesW(root.c_str());
        if(attrs==INVALID_FILE_ATTRIBUTES || !(attrs&FILE_ATTRIBUTE_DIRECTORY)) return INVALID_HANDLE_VALUE;
        return CreateFileW(root.c_str(),FILE_LIST_DIRECTORY,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                           nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OVERLAPPED,nullptr);
    }
    void closeRoot() {
        if(pending) {
            CancelIoEx(directory,&operation);
            DWORD bytes{};
            GetOverlappedResult(directory,&operation,&bytes,TRUE);
        }
        pending=false;
        if(directory!=INVALID_HANDLE_VALUE) CloseHandle(directory);
        directory=INVALID_HANDLE_VALUE;
    }
    static bool sameRoot(HANDLE a,HANDLE b) {
        BY_HANDLE_FILE_INFORMATION first{},second{};
        // Some filesystems cannot report a stable file identity. Do not
        // rebuild the entire index on every timer tick just for that
        // metadata failure; a missing path still triggers a rebind.
        if(!GetFileInformationByHandle(a,&first) || !GetFileInformationByHandle(b,&second) ||
           !(first.nFileIndexHigh || first.nFileIndexLow) || !(second.nFileIndexHigh || second.nFileIndexLow))
            return true;
        return first.dwVolumeSerialNumber==second.dwVolumeSerialNumber &&
            first.nFileIndexHigh==second.nFileIndexHigh && first.nFileIndexLow==second.nFileIndexLow;
    }
    bool probeRoot() {
        const auto now=GetTickCount64();
        if(now<nextProbe) return false;
        nextProbe=now+probeInterval;
        auto fresh=openRoot();
        if(fresh==INVALID_HANDLE_VALUE && directory==INVALID_HANDLE_VALUE) return false;
        if(fresh!=INVALID_HANDLE_VALUE && directory!=INVALID_HANDLE_VALUE && sameRoot(fresh,directory)) {
            CloseHandle(fresh);
            if(!pending) arm();
            return false;
        }
        // ReadDirectoryChangesW watches children, not rename/removal of
        // the watched directory itself. Rebind by pathname, not the old
        // handle which may still refer to a now-renamed folder.
        closeRoot();
        directory=fresh;
        arm();
        rootChanged=true;
        return true;
    }

    void arm() {
        if(directory==INVALID_HANDLE_VALUE || !event) return;
        ResetEvent(event);
        operation={};
        operation.hEvent=event;
        pending=ReadDirectoryChangesW(directory,buffer.data(),static_cast<DWORD>(buffer.size()),TRUE,
            FILE_NOTIFY_CHANGE_FILE_NAME|FILE_NOTIFY_CHANGE_DIR_NAME|FILE_NOTIFY_CHANGE_ATTRIBUTES|
            FILE_NOTIFY_CHANGE_LAST_WRITE|FILE_NOTIFY_CHANGE_SIZE,nullptr,&operation,nullptr)!=FALSE;
    }
    bool relevant(const FILE_NOTIFY_INFORMATION& change,const VaultIndexSnapshot& index) const {
        std::filesystem::path relative(std::wstring(change.FileName,change.FileNameLength/sizeof(wchar_t)));
        auto full=root/relative;
        for(auto parent=full.parent_path();parent!=root && !parent.empty();parent=parent.parent_path())
            if(vaultExcludedDirectory(parent,GetFileAttributesW(parent.c_str()))) return false;
        const auto attributes=GetFileAttributesW(full.c_str());
        const bool exists=attributes!=INVALID_FILE_ATTRIBUTES;
        const bool folder=exists && (attributes&FILE_ATTRIBUTE_DIRECTORY);
        if(vaultIndexNote(full) && !folder) return true;
        const bool hadFolder=index.directories.find(full.wstring())!=index.directories.end();
        if(folder) return hadFolder==vaultExcludedDirectory(full,attributes);
        return !exists && hadFolder; // Ignore log, session and cache file changes.
    }
    bool collect(const VaultIndexSnapshot& index) {
        DWORD bytes{};
        const BOOL ok=GetOverlappedResult(directory,&operation,&bytes,FALSE);
        const auto error=ok?ERROR_SUCCESS:GetLastError();
        pending=false;
        if(!ok && error!=ERROR_NOTIFY_ENUM_DIR) return false;
        bool changed=bytes==0; // Overflow: conservatively recheck once.
        for(size_t offset=0;offset+offsetof(FILE_NOTIFY_INFORMATION,FileName)<=bytes;) {
            const auto& change=*reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(buffer.data()+offset);
            const size_t record=offsetof(FILE_NOTIFY_INFORMATION,FileName)+change.FileNameLength;
            if(record>bytes-offset) { changed=true; break; }
            if(relevant(change,index)) changed=true;
            if(!change.NextEntryOffset) break;
            if(change.NextEntryOffset<record || change.NextEntryOffset>bytes-offset) { changed=true; break; }
            offset+=change.NextEntryOffset;
        }
        arm();
        return changed;
    }
public:
    enum class Wake { Request, Notes, Timeout };
    explicit VaultFolderWatch(const std::wstring& path):root(path) {
        directory=openRoot();
        event=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        operation.hEvent=event;
        arm();
        nextProbe=GetTickCount64()+probeInterval;
    }
    VaultFolderWatch(const VaultFolderWatch&)=delete;
    ~VaultFolderWatch() {
        closeRoot();
        if(event) CloseHandle(event);
    }
    bool takeRootChanged() {
        const bool changed=rootChanged;
        rootChanged=false;
        return changed;
    }
    Wake wait(HANDLE request,const VaultIndexSnapshot& index,DWORD timeout=INFINITE) {
        const auto started=GetTickCount64();
        for(;;) {
            if(WaitForSingleObject(request,0)==WAIT_OBJECT_0) return Wake::Request;
            if(probeRoot()) return Wake::Notes;
            const auto now=GetTickCount64();
            const auto elapsed=now-started;
            const DWORD untilProbe=static_cast<DWORD>(nextProbe>now?nextProbe-now:0);
            const DWORD remaining=timeout==INFINITE?INFINITE:
                elapsed>=timeout?0:static_cast<DWORD>(timeout-elapsed);
            const DWORD delay=(std::min)(untilProbe,remaining);
            HANDLE signals[]{request,event};
            DWORD status=WaitForMultipleObjects(pending?2:1,signals,FALSE,delay);
            if(status==WAIT_TIMEOUT) {
                if(timeout!=INFINITE && GetTickCount64()-started>=timeout) return Wake::Timeout;
                continue;
            }
            if(status!=WAIT_OBJECT_0+1) return Wake::Request;
            if(collect(index)) return Wake::Notes;
        }
    }
};
