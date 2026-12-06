#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "FileDrop.h"
#include "ImageAttachments.h"
#include "NoteLinks.h"
#include "../resources/FileDropStrings.h"
#include <cstring>
#include <wrl/client.h>

namespace {
using std::filesystem::path;
using Microsoft::WRL::ComPtr;
void write(const path& file,const char* content) {
    std::ofstream out(file,std::ios::binary); out<<content;
}
std::string read(const path& file) {
    std::ifstream in(file,std::ios::binary);
    return {std::istreambuf_iterator<char>(in),{}};
}
POINT center(HWND h) {
    RECT rc{}; GetClientRect(h,&rc);
    POINT point{rc.right/2,rc.bottom/2}; ClientToScreen(h,&point); return point;
}
bool simulatedDrop(HWND receiver,HWND main,POINT screen,const std::vector<path>& files) {
    std::wstring names;
    for(const auto& file:files) { names+=file.wstring(); names+=L'\0'; }
    names+=L'\0';
    const size_t bytes=names.size()*sizeof(wchar_t);
    auto memory=GlobalAlloc(GMEM_MOVEABLE,sizeof(DROPFILES)+bytes);
    if(!memory) return false;
    auto* header=static_cast<DROPFILES*>(GlobalLock(memory));
    if(!header) { GlobalFree(memory); return false; }
    ScreenToClient(receiver,&screen);
    *header={sizeof(DROPFILES),screen,FALSE,TRUE};
    std::memcpy(header+1,names.data(),bytes);
    GlobalUnlock(memory);
    SendMessageW(receiver,WM_DROPFILES,reinterpret_cast<WPARAM>(memory),0);
    MSG message{};
    if(!PeekMessageW(&message,main,fileDropMessage,fileDropMessage,PM_REMOVE)) return false;
    DispatchMessageW(&message);
    return true;
}
ComPtr<IDataObject> shellFileData(HWND owner,const std::vector<path>& files) {
    std::vector<PIDLIST_ABSOLUTE> ids;
    std::vector<PCUITEMID_CHILD> children;
    for(const auto& file:files) {
        auto id=ILCreateFromPathW(file.c_str());
        if(!id) break;
        ids.push_back(id);
        children.push_back(ILFindLastID(id));
    }
    ComPtr<IDataObject> data;
    ComPtr<IShellFolder> folder;
    if(!ids.empty() && ids.size()==files.size() &&
       SUCCEEDED(SHBindToParent(ids.front(),IID_PPV_ARGS(&folder),nullptr)))
        folder->GetUIObjectOf(owner,static_cast<UINT>(children.size()),children.data(),IID_IDataObject,
            nullptr,reinterpret_cast<void**>(data.GetAddressOf()));
    for(auto id:ids) CoTaskMemFree(id);
    return data;
}
class ShellIdListOnly final : public IDataObject {
    ComPtr<IDataObject> inner;
    ULONG refs=1;
public:
    explicit ShellIdListOnly(ComPtr<IDataObject> data):inner(std::move(data)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out) override {
        if(!out) return E_POINTER;
        *out=nullptr;
        if(id!=IID_IUnknown && id!=IID_IDataObject) return E_NOINTERFACE;
        *out=static_cast<IDataObject*>(this); AddRef(); return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override { auto left=--refs; if(!left) delete this; return left; }
    HRESULT STDMETHODCALLTYPE GetData(FORMATETC* fmt,STGMEDIUM* data) override {
        return fmt->cfFormat==CF_HDROP?DV_E_FORMATETC:inner->GetData(fmt,data);
    }
    HRESULT STDMETHODCALLTYPE QueryGetData(FORMATETC* fmt) override {
        return fmt->cfFormat==CF_HDROP?DV_E_FORMATETC:inner->QueryGetData(fmt);
    }
    HRESULT STDMETHODCALLTYPE GetDataHere(FORMATETC*,STGMEDIUM*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetCanonicalFormatEtc(FORMATETC*,FORMATETC*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetData(FORMATETC*,STGMEDIUM*,BOOL) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EnumFormatEtc(DWORD kind,IEnumFORMATETC** out) override { return inner->EnumFormatEtc(kind,out); }
    HRESULT STDMETHODCALLTYPE DAdvise(FORMATETC*,DWORD,IAdviseSink*,DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE DUnadvise(DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
    HRESULT STDMETHODCALLTYPE EnumDAdvise(IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }
};
bool oleDrop(HWND receiver,HWND main,POINT point,const std::vector<path>& files,bool idListOnly=false) {
    ComPtr<IDropTarget> target;
    target.Attach(acquireFileDropTarget(receiver));
    auto data=shellFileData(main,files);
    if(!target || !data) return false;
    if(idListOnly) {
        auto wrapper=new ShellIdListOnly(std::move(data));
        data.Attach(wrapper);
    }
    const POINTL where{point.x,point.y};
    DWORD effect=DROPEFFECT_COPY|DROPEFFECT_MOVE;
    if(FAILED(target->DragEnter(data.Get(),MK_LBUTTON,where,&effect)) || effect!=DROPEFFECT_COPY) return false;
    effect=DROPEFFECT_COPY|DROPEFFECT_MOVE;
    if(FAILED(target->DragOver(MK_LBUTTON,where,&effect)) || effect!=DROPEFFECT_COPY) return false;
    if(FAILED(target->Drop(data.Get(),0,where,&effect)) || effect!=DROPEFFECT_COPY) return false;
    MSG message{};
    if(!PeekMessageW(&message,main,fileDropMessage,fileDropMessage,PM_REMOVE)) return false;
    DispatchMessageW(&message);
    return true;
}
}
int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    const auto folder=std::filesystem::temp_directory_path()/(L"NativeNotes-file-drop-"+std::to_wstring(GetCurrentProcessId()));
    if(!std::filesystem::create_directory(folder)) return 2;
    struct Cleanup {
        HWND window{};
        path folder;
        ~Cleanup() { if(window) DestroyWindow(window); std::error_code ec; std::filesystem::remove_all(folder,ec); }
    } cleanup{nullptr,folder};
    const auto destination=folder/L"vault"/L"받는 폴더", source=folder/L"source";
    std::filesystem::create_directories(destination);
    std::filesystem::create_directories(source);
    const auto markdown=source/L"한글 노트.md", plain=source/L"plain.txt", image=source/L"no.png";
    const auto executable=source/L"no.exe";
    write(markdown,"# New document"); write(plain,"plain text"); write(image,"ignored"); write(executable,"ignored");
    write(destination/markdown.filename(),"keep original");
    { std::ofstream binary(source/L"binary.txt",std::ios::binary); binary.write("x\0y",3); }
    rootFolder=(folder/L"vault").wstring();
    sessionPath=folder/L"session.bin";
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.hInstance=instance;
    wc.lpszClassName=L"NativeNotesToolbar"; wc.lpfnWndProc=toolbarProc; RegisterClassW(&wc);
    wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    auto h=CreateWindowExW(0,wc.lpszClassName,L"File drop test",WS_OVERLAPPEDWINDOW,0,0,1020,700,nullptr,nullptr,instance,nullptr);
    if(!h || active<0) return 3;
    cleanup.window=h;
    ShowWindow(h,SW_SHOWNOACTIVATE);
    const auto editor=documents[active].edit;
    const auto before=documents.size();
    if(!oleDrop(editor,h,center(editor),{markdown,plain,image,executable,source/L"binary.txt"})) return 4;
    if(documents.size()!=before+2 || documents[active].path!=plain.wstring() ||
       statusText.find(L"3")==std::wstring::npos || statusText.find(L'%')!=std::wstring::npos) return 5;
    if(!oleDrop(tabs,h,center(tabs),{markdown}) || documents.size()!=before+2 ||
       documents[active].path!=markdown.wstring()) return 6;
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    if(!IsWindowVisible(preview) || !oleDrop(preview,h,center(preview),{plain},true) ||
       documents.size()!=before+2 || documents[active].path!=plain.wstring()) return 10;
    auto item=findTreePath(TreeView_GetRoot(tree),destination.wstring());
    RECT row{};
    if(!item || !TreeView_GetItemRect(tree,item,&row,TRUE)) return 7;
    POINT target{row.left+1,(row.top+row.bottom)/2}; ClientToScreen(tree,&target);
    if(!oleDrop(tree,h,target,{markdown,plain,image}) ||
       read(destination/markdown.filename())!="keep original" ||
       read(destination/L"한글 노트 (2).md")!="# New document" ||
       read(markdown)!="# New document" || read(destination/plain.filename())!="plain text" ||
       std::filesystem::exists(destination/image.filename()) || documents.size()!=before+2) return 8;
    if(!simulatedDrop(tree,h,target,{markdown}) || read(destination/L"한글 노트 (3).md")!="# New document")
        return 9;
    const auto log=read(folder/L"file-drop.log");
    for(const auto tag:{"transport=OLE surface=editor offered=5 paths=5",
                        "transport=OLE surface=tabs","transport=OLE surface=reader",
                        "transport=OLE surface=vault","transport=WM_DROPFILES surface=vault",
                        "result=unsupported-type","result=invalid-text-or-open-failed","result=copied"})
        if(log.find(tag)==std::string::npos) return 11;
    if(log.find(utf8(markdown.filename().wstring()))==std::string::npos) return 12;
    // The actual OLE delegate must copy image files to the note's attachment
    // folder and insert links at the drop point, rather than open new tabs.
    if(!loadFile(markdown.wstring())) return 13;
    if(readMode) SendMessageW(h,WM_COMMAND,ID_READ,0);
    auto edit=documents[active].edit;
    BITMAPINFO bitmapInfo{}; bitmapInfo.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bitmapInfo.bmiHeader.biWidth=32; bitmapInfo.bmiHeader.biHeight=-24;
    bitmapInfo.bmiHeader.biPlanes=1; bitmapInfo.bmiHeader.biBitCount=32;
    void* pixels=nullptr;
    HBITMAP bitmap=CreateDIBSection(nullptr,&bitmapInfo,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(!bitmap || !pixels) {if(bitmap) DeleteObject(bitmap); return 14;}
    std::fill_n(static_cast<uint32_t*>(pixels),32*24,0xff45a981);
    std::vector<BYTE> png;
    const bool encoded=bitmapToPng(bitmap,png); DeleteObject(bitmap);
    if(!encoded) return 15;
    const auto photo=source/L"사진.png",attached=source/L"attachments"/L"사진.png",
        repeated=source/L"attachments"/L"사진 (2).png";
    std::ofstream(photo,std::ios::binary).write(reinterpret_cast<const char*>(png.data()),png.size());
    const auto sourceBytes=read(photo);
    const size_t tabCount=documents.size();
    POINT local{static_cast<LONG>(sci(edit,SCI_POINTXFROMPOSITION,0,5)),
                static_cast<LONG>(sci(edit,SCI_POINTYFROMPOSITION,0,5))+2};
    auto position=sci(edit,SCI_POSITIONFROMPOINT,local.x,local.y);
    POINT screen=local; ClientToScreen(edit,&screen);
    if(position<0 || !oleDrop(edit,h,screen,{photo,photo}) || documents.size()!=tabCount ||
       read(photo)!=sourceBytes || read(attached)!=sourceBytes || read(repeated)!=sourceBytes) return 16;
    std::string expected="# New document";
    expected.insert(static_cast<size_t>(position),imageEmbedLink(attached)+imageEmbedLink(repeated));
    std::string current(static_cast<size_t>(sci(edit,SCI_GETLENGTH))+1,'\0');
    sci(edit,SCI_GETTEXT,current.size(),reinterpret_cast<LPARAM>(current.data()));
    current.pop_back();
    if(current!=expected || read(markdown)!="# New document" ||
       read(folder/L"file-drop.log").find("result=image-attached")==std::string::npos) return 17;
    return 0;
}
