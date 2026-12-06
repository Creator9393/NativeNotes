#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "ImageAttachments.h"
#include "CorruptStateBackup.h"
#include "AppState.h"
#include "Scintilla.h"
#include "SplitView.h"
#include "TextUtil.h"
#include "NoteLinks.h"
#include "FileTree.h"
#include "../resources/ImageStrings.h"
#include <shellapi.h>
#include <algorithm>
#include <fstream>

namespace fs=std::filesystem;
std::wstring imageViewerPath;

namespace {
fs::path attachmentFolder(const fs::path& note) {
    if(note.empty() || note.parent_path().empty()) return {};
    auto folder=note.parent_path()/L"attachments";
    if(!CreateDirectoryW(folder.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS) return {};
    const auto attrs=GetFileAttributesW(folder.c_str());
    if(attrs==INVALID_FILE_ATTRIBUTES || !(attrs&FILE_ATTRIBUTE_DIRECTORY) || (attrs&FILE_ATTRIBUTE_REPARSE_POINT)) return {};
    return folder;
}
std::wstring safeStem(std::wstring stem) {
    for(auto& ch:stem) if(ch==L'[' || ch==L']' || ch==L'|') ch=L'_';
    if(stem.size()>180) {
        stem.resize(180);
        if(stem.back()>=0xd800 && stem.back()<=0xdbff) stem.pop_back();
    }
    return stem.empty()?L"image":stem;
}
fs::path numberedName(const fs::path& folder,const std::wstring& stem,const std::wstring& extension,int suffix) {
    return folder/(stem+(suffix>1?L" ("+std::to_wstring(suffix)+L")":std::wstring{})+extension);
}
bool existingDestination(const fs::path& path,DWORD error) {
    return error==ERROR_FILE_EXISTS || error==ERROR_ALREADY_EXISTS || GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES;
}
ImageAttachment writeAttachment(const fs::path& note,const std::vector<BYTE>& png,const SYSTEMTIME& time) {
    if(note.empty() || note.parent_path().empty()) return {{},IDS_IMAGE_SAVE_NOTE_FIRST};
    if(png.empty() || png.size()>imageFileLimit) return {{},IDS_IMAGE_SAVE_FAILED};
    const auto folder=attachmentFolder(note);
    if(folder.empty()) return {{},IDS_IMAGE_SAVE_FAILED};
    wchar_t date[32]{};
    swprintf_s(date,L"-%04u%02u%02u-%02u%02u%02u",time.wYear,time.wMonth,time.wDay,time.wHour,time.wMinute,time.wSecond);
    const auto stem=safeStem(note.stem().wstring())+date;
    for(int suffix=1;suffix<=10000;++suffix) {
        const auto path=numberedName(folder,stem,L".png",suffix);
        HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(file==INVALID_HANDLE_VALUE) {
            if(existingDestination(path,GetLastError())) continue;
            return {{},IDS_IMAGE_SAVE_FAILED};
        }
        DWORD written=0;
        bool ok=WriteFile(file,png.data(),static_cast<DWORD>(png.size()),&written,nullptr) && written==png.size();
        ok=CloseHandle(file) && ok;
        if(ok) return {path,0};
        // Only the newly created, incomplete file belongs to this operation.
        DeleteFileW(path.c_str());
        return {{},IDS_IMAGE_SAVE_FAILED};
    }
    return {{},IDS_IMAGE_SAVE_FAILED};
}
UINT pngClipboardFormat() { static UINT format=RegisterClipboardFormatW(L"PNG"); return format; }
UINT mimePngClipboardFormat() { static UINT format=RegisterClipboardFormatW(L"image/png"); return format; }
bool clipboardOffersImage() {
    for(auto format:{pngClipboardFormat(),mimePngClipboardFormat(),static_cast<UINT>(CF_BITMAP),
                     static_cast<UINT>(CF_DIB),static_cast<UINT>(CF_DIBV5)})
        if(format && IsClipboardFormatAvailable(format)) return true;
    return false;
}
std::vector<BYTE> clipboardPng(UINT format) {
    auto handle=format?GetClipboardData(format):nullptr;
    const auto size=handle?GlobalSize(handle):0;
    if(!size || size>imageFileLimit) return {};
    auto* data=static_cast<const BYTE*>(GlobalLock(handle));
    if(!data) return {};
    std::vector<BYTE> result(data,data+size);
    GlobalUnlock(handle);
    if(!validPngData(result)) return {};
    return result;
}
}

ImageAttachment savePngAttachment(const fs::path& note,const std::vector<BYTE>& png,const SYSTEMTIME& time) {
    if(note.empty() || note.parent_path().empty()) return {{},IDS_IMAGE_SAVE_NOTE_FIRST};
    return validPngData(png)?writeAttachment(note,png,time):ImageAttachment{{},IDS_IMAGE_SAVE_FAILED};
}
ImageAttachment saveBitmapAttachment(const fs::path& note,HBITMAP bitmap,const SYSTEMTIME& time) {
    if(note.empty() || note.parent_path().empty()) return {{},IDS_IMAGE_SAVE_NOTE_FIRST};
    std::vector<BYTE> png;
    if(!bitmapToPng(bitmap,png)) return {{},IDS_IMAGE_SAVE_FAILED};
    return writeAttachment(note,png,time);
}
ImageAttachment copyImageAttachment(const fs::path& note,const fs::path& source) {
    if(note.empty() || note.parent_path().empty()) return {{},IDS_IMAGE_SAVE_NOTE_FIRST};
    auto stamp=imageFileStamp(source);
    if(!stamp || !readImageInfo(*stamp)) return {{},IDS_IMAGE_ATTACH_FAILED};
    auto folder=attachmentFolder(note);
    if(folder.empty()) return {{},IDS_IMAGE_ATTACH_FAILED};
    const auto stem=safeStem(source.stem().wstring()),extension=source.extension().wstring();
    for(int suffix=1;suffix<=10000;++suffix) {
        auto destination=numberedName(folder,stem,extension,suffix);
        if(CopyFileW(source.c_str(),destination.c_str(),TRUE)) return {destination,0};
        if(!existingDestination(destination,GetLastError())) break;
    }
    return {{},IDS_IMAGE_ATTACH_FAILED};
}
std::string imageEmbedLink(const fs::path& attachment) {
    return utf8(L"![["+attachment.filename().wstring()+L"]]");
}
bool canPasteImageIntoEditor(HWND editor,HWND focus) {
    const auto index=documentIndex(editor);
    return index>=0 && editor==focus && index==active && !readMode &&
        !documents[index].readMode && !sci(editor,SCI_GETREADONLY);
}
bool insertImageEmbed(HWND editor,const fs::path& attachment,LRESULT first,LRESULT last) {
    if(attachment.empty() || documentIndex(editor)<0 || sci(editor,SCI_GETREADONLY)) return false;
    const auto length=sci(editor,SCI_GETLENGTH);
    if(first<0 || last<first || last>length) return false;
    const auto link=imageEmbedLink(attachment);
    sci(editor,SCI_SETSEL,first,last);
    sci(editor,SCI_REPLACESEL,0,reinterpret_cast<LPARAM>(link.c_str()));
    return sci(editor,SCI_GETLENGTH)==length-(last-first)+static_cast<LRESULT>(link.size());
}
bool pasteImageData(HWND editor,HWND focus,const std::vector<BYTE>& png,HBITMAP bitmap,const SYSTEMTIME& time) {
    if(!canPasteImageIntoEditor(editor,focus)) return false;
    const auto index=documentIndex(editor);
    const auto note=fs::path(documents[index].path);
    if(note.empty() || note.parent_path().empty()) {
        showNoteToast(mainWindow,wikiUiText(IDS_IMAGE_SAVE_NOTE_FIRST)); return true;
    }
    auto attachment=!png.empty()?savePngAttachment(note,png,time):saveBitmapAttachment(note,bitmap,time);
    if(!attachment.path.empty()) {
        auto first=sci(editor,SCI_GETSELECTIONSTART),last=sci(editor,SCI_GETSELECTIONEND);
        if(insertImageEmbed(editor,attachment.path,first,last)) {
            refreshTree(); return true;
        }
        attachment.errorMessage=IDS_IMAGE_SAVE_FAILED;
    }
    showNoteToast(mainWindow,wikiUiText(attachment.errorMessage?attachment.errorMessage:IDS_IMAGE_SAVE_FAILED));
    return true;
}
bool pasteClipboardImage(HWND editor) {
    const auto focus=GetFocus();
    if(!canPasteImageIntoEditor(editor,focus) || !clipboardOffersImage()) return false;
    SYSTEMTIME time{}; GetLocalTime(&time);
    if(documents[active].path.empty()) return pasteImageData(editor,focus,{},nullptr,time);
    if(!OpenClipboard(mainWindow)) {
        showNoteToast(mainWindow,wikiUiText(IDS_IMAGE_SAVE_FAILED)); return true;
    }
    struct Close { ~Close(){CloseClipboard();} } close;
    auto png=clipboardPng(pngClipboardFormat());
    if(png.empty()) png=clipboardPng(mimePngClipboardFormat());
    auto bitmap=png.empty()?static_cast<HBITMAP>(GetClipboardData(CF_BITMAP)):nullptr;
    return pasteImageData(editor,focus,png,bitmap,time);
}
bool validImageViewerPath(const std::wstring& path) {
    if(path.empty()) return true;
    fs::path file(path);
    std::error_code ec;
    return file.is_absolute() && _wcsicmp(file.extension().c_str(),L".exe")==0 && fs::is_regular_file(file,ec);
}
void loadImageViewerSetting() {
    imageViewerPath.clear();
    if(sessionPath.empty()) return;
    auto target=sessionPath.parent_path()/L"image-viewer.txt";
    std::ifstream input(target,std::ios::binary);
    if(!input) return;
    std::string value(32768,'\0');
    input.read(value.data(),value.size());
    if(input.gcount()>=static_cast<std::streamsize>(value.size()) || input.bad()) { input.close(); backupCorruptState(target); return; }
    value.resize(static_cast<size_t>(input.gcount()));
    if(value.empty()) return;
    if(!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),static_cast<int>(value.size()),nullptr,0)) {
        input.close(); backupCorruptState(target); return;
    }
    auto path=wideUtf8(value);
    if(!path.empty() && path.find_first_of(L"\r\n")==std::wstring::npos &&
       path.find(L'\0')==std::wstring::npos) imageViewerPath=std::move(path);
    else { input.close(); backupCorruptState(target); }
}
bool saveImageViewerSetting(const std::wstring& path) {
    if(path==imageViewerPath) return true;
    if(!validImageViewerPath(path) || sessionPath.empty()) return false;
    auto target=sessionPath.parent_path()/L"image-viewer.txt",temp=target; temp+=L".tmp";
    std::ofstream out(temp,std::ios::binary|std::ios::trunc);
    if(!out) return false;
    out<<utf8(path); out.flush(); const bool ok=!!out; out.close();
    if(!ok || !MoveFileExW(temp.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return false;
    imageViewerPath=path;
    return true;
}
bool openAttachmentImage(HWND owner,const fs::path& path) {
    if(!imageFileStamp(path)) {
        showNoteToast(owner,wikiUiText(IDS_IMAGE_UNAVAILABLE)); return false;
    }
    const auto configured=validImageViewerPath(imageViewerPath) && !imageViewerPath.empty();
    const auto argument=L"\""+path.wstring()+L"\"";
    auto result=ShellExecuteW(owner,L"open",configured?imageViewerPath.c_str():path.c_str(),
        configured?argument.c_str():nullptr,nullptr,SW_SHOWNORMAL);
    if(reinterpret_cast<INT_PTR>(result)>32) return true;
    showNoteToast(owner,wikiUiText(IDS_IMAGE_OPEN_FAILED)); return false;
}
