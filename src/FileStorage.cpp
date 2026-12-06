#define UNICODE
#define _UNICODE
#include "UiLanguage.h"
#include "../resources/DocumentUiStrings.h"
#include "FileActions.h"
#include "FileStorageInternal.h"
#include "AppState.h"
#include "DialogAppearance.h"
#include "SettingsSession.h"
#include "SplitView.h"
#include <algorithm>
#include <filesystem>
#include "Encoding.h"
#include "LargeDocument.h"
#include "NoteLinks.h"
#include "Scintilla.h"
#include "../resources/FileSafetyStrings.h"
#include <new>

namespace {
struct FileHandle {
    HANDLE value=INVALID_HANDLE_VALUE;
    explicit FileHandle(HANDLE h=INVALID_HANDLE_VALUE):value(h) {}
    ~FileHandle(){if(valid()) CloseHandle(value);}
    FileHandle(const FileHandle&)=delete;
    FileHandle& operator=(const FileHandle&)=delete;
    bool valid() const {return value!=INVALID_HANDLE_VALUE;}
};
ULONGLONG fileTimeNumber(FILETIME time) {
    return (static_cast<ULONGLONG>(time.dwHighDateTime)<<32)|time.dwLowDateTime;
}
FileRevision revisionFromHandle(HANDLE handle) {
    FileRevision revision;
    BY_HANDLE_FILE_INFORMATION info{};
    if(!GetFileInformationByHandle(handle,&info) || (info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) ||
       GetFileType(handle)!=FILE_TYPE_DISK) return revision;
    revision.known=revision.exists=true;
    revision.volume=info.dwVolumeSerialNumber; revision.indexHigh=info.nFileIndexHigh; revision.indexLow=info.nFileIndexLow;
    revision.size=(static_cast<ULONGLONG>(info.nFileSizeHigh)<<32)|info.nFileSizeLow;
    revision.write=fileTimeNumber(info.ftLastWriteTime);
    FILE_BASIC_INFO basic{};
    if(GetFileInformationByHandleEx(handle,FileBasicInfo,&basic,sizeof(basic))) revision.change=basic.ChangeTime.QuadPart;
    return revision;
}
FileRevision missingRevision(DWORD error) {
    FileRevision revision;
    revision.known=error==ERROR_FILE_NOT_FOUND || error==ERROR_PATH_NOT_FOUND;
    return revision;
}
}

namespace fileStorage {
bool sameFileRevision(const FileRevision& a,const FileRevision& b) {
    if(!a.known || !b.known || a.exists!=b.exists) return false;
    if(!a.exists) return true;
    return a.volume==b.volume && a.indexHigh==b.indexHigh && a.indexLow==b.indexLow &&
           a.size==b.size && a.write==b.write && a.change==b.change;
}
bool showFileWarning(UINT id,const wchar_t* caption) {
    themedMessageBox(mainWindow,wikiUiText(id).c_str(),caption?caption:tr(IDS_DOC_SAVE_FILE),MB_ICONWARNING);
    return false;
}
}

// Keep ordinary display paths in documents, but give filesystem APIs
// extended, absolute paths so MAX_PATH does not cause false IO failures.
std::wstring ioFilePath(const std::wstring& path) {
    if(path.empty()) return {};
    if(path.compare(0,4,L"\\\\.\\")==0) return {};
    if(path.compare(0,4,L"\\\\?\\")==0) return path;
    DWORD length=GetFullPathNameW(path.c_str(),0,nullptr,nullptr);
    if(!length) return {};
    std::wstring absolute(length,L'\0');
    DWORD used=GetFullPathNameW(path.c_str(),length,absolute.data(),nullptr);
    if(!used || used>=length) return {};
    absolute.resize(used);
    if(absolute.size()<MAX_PATH-1) return absolute;
    if(absolute.compare(0,2,L"\\\\")==0) return L"\\\\?\\UNC\\"+absolute.substr(2);
    return L"\\\\?\\"+absolute;
}
FileRevision diskFileRevision(const std::wstring& path) {
    const auto native=ioFilePath(path);
    if(native.empty()) return {};
    FileHandle file(CreateFileW(native.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                               nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
    return file.valid()?revisionFromHandle(file.value):missingRevision(GetLastError());
}
FileReadResult readDocumentBytes(const std::wstring& path,std::string& bytes,FileRevision& revision) {
    bytes.clear(); revision={};
    const auto native=ioFilePath(path);
    if(native.empty()) return FileReadResult::Error;
    // Deny concurrent writers while reading the snapshot. A file replaced
    // at its name afterwards will not match the file identity at save time.
    FileHandle file(CreateFileW(native.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,
                               OPEN_EXISTING,FILE_FLAG_SEQUENTIAL_SCAN,nullptr));
    if(!file.valid()) return FileReadResult::Error;
    revision=revisionFromHandle(file.value);
    if(!revision.known) return FileReadResult::Error;
    if(revision.size>maxEditableFileBytes) return FileReadResult::TooLarge;
    try { bytes.resize(static_cast<size_t>(revision.size)); }
    catch(const std::bad_alloc&) { return FileReadResult::Error; }
    size_t offset=0;
    while(offset<bytes.size()) {
        DWORD read=0,wanted=static_cast<DWORD>((std::min)(bytes.size()-offset,size_t(1024*1024)));
        if(!ReadFile(file.value,bytes.data()+offset,wanted,&read,nullptr) || !read) {
            bytes.clear(); return FileReadResult::Error;
        }
        offset+=read;
    }
    if(!fileStorage::sameFileRevision(revision,revisionFromHandle(file.value))) { bytes.clear(); return FileReadResult::Error; }
    return FileReadResult::Ok;
}

bool writeDocumentFile(int i,const std::wstring& path,FileRevision* savedRevision) {
    if(i<0 || i>=static_cast<int>(documents.size()) || path.empty()) return false;
    auto& d=documents[i];
    const auto target=ioFilePath(path);
    if(target.empty()) return false;
    auto baseline=diskFileRevision(path);
    const bool sameTarget=!d.path.empty() && _wcsicmp(ioFilePath(d.path).c_str(),target.c_str())==0;
    if(sameTarget && d.recovered && !d.revision.known) return fileStorage::showFileWarning(IDS_FILE_RECOVERED_UNVERIFIED);
    if(!baseline.known || (sameTarget && d.revision.known && !fileStorage::sameFileRevision(d.revision,baseline)))
        return fileStorage::showFileWarning(IDS_FILE_CONFLICT);
    if(baseline.exists && (GetFileAttributesW(target.c_str())&FILE_ATTRIBUTE_READONLY))
        return fileStorage::showFileWarning(IDS_FILE_READONLY);
    auto length=static_cast<size_t>(sci(d.edit,SCI_GETLENGTH));
    if(length>maxEditableFileBytes) return fileStorage::showFileWarning(IDS_LARGE_OPEN_LIMIT);
    std::string bytes(length+1,'\0'); sci(d.edit,SCI_GETTEXT,length+1,reinterpret_cast<LPARAM>(bytes.data())); bytes.resize(length);
    std::string encoded;
    auto encoding=d.encoding==TextEncoding::Utf8 && d.bom?TextEncoding::Utf8Bom:d.encoding;
    if(!encodeDocumentText(bytes,encoding,encoded)) {
        themedMessageBox(mainWindow,tr(IDS_DOC_SAVE_ENCODING_FAILED),tr(IDS_DOC_ENC_CONFIRM),MB_ICONWARNING);
        return false;
    }
    if(encoded.size()>maxEditableFileBytes) return fileStorage::showFileWarning(IDS_LARGE_OPEN_LIMIT);
    // A crashed save or another editor may have left work behind. Never
    // truncate an existing temp name; generate an exclusive sibling.
    std::wstring temp;
    bool complete=false;
    {
        FileHandle tempFile;
        const auto parent=std::filesystem::path(target).parent_path();
        for(unsigned attempt=0;attempt<100;++attempt) {
            temp=ioFilePath((parent/(L".native-notes-"+std::to_wstring(GetCurrentProcessId())+L"-"+
                    std::to_wstring(GetTickCount64())+L"-"+std::to_wstring(attempt)+L".tmp")).wstring());
            tempFile.value=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(tempFile.valid() || GetLastError()!=ERROR_FILE_EXISTS) break;
        }
        if(!tempFile.valid()) { themedMessageBox(mainWindow,tr(IDS_DOC_SAVE_TEMP_FAILED),tr(IDS_DOC_SAVE_ERROR),MB_ICONERROR); return false; }
        size_t offset=0;
        while(offset<encoded.size()) {
            DWORD written=0,wanted=static_cast<DWORD>((std::min)(encoded.size()-offset,size_t(1024*1024)));
            if(!WriteFile(tempFile.value,encoded.data()+offset,wanted,&written,nullptr) || !written) break;
            offset+=written;
        }
        complete=offset==encoded.size() && FlushFileBuffers(tempFile.value)!=FALSE;
    }
    if(!complete) {
        DeleteFileW(temp.c_str());
        themedMessageBox(mainWindow,tr(IDS_DOC_SAVE_WRITE_FAILED),tr(IDS_DOC_SAVE_ERROR),MB_ICONERROR);
        return false;
    }
    // Block further in-place writers up to replacement, and verify that
    // the path did not change during encoding/temp-file creation.
    FileHandle original;
    if(baseline.exists) original.value=CreateFileW(target.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,
                                                 nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    const bool unchanged=baseline.exists?
        original.valid() && fileStorage::sameFileRevision(baseline,revisionFromHandle(original.value)) && fileStorage::sameFileRevision(baseline,diskFileRevision(path)):
        fileStorage::sameFileRevision(baseline,diskFileRevision(path));
    if(!unchanged) { DeleteFileW(temp.c_str()); return fileStorage::showFileWarning(IDS_FILE_CONFLICT); }
    bool replaced=baseline.exists
        ? ReplaceFileW(target.c_str(),temp.c_str(),nullptr,REPLACEFILE_IGNORE_MERGE_ERRORS,nullptr,nullptr)!=0
        : MoveFileExW(temp.c_str(),target.c_str(),MOVEFILE_WRITE_THROUGH)!=0;
    if (!replaced) {
        std::wstring message=uiFormat(IDS_DOC_SAVE_REPLACE_FAILED,{temp});
        themedMessageBox(mainWindow,message.c_str(),tr(IDS_DOC_SAVE_ERROR),MB_ICONERROR); return false;
    }
    auto revision=diskFileRevision(path);
    if(savedRevision) *savedRevision=revision;
    if(sameTarget) { d.revision=revision; synchronizeDocumentMetadata(i); }
    rememberSaveFolder(path);
    return true;
}
