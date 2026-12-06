#include "AppState.h"
#include "FileActions.h"
#include "FileDrop.h"
#include "FileTree.h"
#include "SplitView.h"
#include "NoteLinks.h"
#include "Scintilla.h"
#include "TextUtil.h"
#include "VaultIndexPolicy.h"
#include "VaultSearchInternal.h"
#include "ImageAttachments.h"
#include "../resources/FileDropStrings.h"
#include "../resources/ImageStrings.h"
#include <commctrl.h>
#include <ole2.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <algorithm>
#include <cwchar>
#include <deque>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace {
namespace fs=std::filesystem;
using Microsoft::WRL::ComPtr;
enum class Surface { None, Editor, Reader, Tabs, Vault };
struct Destination {
    Surface surface=Surface::None; fs::path folder; int pane=-1;
    HWND editor{}; LRESULT buffer{},position{};
};
struct Batch { Destination target; std::vector<std::wstring> files; const char* transport; size_t unresolved; };
std::deque<Batch> pending;
bool oleReady=false;
constexpr wchar_t targetProperty[]=L"NativeNotes.FileDropTarget";

const char* surfaceName(Surface surface) {
    switch(surface) {
    case Surface::Editor: return "editor";
    case Surface::Reader: return "reader";
    case Surface::Tabs: return "tabs";
    case Surface::Vault: return "vault";
    default: return "none";
    }
}
void logDrop(const std::string& row) {
    if(sessionPath.empty()) return;
    auto file=sessionPath.parent_path()/L"file-drop.log";
    std::error_code ec;
    if(fs::file_size(file,ec)>=256*1024 && !ec) {
        auto old=file; old+=L".old";
        if(!MoveFileExW(file.c_str(),old.c_str(),MOVEFILE_REPLACE_EXISTING)) return;
    }
    SYSTEMTIME now{}; GetLocalTime(&now);
    char date[28]{};
    std::snprintf(date,sizeof(date),"%04u-%02u-%02u %02u:%02u:%02u",now.wYear,now.wMonth,now.wDay,
                  now.wHour,now.wMinute,now.wSecond);
    std::ofstream out(file,std::ios::binary|std::ios::app);
    if(out) out<<date<<' '<<row<<'\n';
}
void reportDrop(size_t opened,size_t copied,size_t ignored,UINT reason=0,const fs::path& file={}) {
    auto message=[](UINT id,size_t count) {
        wchar_t buffer[180]{};
        swprintf_s(buffer,wikiUiText(id).c_str(),count);
        return std::wstring(buffer);
    };
    statusText.clear();
    auto append=[&](std::wstring part) {
        if(!statusText.empty()) statusText+=L"  ";
        statusText+=std::move(part);
    };
    if(opened) append(message(IDS_DROP_OPENED,opened));
    if(copied) append(message(IDS_DROP_COPIED,copied));
    if(ignored) append(message(IDS_DROP_IGNORED,ignored));
    if(reason) append(wikiUiText(reason));
    if(!file.empty()) append(file.filename().wstring());
    SendMessageW(statusBar,SB_SETTEXTW,0,reinterpret_cast<LPARAM>(statusText.c_str()));
    InvalidateRect(statusBar,nullptr,FALSE);
}

bool contains(HWND control,POINT where) {
    RECT rect{};
    return control && IsWindowVisible(control) && GetWindowRect(control,&rect) && PtInRect(&rect,where);
}
bool inEditableBody(HWND edit,POINT where) {
    int index=documentIndex(edit);
    return index>=0 && !documents[index].readMode &&
        (!splitViewEnabled()?(!readMode && index==active):selectedPaneDocument(documents[index].pane)==index) && contains(edit,where);
}
bool folderItem(const fs::path& folder) {
    const auto attrs=GetFileAttributesW(folder.c_str());
    return !rootFolder.empty() && attrs!=INVALID_FILE_ATTRIBUTES && (attrs&FILE_ATTRIBUTE_DIRECTORY) &&
           !(attrs&FILE_ATTRIBUTE_REPARSE_POINT);
}
Destination targetAt(POINT where) {
    if(contains(tree,where)) {
        TVHITTESTINFO hit{};
        hit.pt=where; ScreenToClient(tree,&hit.pt);
        TreeView_HitTest(tree,&hit);
        if(!hit.hItem || !(hit.flags&TVHT_ONITEM)) return {};
        const auto folder=treeItemPath(hit.hItem);
        return folderItem(folder)?Destination{Surface::Vault,folder}:Destination{};
    }
    for(int pane=0;pane<(splitViewEnabled()?2:1);++pane) {
        if(contains(paneTab(pane),where) || contains(paneListButton(pane),where)) return {Surface::Tabs,{},pane};
        auto index=selectedPaneDocument(pane);
        if(index>=0 && inEditableBody(documents[index].edit,where)) {
            auto editor=documents[index].edit;
            POINT local=where; ScreenToClient(editor,&local);
            auto position=sci(editor,SCI_POSITIONFROMPOINT,local.x,local.y);
            if(position<0) position=sci(editor,SCI_GETCURRENTPOS);
            return {Surface::Editor,{},pane,editor,sci(editor,SCI_GETDOCPOINTER),position};
        }
        if(contains(paneReader(pane),where)) return {Surface::Reader,{},pane};
    }
    return {};
}
std::vector<std::wstring> readPaths(HDROP drop) {
    std::vector<std::wstring> files;
    const UINT count=DragQueryFileW(drop,0xffffffff,nullptr,0);
    for(UINT i=0;i<count;++i) {
        const UINT length=DragQueryFileW(drop,i,nullptr,0);
        if(!length) continue;
        std::wstring path(length+1,L'\0');
        if(DragQueryFileW(drop,i,path.data(),length+1)==length) {
            path.resize(length); files.push_back(std::move(path));
        }
    }
    return files;
}
bool supportedTextFile(const fs::path& file) {
    return classifyFileOpen(file.wstring())==FileOpenKind::Text &&
        (file.extension().empty() || searchableTextExtension(file));
}
bool hasTextPrefix(const fs::path& file) {
    std::ifstream stream(file,std::ios::binary);
    if(!stream) return false;
    char data[4096]{};
    stream.read(data,sizeof(data));
    auto size=stream.gcount();
    const auto first=static_cast<unsigned char>(data[0]),second=static_cast<unsigned char>(data[1]);
    if(size>=2 && ((first==0xff && second==0xfe) || (first==0xfe && second==0xff))) return true;
    return std::find(data,data+size,'\0')==data+size;
}
DWORD copyWithoutReplacing(const fs::path& source,const fs::path& folder,fs::path& saved) {
    for(int suffix=1;suffix<=10000;++suffix) {
        const auto name=suffix==1?source.filename():
            fs::path(source.stem().wstring()+L" ("+std::to_wstring(suffix)+L")"+source.extension().wstring());
        const auto destination=folder/name;
        // FAIL_IF_EXISTS is checked by the filesystem, even if another app creates the file now.
        if(CopyFileW(source.c_str(),destination.c_str(),TRUE)) { saved=destination; return ERROR_SUCCESS; }
        const auto error=GetLastError();
        if(error!=ERROR_FILE_EXISTS && error!=ERROR_ALREADY_EXISTS &&
           GetFileAttributesW(destination.c_str())==INVALID_FILE_ATTRIBUTES) return error;
    }
    return ERROR_ALREADY_EXISTS;
}

FORMATETC fileFormat(CLIPFORMAT type) { return {type,nullptr,DVASPECT_CONTENT,-1,TYMED_HGLOBAL}; }
bool shellFilesAvailable(IDataObject* data) {
    if(!data) return false;
    auto paths=fileFormat(CF_HDROP);
    auto idList=fileFormat(static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"Shell IDList Array")));
    return data->QueryGetData(&paths)==S_OK || (idList.cfFormat && data->QueryGetData(&idList)==S_OK);
}
std::vector<std::wstring> shellPaths(IDataObject* data,HRESULT& result,DWORD& offered) {
    std::vector<std::wstring> files;
    result=E_POINTER; offered=0;
    if(!data) return files;
    auto format=fileFormat(CF_HDROP);
    STGMEDIUM medium{};
    result=data->GetData(&format,&medium);
    if(SUCCEEDED(result)) {
        if(medium.tymed==TYMED_HGLOBAL && medium.hGlobal) {
            auto drop=reinterpret_cast<HDROP>(medium.hGlobal);
            offered=DragQueryFileW(drop,0xffffffff,nullptr,0);
            files=readPaths(drop);
        } else result=DV_E_TYMED;
        ReleaseStgMedium(&medium);
        if(!files.empty()) return files;
    }
    ComPtr<IShellItemArray> items;
    result=SHCreateShellItemArrayFromDataObject(data,IID_PPV_ARGS(&items));
    DWORD count=0;
    if(FAILED(result) || FAILED(result=items->GetCount(&count))) return files;
    offered=count;
    for(DWORD i=0;i<count;++i) {
        ComPtr<IShellItem> item;
        if(FAILED(items->GetItemAt(i,&item))) continue;
        PWSTR path=nullptr;
        if(SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH,&path)) && path && *path) files.emplace_back(path);
        CoTaskMemFree(path);
    }
    return files;
}
bool queuePaths(HWND owner,POINT where,std::vector<std::wstring> files,const char* transport,DWORD offered,HRESULT formatResult) {
    auto target=targetAt(where);
    std::ostringstream log;
    log<<"received transport="<<transport<<" surface="<<surfaceName(target.surface)<<" offered="<<offered
       <<" paths="<<files.size()<<" data=0x"<<std::hex<<static_cast<unsigned long>(formatResult);
    logDrop(log.str());
    if(owner!=mainWindow || target.surface==Surface::None) {
        logDrop("rejected reason=invalid-target");
        reportDrop(0,0,offered,IDS_DROP_REASON_TARGET);
        return false;
    }
    if(files.empty()) {
        logDrop("rejected reason=no-filesystem-paths");
        reportDrop(0,0,offered,IDS_DROP_REASON_FORMAT);
        return false;
    }
    const auto unresolved=offered>files.size()?offered-files.size():0;
    pending.push_back({std::move(target),std::move(files),transport,unresolved});
    if(!PostMessageW(owner,fileDropMessage,0,0)) {
        const auto error=GetLastError();
        pending.pop_back();
        logDrop("rejected reason=post-message error="+std::to_string(error));
        reportDrop(0,0,offered,IDS_DROP_REASON_QUEUE);
        return false;
    }
    return true;
}

class FileDropTarget final : public IDropTarget {
    HWND edit;
    ULONG refs=1;
    bool files=false,text=false,canCopy=false;
    ComPtr<IDropTarget> nativeText;
    void reset() { files=false; text=false; canCopy=false; nativeText.Reset(); }
    void effectAt(POINTL where,DWORD* effect) const {
        const POINT point{where.x,where.y};
        *effect=canCopy && ((files && targetAt(point).surface!=Surface::None) ||
            (text && edit && inEditableBody(edit,point)))?DROPEFFECT_COPY:DROPEFFECT_NONE;
    }
public:
    explicit FileDropTarget(HWND editor):edit(editor) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** value) override {
        if(!value) return E_POINTER;
        *value=nullptr;
        if(id!=IID_IUnknown && id!=IID_IDropTarget) return E_NOINTERFACE;
        *value=static_cast<IDropTarget*>(this); AddRef(); return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { const auto left=--refs; if(!left) delete this; return left; }
    HRESULT STDMETHODCALLTYPE DragEnter(IDataObject* data,DWORD keys,POINTL where,DWORD* effect) override {
        reset();
        auto textFormat=fileFormat(CF_UNICODETEXT);
        canCopy=(*effect&DROPEFFECT_COPY)!=0;
        files=shellFilesAvailable(data);
        text=!files && edit && data && data->QueryGetData(&textFormat)==S_OK;
        // Scintilla supplies its native target on its own local drag data: keep move/copy semantics.
        if(text && GetFocus()==edit && SUCCEEDED(data->QueryInterface(IID_IDropTarget,
            reinterpret_cast<void**>(nativeText.GetAddressOf()))))
            return nativeText->DragEnter(data,keys,where,effect);
        effectAt(where,effect); return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragOver(DWORD keys,POINTL where,DWORD* effect) override {
        if(nativeText) return nativeText->DragOver(keys,where,effect);
        effectAt(where,effect); return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DragLeave() override {
        const auto result=nativeText?nativeText->DragLeave():S_OK; reset(); return result;
    }
    HRESULT STDMETHODCALLTYPE Drop(IDataObject* data,DWORD keys,POINTL where,DWORD* effect) override {
        if(nativeText) { const auto result=nativeText->Drop(data,keys,where,effect); reset(); return result; }
        const bool copyAllowed=canCopy || (*effect&DROPEFFECT_COPY)!=0;
        *effect=DROPEFFECT_NONE;
        if(files || shellFilesAvailable(data) || !text) {
            if(copyAllowed) {
                DWORD offered=0;
                HRESULT formatResult=E_FAIL;
                auto paths=shellPaths(data,formatResult,offered);
                if(queuePaths(mainWindow,{where.x,where.y},std::move(paths),"OLE",offered,formatResult))
                    *effect=DROPEFFECT_COPY;
            } else {
                logDrop("rejected transport=OLE reason=copy-not-allowed");
                reportDrop(0,0,0,IDS_DROP_REASON_QUEUE);
            }
        } else if(copyAllowed && edit && inEditableBody(edit,{where.x,where.y})) {
            activatePaneForWindow(edit);
            auto kind=fileFormat(CF_UNICODETEXT);
            STGMEDIUM medium{};
            if(data && SUCCEEDED(data->GetData(&kind,&medium))) {
                if(medium.tymed==TYMED_HGLOBAL && medium.hGlobal) {
                    POINT point{where.x,where.y}; ScreenToClient(edit,&point);
                    auto pos=sci(edit,SCI_POSITIONFROMPOINT,point.x,point.y);
                    auto* raw=static_cast<const wchar_t*>(GlobalLock(medium.hGlobal));
                    if(raw && pos>=0 && !sci(edit,SCI_GETREADONLY)) {
                        auto count=GlobalSize(medium.hGlobal)/sizeof(wchar_t);
                        auto bytes=utf8(std::wstring(raw,std::find(raw,raw+count,L'\0')));
                        sci(edit,SCI_SETSEL,pos,pos);
                        sci(edit,SCI_REPLACESEL,0,reinterpret_cast<LPARAM>(bytes.c_str()));
                        *effect=DROPEFFECT_COPY;
                    }
                    if(raw) GlobalUnlock(medium.hGlobal);
                }
                ReleaseStgMedium(&medium);
            }
        }
        reset(); return S_OK;
    }
};

bool registerTarget(HWND window,HWND edit) {
    auto* target=new FileDropTarget(edit);
    auto result=RegisterDragDrop(window,target);
    if(result==DRAGDROP_E_ALREADYREGISTERED) {
        // Scintilla and RichEdit can own native targets; route file drops before those controls consume them.
        RevokeDragDrop(window);
        result=RegisterDragDrop(window,target);
    }
    if(SUCCEEDED(result)) {
        if(SetPropW(window,targetProperty,static_cast<IDropTarget*>(target))) return true;
        const auto error=GetLastError();
        RevokeDragDrop(window);
        result=HRESULT_FROM_WIN32(error);
    }
    target->Release();
    logDrop("registration-failed code="+std::to_string(result));
    return false;
}
void unregisterTarget(HWND window) {
    if(auto* target=static_cast<IDropTarget*>(RemovePropW(window,targetProperty))) {
        RevokeDragDrop(window);
        target->Release();
    }
}
LRESULT CALLBACK dropSubclass(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR) {
    if(msg==WM_DROPFILES) { receiveLegacyFileDrop(h,reinterpret_cast<HDROP>(w)); return 0; }
    if(msg==WM_DESTROY) unregisterTarget(h);
    return DefSubclassProc(h,msg,w,l);
}
void installChild(HWND h,HWND edit=nullptr) {
    if(!h) return;
    if(oleReady) registerTarget(h,edit);
    DragAcceptFiles(h,TRUE);
    SetWindowSubclass(h,dropSubclass,7,0);
}
}

bool installFileDrops(HWND owner) {
    const auto result=OleInitialize(nullptr);
    oleReady=SUCCEEDED(result);
    if(!oleReady) logDrop("ole-init-failed code="+std::to_string(result));
    DragAcceptFiles(owner,TRUE);
    const bool registered=oleReady && registerTarget(owner,nullptr);
    for(auto h:{preview,tabs,tabListButton,tree}) installChild(h);
    return registered;
}
void removeFileDrops(HWND owner) {
    pending.clear();
    if(oleReady) {
        for(int pane=0;pane<(splitViewEnabled()?2:1);++pane)
            for(auto h:{paneReader(pane),paneTab(pane),paneListButton(pane)}) unregisterTarget(h);
        unregisterTarget(tree);
        for(const auto& doc:documents) unregisterTarget(doc.edit);
        unregisterTarget(owner); OleUninitialize(); oleReady=false;
    }
}
void installEditorFileDrop(HWND edit) {
    installChild(edit,edit);
}
void installFileDropSurface(HWND window) { installChild(window); }
IDropTarget* acquireFileDropTarget(HWND window) {
    auto* target=static_cast<IDropTarget*>(GetPropW(window,targetProperty));
    if(target) target->AddRef();
    return target;
}
void receiveLegacyFileDrop(HWND source,HDROP drop) {
    POINT point{};
    const DWORD count=DragQueryFileW(drop,0xffffffff,nullptr,0);
    auto files=readPaths(drop);
    const bool client=DragQueryPoint(drop,&point)!=FALSE;
    DragFinish(drop);
    if(client) ClientToScreen(source,&point);
    queuePaths(mainWindow,point,std::move(files),"WM_DROPFILES",count,S_OK);
}
void dispatchFileDrops(HWND owner) {
    if(owner!=mainWindow || pending.empty()) return;
    auto batch=std::move(pending.front()); pending.pop_front();
    size_t opened=0,copied=0,ignored=batch.unresolved;
    UINT reason=batch.unresolved?IDS_DROP_REASON_FORMAT:0;
    fs::path lastFile;
    const auto& folder=batch.target.folder;
    if(folder.empty() && batch.target.pane>=0) activatePane(batch.target.pane,false);
    const auto destination=folder.empty()?std::wstring{}:vaultCheckedPath(folder);
    const bool canCopy=!destination.empty() && folderItem(folder) &&
        vaultPathUnder(destination,vaultCheckedPath(rootFolder));
    auto insertion=batch.target.position;
    for(const auto& filename:batch.files) {
        fs::path source(filename);
        const char* outcome="unsupported-type";
        UINT failure=IDS_DROP_REASON_TYPE;
        DWORD error=0;
        fs::path resolved;
        std::error_code ec;
        if(batch.target.surface==Surface::Editor && supportedImageFile(source)) {
            const auto editor=batch.target.editor;
            const auto index=documentIndex(editor);
            if(index<0 || documents[index].readMode || sci(editor,SCI_GETREADONLY) ||
               sci(editor,SCI_GETDOCPOINTER)!=batch.target.buffer ||
               insertion<0 || insertion>sci(editor,SCI_GETLENGTH)) {
                failure=IDS_DROP_REASON_TARGET; outcome="image-target-unavailable";
            } else {
                auto attachment=copyImageAttachment(documents[index].path,source);
                resolved=attachment.path;
                if(!resolved.empty() && insertImageEmbed(editor,resolved,insertion,insertion)) {
                    insertion+=static_cast<LRESULT>(imageEmbedLink(resolved).size());
                    ++copied; failure=0; outcome="image-attached";
                } else {
                    failure=attachment.errorMessage?attachment.errorMessage:IDS_IMAGE_ATTACH_FAILED;
                    outcome="image-attach-failed";
                }
            }
        } else if(supportedTextFile(source)) {
            if(!fs::is_regular_file(source,ec)) {
                failure=IDS_DROP_REASON_READ; outcome="not-a-readable-file"; error=ec.value();
            } else if(folder.empty()) {
                resolved=vaultCheckedPath(source);
                if(loadFile(resolved.wstring(),true)) { ++opened; failure=0; outcome="opened-or-selected"; }
                else { failure=IDS_DROP_REASON_READ; outcome="invalid-text-or-open-failed"; }
            } else if(!canCopy) {
                failure=IDS_DROP_REASON_TARGET; outcome="vault-folder-unavailable";
            } else if(!hasTextPrefix(source)) {
                failure=IDS_DROP_REASON_READ; outcome="non-text-or-unreadable";
            } else {
                error=copyWithoutReplacing(source,destination,resolved);
                if(!error) { ++copied; failure=0; outcome="copied"; }
                else { failure=IDS_DROP_REASON_COPY; outcome="copy-failed"; }
            }
        }
        if(failure) {
            if(!reason) { reason=failure; lastFile=source; }
            ++ignored;
        } else if(!reason) lastFile=resolved;
        std::ostringstream log;
        log<<"path="<<std::quoted(utf8(filename))<<" result="<<outcome<<" error="<<error;
        if(!resolved.empty()) log<<" resolved="<<std::quoted(utf8(resolved.wstring()));
        logDrop(log.str());
    }
    if(copied) refreshTree();
    logDrop("finished transport="+std::string(batch.transport)+" opened="+std::to_string(opened)+
        " copied="+std::to_string(copied)+" skipped="+std::to_string(ignored));
    reportDrop(opened,copied,ignored,reason,lastFile);
}
