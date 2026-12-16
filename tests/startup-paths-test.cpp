#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include <cstdio>

namespace {
namespace fs=std::filesystem;
struct Fixture {
    fs::path folder;
    HWND owner{};
    bool created=false;
    ~Fixture() {
        if(IsWindow(owner)) DestroyWindow(owner);
        if(graphicsToken) Gdiplus::GdiplusShutdown(graphicsToken);
        if(created) {
            std::error_code ec;
            const auto target=fs::weakly_canonical(folder,ec);
            if(!ec && target==folder) fs::remove_all(target,ec);
        }
    }
};
bool put(const fs::path& path,const char* bytes) {
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    out<<bytes; out.close();
    return static_cast<bool>(out);
}
std::wstring quoted(const fs::path& path) { return L"\""+path.wstring()+L"\""; }
bool containsPath(const fs::path& path) {
    return std::any_of(documents.begin(),documents.end(),[&](const Document& doc) {
        return _wcsicmp(doc.path.c_str(),path.c_str())==0;
    });
}
}

int main() {
    // A second process on this same isolated desktop sends the real WM_COPYDATA.
    queueStartupPaths(GetCommandLineW());
    if(!queuedStartupPaths().empty()) {
        sessionPath=fs::current_path()/L"NativeNotes-data"/L"session.bin";
        return launch::forward(queuedStartupPaths())?0:30;
    }
    Fixture app;
    app.folder=fs::canonical(fs::temp_directory_path())/
        (L"NativeNotes-startup-test-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!fs::create_directory(app.folder)) return 1;
    app.created=true;
    const auto plain=app.folder/L"plain",blocked=app.folder/L"blocked";
    fs::create_directory(plain); fs::create_directory(blocked);
    sessionPath=app.folder/L"sentinel-session.bin";
    if(initPortableSessionPath(plain/L"NativeNotes.exe") || sessionPath!=app.folder/L"sentinel-session.bin") return 2;
    if(!put(blocked/L"NativeNotes.portable","") || !put(blocked/L"NativeNotes-data","keep")) return 3;
    if(!initPortableSessionPath(blocked/L"NativeNotes.exe") || !sessionPath.empty()) return 4;
    if(!put(app.folder/L"NativeNotes.portable","")) return 5;
    const auto expectedState=app.folder/L"NativeNotes-data"/L"session.bin";
    if(!initPortableSessionPath(app.folder/L"NativeNotes.exe") || sessionPath!=expectedState) return 6;
    rootFolder=app.folder.wstring();
    loadRootFolder();
    if(!rootFolder.empty()) return 7; // fresh portable must not import the profile's vault
    const auto originalVault=app.folder/L"saved vault",chosenVault=app.folder/L"new vault";
    fs::create_directory(originalVault); fs::create_directory(chosenVault);
    if(!openVaultFolder(originalVault.wstring())) return 8;
    rootFolder.clear(); loadRootFolder();
    if(rootFolder!=originalVault.wstring()) return 9;
    const auto original=originalVault/L"saved note.md";
    const auto markdown=chosenVault/L"new note with spaces.md";
    const auto textFile=chosenVault/L"유니코드 text.txt";
    const auto executable=chosenVault/L"not a document.exe";
    if(!put(original,"# Saved\n") || !put(markdown,"# New Markdown\n") ||
       !put(textFile,"Plain text\n") || !put(executable,"never launch this")) return 10;

    // Native message dispatch in a hidden, test-owned window. No actual
    // desktop is operated and the only data paths are the fixture's files.
    Gdiplus::GdiplusStartupInput graphicsInput;
    if(Gdiplus::GdiplusStartup(&graphicsToken,&graphicsInput,nullptr)!=Gdiplus::Ok ||
       !LoadLibraryW(L"Scintilla.dll")) return 11;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(lexillaLibrary) createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer"));
    if(!createLexer) return 12;
    HINSTANCE instance=GetModuleHandleW(nullptr);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc;
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc;
    if(!RegisterClassW(&bar) || !RegisterClassW(&wc)) return 13;
    app.owner=CreateWindowExW(0,wc.lpszClassName,L"Startup fixture",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
                              0,0,1000,720,nullptr,nullptr,instance,nullptr);
    if(!app.owner) return 14;
    MSG initial{};
    PeekMessageW(&initial,app.owner,WM_APP+3,WM_APP+3,PM_REMOVE); // seed recovery before startup dispatch
    if(!loadFile(original.wstring(),true)) return 15;
    writeSession();
    if(!validSessionFile(sessionPath.wstring())) return 16;
    for(auto& doc:documents) DestroyWindow(doc.edit);
    documents.clear(); TabCtrl_DeleteAllItems(tabs); active=-1;
    newDocument();
    const auto command=quoted(app.folder/L"NativeNotes.exe")+L" "+quoted(chosenVault)+L" "+
        quoted(original)+L" "+quoted(markdown)+L" "+quoted(executable)+L" "+
        quoted(chosenVault/L"missing.md")+L" "+quoted(textFile);
    queueStartupPaths(command.c_str());
    SendMessageW(app.owner,WM_APP+3,0,0); // normal async startup: restore session, then CLI paths
    if(documents.size()!=3 || !containsPath(original) || !containsPath(markdown) ||
       !containsPath(textFile) || active<0 || documents[active].path!=textFile.wstring()) return 17;
    if(rootFolder!=chosenVault.wstring() || containsPath(executable) || openStartupPaths()!=0) return 18;
    // No arguments must preserve the current state.
    const auto onlyExe=quoted(app.folder/L"NativeNotes.exe");
    queueStartupPaths(onlyExe.c_str());
    if(openStartupPaths()!=0 || documents.size()!=3 || rootFolder!=chosenVault.wstring()) return 19;
    writeSession();
    if(!validSessionFile(expectedState.wstring()) || !fs::is_regular_file(expectedState)) return 20;
    if(alwaysNewWindow || !SetPropW(app.owner,launch::profile().c_str(),reinterpret_cast<HANDLE>(1))) return 21;
    auto extra=chosenVault/L"extra.md";
    if(!put(extra,"# Extra")) return 22;
    auto deliver=[&](std::vector<std::wstring> paths) {
        if(!launch::forward(paths)) return false;
        MSG message{};
        if(!PeekMessageW(&message,app.owner,launch::dispatch,launch::dispatch,PM_REMOVE)) return false;
        DispatchMessageW(&message);
        return true;
    };
    ShowWindow(app.owner,SW_MINIMIZE);
    wchar_t testExe[32768]{};
    if(!GetModuleFileNameW(nullptr,testExe,32768)) return 27;
    auto args=quoted(testExe)+L" "+quoted(extra.lexically_relative(app.folder))+L" "+quoted(markdown);
    STARTUPINFOW si{sizeof(si)};
    wchar_t desktop[256]{};
    DWORD required=0;
    if(!GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),UOI_NAME,
                                  desktop,sizeof(desktop),&required)) return 31;
    si.lpDesktop=desktop;
    PROCESS_INFORMATION pi{};
    if(!CreateProcessW(testExe,args.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,
                       app.folder.c_str(),&si,&pi)) return 28;
    while(MsgWaitForMultipleObjects(1,&pi.hProcess,FALSE,10000,QS_SENDMESSAGE)==WAIT_OBJECT_0+1) {
        MSG sent{};
        PeekMessageW(&sent,nullptr,0,0,PM_NOREMOVE);
    }
    DWORD result=STILL_ACTIVE;
    GetExitCodeProcess(pi.hProcess,&result);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    MSG forwarded{};
    if(result || !PeekMessageW(&forwarded,app.owner,launch::dispatch,launch::dispatch,PM_REMOVE)) return 29;
    DispatchMessageW(&forwarded);
    if(IsIconic(app.owner)) return 32;
    auto tabCount=[](const fs::path& path) {
        return std::count_if(documents.begin(),documents.end(),[&](const Document& doc) {
            return _wcsicmp(doc.path.c_str(),path.c_str())==0;
        });
    };
    if(documents.size()!=4 || TabCtrl_GetItemCount(tabs)!=4 || tabCount(extra)!=1) return 23;
    if(tabCount(markdown)!=1 || active<0 || documents[active].path!=markdown.wstring()) return 33;
    if(!deliver({}) || documents.size()!=4 || documents[active].path!=markdown.wstring()) return 24;
    alwaysNewWindow=true;
    if(launch::forward({extra.wstring()})) return 25;
    alwaysNewWindow=false;
    sessionPath=plain/L"session.bin";
    if(launch::forward({})) return 26;
    sessionPath=expectedState;
    RemovePropW(app.owner,launch::profile().c_str());
    std::puts("Portable state isolated; async startup restores saved session then opens quoted files and vault without shelling out.");
    return 0;
}
