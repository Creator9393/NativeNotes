#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "VaultIndex.h"
#include "FileTree.h"
#include <psapi.h>
#include <cstdio>

namespace {
struct Usage {
    SIZE_T privateBytes{},workingSet{};
    DWORD gdi{},user{};
};
void pump() {
    MSG msg{};
    while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE))
        if(msg.message!=WM_QUIT) DispatchMessageW(&msg);
    GdiFlush();
}
Usage usage() {
    pump();
    PROCESS_MEMORY_COUNTERS_EX memory{};
    const auto process=GetCurrentProcess();
    GetProcessMemoryInfo(process,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),sizeof(memory));
    return {memory.PrivateUsage,memory.WorkingSetSize,GetGuiResources(process,GR_GDIOBJECTS),
            GetGuiResources(process,GR_USEROBJECTS)};
}
bool stable(const char* label,const Usage& before,const Usage& after) {
    const double privateDelta=(static_cast<double>(after.privateBytes)-before.privateBytes)/(1024*1024);
    const double workingDelta=(static_cast<double>(after.workingSet)-before.workingSet)/(1024*1024);
    std::printf("%s: private %.3f MiB, working set %.3f MiB, GDI %lu -> %lu, USER %lu -> %lu\n",
                label,privateDelta,workingDelta,before.gdi,after.gdi,before.user,after.user);
    return before.privateBytes && after.privateBytes && before.gdi && after.gdi &&
           privateDelta<=16 && after.gdi<=before.gdi+4 && after.user<=before.user+4;
}
}
int main() {
    struct GdiPlusLifetime {
        ULONG_PTR token{};
        ~GdiPlusLifetime() { if(token) Gdiplus::GdiplusShutdown(token); }
    } graphics;
    Gdiplus::GdiplusStartupInput input;
    if(Gdiplus::GdiplusStartup(&graphics.token,&input,nullptr)!=Gdiplus::Ok) return 14;
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    auto lexilla=LoadLibraryW(L"lexilla.dll");
    if(!lexilla) return 1;
    createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexilla,"CreateLexer"));
    if(!createLexer) return 1;
    INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_WIN95_CLASSES}; InitCommonControlsEx(&cc);
    const auto base=std::filesystem::temp_directory_path()/(L"NativeNotes-resource-"+std::to_wstring(GetCurrentProcessId()));
    if(!std::filesystem::create_directory(base)) return 2;
    struct Cleanup {
        std::filesystem::path dir; HWND window{};
        ~Cleanup() {
            if(IsWindow(window)) DestroyWindow(window);
            std::error_code err; std::filesystem::remove_all(dir,err);
        }
    } cleanup{base};
    sessionPath=base/L"session.bin";
    const auto drive=base.root_path().wstring();
    // A migrated session may already point at the whole drive. Don't rewrite that choice.
    const auto folderConfig=base/L"folder.bin";
    const std::string savedRoot(reinterpret_cast<const char*>(drive.data()),drive.size()*sizeof(wchar_t));
    {
        std::ofstream out(folderConfig,std::ios::binary);
        const auto count=static_cast<uint32_t>(drive.size());
        out.write(reinterpret_cast<const char*>(&count),sizeof(count));
        out.write(savedRoot.data(),savedRoot.size());
    }
    loadRootFolder();
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW toolbarClass{}; toolbarClass.hInstance=instance; toolbarClass.lpszClassName=L"NativeNotesToolbar";
    toolbarClass.lpfnWndProc=toolbarProc; RegisterClassW(&toolbarClass);
    WNDCLASSW mainClass{}; mainClass.hInstance=instance; mainClass.lpszClassName=L"NativeNotesWindow";
    mainClass.lpfnWndProc=windowProc; RegisterClassW(&mainClass);
    HWND h=CreateWindowExW(0,mainClass.lpszClassName,L"Resource regression",WS_OVERLAPPEDWINDOW,0,0,1000,700,
                           nullptr,nullptr,instance,nullptr);
    cleanup.window=h;
    if(!h) return 3;
    pump();
    for(int i=0;i<200 && statusText!=vaultIndexNotice();++i) { Sleep(10); pump(); }
    for(int i=0;i<200 && vaultIndexState()!=VaultIndexState::UnsafeRoot;++i) { Sleep(10); pump(); }
    pump();
    if(rootFolder!=drive || vaultIndexState()!=VaultIndexState::UnsafeRoot ||
       statusText!=vaultIndexNotice() || statusText.empty() || TreeView_GetRoot(tree)) return 11;
    {
        std::ifstream in(folderConfig,std::ios::binary);
        const std::string rootBytes((std::istreambuf_iterator<char>(in)),{});
        if(rootBytes.size()!=sizeof(uint32_t)+savedRoot.size() || rootBytes.substr(sizeof(uint32_t))!=savedRoot ||
           std::filesystem::exists(base/L"recent-vaults.bin")) return 12;
    }
    if(!openVaultFolder(base.wstring())) return 13;
    ShowWindow(h,SW_SHOWNOACTIVATE);
    std::string note;
    for(int i=0;i<15;++i)
        note+="# Heading\n\n> [link](https://example.test) #tag\n\n- [x] Checkbox\n\n| A | B |\n|---|---|\n| row | value |\n\n~~~\ncode\n~~~\n\n";
    const auto file=base/L"sample.md";
    { std::ofstream out(file); out<<note; }
    if(!loadFile(file.wstring())) return 4;
    const auto view=preview;
    auto command=[&](UINT id) { SendMessageW(h,WM_COMMAND,id,0); pump(); };
    auto cycle=[&] {
        command(ID_READ);
        if(!readMode || preview!=view || !IsWindowVisible(view)) return false;
        command(ID_READ);
        return !readMode && preview==view && !IsWindowVisible(view);
    };
    for(int i=0;i<8;++i) {
        command(ID_THEME);
        if(!cycle()) return 5;
    }
    auto before=usage();
    for(int i=0;i<100;++i) command(ID_THEME);
    auto themed=usage();
    if(!stable("100 theme switches",before,themed)) return 6;
    for(int i=0;i<100;++i) if(!cycle()) return 7;
    auto read=usage();
    if(!stable("100 reader open/close cycles",themed,read)) return 8;
    auto edit=documents[active].edit;
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("dirty fixture A"));
    documents[active].dirty=true;
    writeSession();
    const auto sentinel=std::filesystem::file_time_type::clock::now()-std::chrono::hours(24);
    std::filesystem::last_write_time(sessionPath,sentinel);
    const auto setTime=std::filesystem::last_write_time(sessionPath);
    for(int i=0;i<4;++i) SendMessageW(h,WM_TIMER,2,0);
    if(std::filesystem::last_write_time(sessionPath)!=setTime) return 9;
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("dirty fixture B"));
    documents[active].dirty=true;
    SendMessageW(h,WM_TIMER,2,0);
    std::ifstream session(sessionPath,std::ios::binary);
    const std::string saved((std::istreambuf_iterator<char>(session)),{});
    if(saved.find("dirty fixture B")==std::string::npos || std::filesystem::last_write_time(sessionPath)==setTime) return 10;
    std::puts("Saved unsafe root isolated without overwrite; unchanged timer writes: 0; changed dirty text saved");
    return 0;
}
