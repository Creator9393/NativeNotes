#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "ImageAttachments.h"
#include "PreviewImages.h"
#include "PreviewImageCache.h"
#include "NoteLinks.h"
#include "ThemePalette.h"
#include "ViewActions.h"
#include "SplitView.h"
#include "../resources/ImageStrings.h"
#include <cstdio>

namespace {
namespace fs=std::filesystem;
constexpr COLORREF orange=RGB(237,80,20),blue=RGB(23,130,211),green=RGB(40,176,83);
struct BitmapFixture {
    HBITMAP bitmap{};
    BitmapFixture(int width,int height,COLORREF color) {
        BITMAPINFO info{}; info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=width; info.bmiHeader.biHeight=-height;
        info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
        void* bits=nullptr;
        bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(bits) {
            auto pixel=0xff000000u|(static_cast<uint32_t>(GetRValue(color))<<16)|
                (static_cast<uint32_t>(GetGValue(color))<<8)|GetBValue(color);
            std::fill_n(static_cast<uint32_t*>(bits),static_cast<size_t>(width)*height,pixel);
        }
    }
    ~BitmapFixture(){if(bitmap) DeleteObject(bitmap);}
};
std::vector<BYTE> readBytes(const fs::path& path) {
    std::ifstream file(path,std::ios::binary);
    return std::vector<BYTE>(std::istreambuf_iterator<char>(file),{});
}
bool writeBytes(const fs::path& path,const std::vector<BYTE>& bytes) {
    std::ofstream file(path,std::ios::binary);
    return !!file.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());
}
std::string editorText(HWND editor) {
    auto length=sci(editor,SCI_GETLENGTH);
    std::string text(static_cast<size_t>(length)+1,'\0');
    sci(editor,SCI_GETTEXT,text.size(),reinterpret_cast<LPARAM>(text.data())); text.resize(length); return text;
}
struct Frame {
    HDC dc{}; HBITMAP bitmap{}; HGDIOBJ old{};
    explicit Frame(HWND view) {
        RECT area{}; GetClientRect(view,&area);
        dc=CreateCompatibleDC(nullptr);
        if(dc && area.right>0 && area.bottom>0) bitmap=CreateBitmap(area.right,area.bottom,1,32,nullptr);
        if(bitmap) old=SelectObject(dc,bitmap);
    }
    ~Frame(){if(bitmap) {SelectObject(dc,old);DeleteObject(bitmap);} if(dc) DeleteDC(dc);}
    void paint(HWND view) {
        if(bitmap) SendMessageW(view,WM_PRINTCLIENT,reinterpret_cast<WPARAM>(dc),PRF_CLIENT|PRF_ERASEBKGND);
    }
};
void pump() {
    MSG message{};
    while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE))
        if(message.message!=WM_QUIT) DispatchMessageW(&message);
}
bool scrollImage(HWND view,size_t index) {
    if(index>=readerImages(view).size()) return false;
    POINT origin{}; SendMessageW(view,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&origin));
    const auto rect=previewImageRect(view,readerImages(view)[index]);
    POINT target{0,(std::max)(0L,rect.top-32)};
    SendMessageW(view,EM_SETSCROLLPOS,0,reinterpret_cast<LPARAM>(&target));
    return true;
}
bool imagePixels(HWND view,size_t index,COLORREF wanted,bool inspectBorder=true) {
    if(!scrollImage(view,index)) return false;
    Frame frame(view);
    if(!frame.bitmap) return false;
    auto until=GetTickCount64()+5000;
    do {
        pump(); frame.paint(view);
        const auto& images=readerImages(view);
        if(index>=images.size()) return false;
        auto rect=previewImageRect(view,images[index]);
        RECT area{}; GetClientRect(view,&area);
        RECT clipped{}; if(!IntersectRect(&clipped,&area,&rect)) return false;
        const int x=(clipped.left+clipped.right)/2,y=(clipped.top+clipped.bottom)/2;
        if(GetPixel(frame.dc,x,y)==wanted) {
            if(inspectBorder && rect.left>=0 && rect.left<area.right && rect.top>=0 &&
                GetPixel(frame.dc,rect.left,rect.top)!=activePaletteTone(Tone::Muted)) return false;
            return previewImageAt(view,{x,y})==images[index].info.file.path;
        }
        Sleep(20);
    } while(GetTickCount64()<until);
    auto rect=previewImageRect(view,readerImages(view)[index]);
    std::printf("image pixel failed index=%zu rectangle=%ld,%ld-%ld,%ld decoded=%zu\n",index,
        rect.left,rect.top,rect.right,rect.bottom,previewImageCacheStats().decodeAttempts);
    return false;
}
}
int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    const auto base=fs::temp_directory_path()/(L"NativeNotes-image-preview-"+std::to_wstring(GetCurrentProcessId()));
    if(!fs::create_directory(base)) return 2;
    struct Cleanup { fs::path path; HWND h{}; ~Cleanup(){if(h && IsWindow(h)) DestroyWindow(h); std::error_code ec; fs::remove_all(path,ec);} } cleanup{base};
    const auto notes=base/L"notes",data=base/L"data";
    fs::create_directory(notes); fs::create_directory(data);
    rootFolder=notes.wstring(); sessionPath=data/L"session.bin";
    const auto note=notes/L"이미지 노트.md",attachments=notes/L"attachments";
    std::ofstream(note,std::ios::binary)<<"before after\n";
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    auto h=CreateWindowExW(0,wc.lpszClassName,L"Image preview test",WS_OVERLAPPEDWINDOW,0,0,1050,760,nullptr,nullptr,instance,nullptr);
    cleanup.h=h;
    if(!h) return 3;
    pump();
    if(!loadFile(note.wstring())) return 3;
    auto editor=documents[active].edit;
    BitmapFixture wide(1200,600,orange),second(150,100,blue),third(130,75,green);
    if(!wide.bitmap || !second.bitmap || !third.bitmap) return 4;
    SYSTEMTIME timestamp{}; timestamp.wYear=2026; timestamp.wMonth=12; timestamp.wDay=4;
    timestamp.wHour=12; timestamp.wMinute=34; timestamp.wSecond=56;
    const auto first=attachments/L"이미지 노트-20261204-123456.png";
    const auto duplicate=attachments/L"이미지 노트-20261204-123456 (2).png";
    const auto thirdName=attachments/L"이미지 노트-20261204-123456 (3).png";
    sci(editor,SCI_SETSEL,7,7);
    // Same production save/insert path as clipboard image paste; no global
    // clipboard contents are replaced by the regression test.
    if(pasteImageData(editor,findBox,{},wide.bitmap,timestamp) || fs::exists(attachments) ||
       editorText(editor)!="before after\n") return 5;
    if(!pasteImageData(editor,editor,{},wide.bitmap,timestamp) || !fs::is_regular_file(first) ||
       editorText(editor)!="before "+imageEmbedLink(first)+"after\n") return 6;
    auto original=readBytes(first);
    if(!validPngData(original) || !pasteImageData(editor,editor,{},second.bitmap,timestamp) ||
       !fs::is_regular_file(duplicate) || readBytes(first)!=original) return 7;
    if(!pasteImageData(editor,editor,original,nullptr,timestamp) || !fs::is_regular_file(thirdName) ||
       readBytes(thirdName)!=original || editorText(editor).find(imageEmbedLink(thirdName))==std::string::npos) return 8;
    auto stamp=imageFileStamp(first);
    auto dimensions=stamp?readImageInfo(*stamp):std::optional<ImageInfo>{};
    if(!dimensions || dimensions->width!=1200 || dimensions->height!=600) return 9;
    wchar_t executable[32768]{}; GetModuleFileNameW(nullptr,executable,32768);
    if(!imageViewerPath.empty() || !saveImageViewerSetting(executable)) return 10;
    imageViewerPath.clear(); loadImageViewerSetting();
    if(imageViewerPath!=executable || !saveImageViewerSetting(L"")) return 11;
    loadImageViewerSetting(); if(!imageViewerPath.empty()) return 12;
    std::vector<BYTE> b,g;
    if(!bitmapToPng(second.bitmap,b) || !bitmapToPng(third.bitmap,g) ||
       !writeBytes(attachments/L"second image.png",b) || !writeBytes(attachments/L"three.png",g) ||
       !writeBytes(attachments/L"quote.png",g) || !writeBytes(attachments/L"table.png",b)) return 13;

    std::wstring body=L"# Images\n![[이미지 노트-20261204-123456.png]]\n"
        L"Inline ![small](attachments/second%20image.png) ![green](<attachments/three.png>) end\n"
        L"`![[three.png]]`\n~~~md\n![[three.png]]\n~~~\n"
        L"![[missing.png]]\n> ![[quote.png]]\n\n"
        L"| image | text |\n| --- | --- |\n| ![[table.png]] | row |\n\n";
    constexpr int distant=60;
    for(int i=0;i<distant;++i) {
        auto name=L"far-"+std::to_wstring(i)+L".png";
        if(!writeBytes(attachments/name,g)) return 14;
        body+=L"Paragraph "+std::to_wstring(i)+L"\n![["+name+L"]]\n\n";
    }
    auto bytes=utf8(body);
    sci(editor,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(bytes.c_str()));
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    pump();
    if(!readMode || readerImages(preview).size()!=5+distant) {
        std::printf("pictures=%zu expected=%d warning=%s\n",readerImages(preview).size(),5+distant,utf8(previewWarning()).c_str());
        return 15;
    }
    if(!previewActions.empty() || previewTables.empty() ||
       readerImages(preview)[0].info.file.path!=first ||
       readerImages(preview)[1].info.file.path!=attachments/L"second image.png" ||
       readerImages(preview)[2].info.file.path!=attachments/L"three.png") return 16;
    auto raw=nativePreviewRawText(preview);
    if(std::count(raw.begin(),raw.end(),L'\ufffc')!=5+distant ||
       raw.find(L"![[three.png]]")==std::wstring::npos || raw.find(L"![[missing.png]]")==std::wstring::npos) return 17;
    auto large=previewImageRect(preview,readerImages(preview)[0]);
    RECT client{}; GetClientRect(preview,&client);
    if(large.right>client.right || large.right-large.left>=1200 ||
       abs((large.right-large.left)-2*(large.bottom-large.top))>3) return 18;
    if(!imagePixels(preview,0,orange)) return 19;
    auto initial=previewImageCacheStats();
    if(initial.decodeAttempts>=static_cast<size_t>(5+distant) || initial.bytes>previewImageCacheBudget) return 20;
    auto initialRect=previewImageRect(preview,readerImages(preview)[0]);
    auto initialRequest=scaledPreviewRequest(readerImages(preview)[0].info,initialRect.right-initialRect.left,initialRect.bottom-initialRect.top);
    bool firstUnavailable=false;
    auto initialBitmap=cachedPreviewBitmap(initialRequest,firstUnavailable);
    if(!initialBitmap || firstUnavailable) return 20;
    const auto& last=readerImages(preview).back();
    auto lastRect=previewImageRect(preview,last);
    auto request=scaledPreviewRequest(last.info,lastRect.right-lastRect.left,lastRect.bottom-lastRect.top);
    bool unavailable=false;
    if(cachedPreviewBitmap(request,unavailable) || unavailable) return 21;
    if(!imagePixels(preview,1,blue) || !imagePixels(preview,2,green) ||
       !imagePixels(preview,3,green) || !imagePixels(preview,4,blue)) return 22;
    if(!imagePixels(preview,4+distant,green)) return 23;
    if(!cachedPreviewBitmap(request,unavailable) || unavailable) return 24;
    auto after=previewImageCacheStats();
    if(after.decodeAttempts<=initial.decodeAttempts || after.decodeAttempts>=static_cast<size_t>(5+distant) ||
       after.bytes>previewImageCacheBudget) return 25;
    if(!imagePixels(preview,0,orange) || cachedPreviewBitmap(initialRequest,firstUnavailable)!=initialBitmap || firstUnavailable) return 26;
    for(int preset=0;preset<themePresetCount;++preset) for(bool night:{false,true}) {
        applyThemeSelection(h,static_cast<ThemePreset>(preset),night);
        if(readerImages(preview).size()!=5+distant || !imagePixels(preview,0,orange)) {
            std::printf("image theme failed preset=%d night=%d\n",preset,night); return 27;
        }
    }
    SetWindowPos(h,nullptr,0,0,740,760,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
    if(!imagePixels(preview,0,orange)) return 28;
    auto resized=previewImageRect(preview,readerImages(preview)[0]); GetClientRect(preview,&client);
    if(resized.right>client.right || resized.right-resized.left>=large.right-large.left) {
        std::printf("resize failed previous=%ld current=%ld client=%ld\n",large.right-large.left,resized.right-resized.left,client.right);
        return 29;
    }
    editorFontSize=20; zoomPreviewKeepingPosition();
    if(!imagePixels(preview,0,orange)) return 30;
    auto zoomed=previewImageRect(preview,readerImages(preview)[0]); GetClientRect(preview,&client);
    if(zoomed.right>client.right) return 31;
    std::printf("Bitmap/PNG paste, duplicate names, input focus, local images, native image rows, 12 themes, lazy loading (%zu decodes for %d images), and resize passed\n",
        after.decodeAttempts,5+distant);
    return 0;
}
