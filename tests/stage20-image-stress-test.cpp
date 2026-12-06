#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "PreviewImages.h"
#include "PreviewImageCache.h"
#include "ImageCodec.h"
#include "VaultIndex.h"
#include <chrono>
#include <psapi.h>
#include <cstdio>
#include <thread>

namespace {
namespace fs=std::filesystem;
using Clock=std::chrono::steady_clock;
struct Fixture {
    fs::path base;
    HWND window{};
    ~Fixture() {
        if(window && IsWindow(window)) DestroyWindow(window);
        stopPreviewImages(); stopVaultIndex();
        std::error_code ec; fs::remove_all(base,ec);
    }
};
double elapsed(Clock::time_point start) {
    return std::chrono::duration<double,std::milli>(Clock::now()-start).count();
}
double workingSet() {
    PROCESS_MEMORY_COUNTERS memory{};
    return GetProcessMemoryInfo(GetCurrentProcess(),&memory,sizeof(memory))?memory.WorkingSetSize/1048576.0:0;
}
bool png(std::vector<BYTE>& bytes) {
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=320; info.bmiHeader.biHeight=-240;
    info.bmiHeader.biPlanes=1; info.bmiHeader.biBitCount=32;
    void* pixels=nullptr;
    auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(!bitmap || !pixels) { if(bitmap) DeleteObject(bitmap); return false; }
    std::fill_n(static_cast<uint32_t*>(pixels),320*240,0xff004080u);
    const bool ok=bitmapToPng(bitmap,bytes);
    DeleteObject(bitmap);
    return ok;
}
bool waitForBatch(const std::vector<PreviewImageRequest>& batch) {
    auto until=Clock::now()+std::chrono::seconds(10);
    do {
        bool ready=true;
        for(const auto& request:batch) {
            bool unavailable=false;
            auto decoded=cachedPreviewBitmap(request,unavailable);
            if(unavailable) return false;
            if(!decoded) ready=false;
        }
        if(ready) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } while(Clock::now()<until);
    return false;
}
}
int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    const auto base=fs::temp_directory_path()/(L"NativeNotes-stage20-images-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!fs::create_directory(base)) return 2;
    Fixture fixture{base};
    const auto notes=base/L"notes",images=notes/L"attachments",data=base/L"data";
    fs::create_directories(images); fs::create_directory(data);
    rootFolder=notes.wstring(); sessionPath=data/L"session.bin";
    constexpr size_t count=300,batchSize=20;
    std::vector<BYTE> image;
    if(!png(image)) return 3;
    std::string text="# Images\n\n";
    for(size_t i=0;i<count;++i) {
        auto name="img"+std::to_string(i)+".png";
        std::ofstream out(images/name,std::ios::binary);
        if(!out.write(reinterpret_cast<const char*>(image.data()),image.size())) return 4;
        text+="![[ "+name+" ]]\n\n";
    }
    const auto note=notes/L"Images.md";
    { std::ofstream out(note,std::ios::binary); if(!(out<<text)) return 5; }
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    auto owner=CreateWindowExW(0,wc.lpszClassName,L"Image stress fixture",WS_OVERLAPPEDWINDOW,0,0,1040,760,nullptr,nullptr,instance,nullptr);
    fixture.window=owner;
    // A private hidden window imports the actual reader document. No
    // screenshot, foreground activation, keyboard or mouse input.
    if(!owner || !loadFile(note.wstring())) return 6;
    const auto before=workingSet();
    auto start=Clock::now();
    if(!readMode) SendMessageW(owner,WM_COMMAND,ID_READ,0);
    const auto importTime=elapsed(start),importMemory=workingSet();
    if(!readMode || readerImages(preview).size()!=count || !previewWarning().empty()) {
        std::printf("imported=%zu warning=%s\n",readerImages(preview).size(),utf8(previewWarning()).c_str()); return 7;
    }
    auto initial=previewImageCacheStats();
    if(initial.decodeAttempts>=count || initial.bytes>previewImageCacheBudget) return 8;
    std::vector<PreviewImageRequest> requests;
    for(const auto& item:readerImages(preview)) requests.push_back(scaledPreviewRequest(item.info,320,240));
    start=Clock::now();
    double largestBatch=0;
    for(size_t begin=0;begin<count;begin+=batchSize) {
        std::vector<PreviewImageRequest> batch(requests.begin()+begin,requests.begin()+begin+batchSize);
        auto batchStart=Clock::now();
        // Simulate successive viewport requests at the production cache API;
        // actual reader/import above already verified all 300 placeholders.
        requestVisiblePreviewImages(preview,batch);
        if(!waitForBatch(batch)) return 9;
        largestBatch=(std::max)(largestBatch,elapsed(batchStart));
        auto stats=previewImageCacheStats();
        if(stats.bytes>previewImageCacheBudget || stats.entries>256) return 10;
    }
    const auto stats=previewImageCacheStats();
    if(stats.decodeAttempts<count || stats.entries>=count || stats.bytes==0) return 11;
    std::printf("Image fixture %zu x 320x240 PNG: reader import %.1f ms, initial decodes %zu; viewport batches %.1f ms total, slowest %.1f ms, cache %zu entries %.2f MiB, %zu decode attempts\n",
        count,importTime,initial.decodeAttempts,elapsed(start),largestBatch,stats.entries,stats.bytes/1048576.0,stats.decodeAttempts);
    std::printf("Image working set MiB baseline %.2f reader %.2f after decode %.2f\n",before,importMemory,workingSet());
    clearVisiblePreviewImages(preview);
    stopPreviewImageCache();
    if(previewImageCacheStats().entries || previewImageCacheStats().bytes) return 12;
    return 0;
}
