#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "SplitView.h"
#include "ThemePalette.h"
#include "VaultIndexCache.h"
#include "NoticeIconCheck.h"
#include <cstdio>
#include <cstring>

namespace {
namespace fs=std::filesystem;
const std::string savedBody="original disk bytes\n";
const std::string editedBody="RECOVERY_TEST_UNSAVED_TEXT\n";
constexpr DWORD crashExit=0x534e;

std::string bytes(const fs::path& path) {
    std::ifstream input(path,std::ios::binary);
    return {std::istreambuf_iterator<char>(input),{}};
}
bool put(const fs::path& path,const std::string& data) {
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    out.write(data.data(),data.size()); out.close(); return !!out;
}
template<class Predicate> bool waitUntil(Predicate ready,DWORD duration,bool pump=false) {
    const auto start=GetTickCount64();
    while(GetTickCount64()-start<duration) {
        if(pump) {
            MSG message{};
            while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)) {
                TranslateMessage(&message); DispatchMessageW(&message);
            }
        }
        if(ready()) return true;
        Sleep(10);
    }
    return false;
}
bool quarantined(const fs::path& path,const std::string& original) {
    for(const auto& item:fs::directory_iterator(path.parent_path())) {
        auto name=item.path().filename().wstring();
        if(name.rfind(path.filename().wstring()+L".corrupt.",0)==0 &&
           item.path().extension()==L".bak" && bytes(item.path())==original) return true;
    }
    return false;
}
std::string editorBytes(HWND edit) {
    size_t length=sci(edit,SCI_GETLENGTH);
    std::string data(length+1,'\0');
    sci(edit,SCI_GETTEXT,length+1,reinterpret_cast<LPARAM>(data.data()));
    data.resize(length); return data;
}
bool snapshotRatio(const std::string& data,int32_t ratio) {
    if(data.size()<16 || data.compare(0,4,"NNS6")!=0) return false;
    int32_t value{};
    memcpy(&value,data.data()+12,sizeof(value));
    return value==ratio;
}
bool recoveryNoticeSeen=false,recoveryNoticeCorrect=true;
LRESULT CALLBACK acceptRecovery(int code,WPARAM w,LPARAM l) {
    if(code==HCBT_ACTIVATE) {
        auto dialog=reinterpret_cast<HWND>(w);
        wchar_t title[64]{};
        GetWindowTextW(dialog,title,64);
        if(GetWindow(dialog,GW_OWNER)==mainWindow && wcscmp(title,L"작업 복구")==0) {
            recoveryNoticeSeen=true;
            recoveryNoticeCorrect=recoveryNoticeCorrect && questionNoticeAppearance(dialog,dark);
            PostMessageW(dialog,WM_COMMAND,IDYES,0);
        }
    }
    return CallNextHookEx(nullptr,code,w,l);
}
struct Window {
    HWND handle{};
    ~Window() { if(handle) DestroyWindow(handle); }
};
HWND createFixtureWindow(const fs::path& folder) {
    sessionPath=folder/L"session.bin"; rootFolder=(folder/L"vault").wstring();
    loadSettings();
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return nullptr;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(lexillaLibrary) createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer"));
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc;
    RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesRecoveryFixture"; wc.lpfnWndProc=windowProc;
    RegisterClassW(&wc);
    auto menu=CreateMenu();
    for(int i=0;i<8;++i) AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(CreatePopupMenu()),L"Fixture");
    // Private hidden test HWNDs only; no desktop/user window manipulation.
    return CreateWindowExW(0,wc.lpszClassName,L"Recovery fixture",WS_OVERLAPPEDWINDOW,0,0,900,700,
        nullptr,menu,instance,nullptr);
}
int findTab(const fs::path& file,int pane) {
    for(int i=0;i<static_cast<int>(documents.size());++i)
        if(documents[i].path==file.wstring() && documents[i].pane==pane) return i;
    return -1;
}
int childRun(const std::wstring& mode,const fs::path& folder) {
    Window window{createFixtureWindow(folder)};
    if(!window.handle) return 10;
    // Only the test process's own recovery notice may be accepted.
    auto hook=SetWindowsHookExW(WH_CBT,acceptRecovery,nullptr,GetCurrentThreadId());
    waitUntil([]{return true;},100,true);
    if(hook) UnhookWindowsHookEx(hook);
    auto a=folder/L"vault"/L"a.md",b=folder/L"vault"/L"b.md";
    if(mode==L"--writer") {
        if(!loadFile(a.wstring(),true) || !loadFile(b.wstring(),true)) return 11;
        if(!documents.empty() && documents[0].path.empty()) closeDocument(0);
        if(!toggleSplitView()) return 12;
        auto right=findTab(b,1);
        if(right<0 || documents.size()!=3) return 13;
        selectDocument(right); setSplitRatio(640);
        auto edit=documents[right].edit;
        auto start=GetTickCount64();
        sci(edit,SCI_APPENDTEXT,editedBody.size(),reinterpret_cast<LPARAM>(editedBody.data()));
        sci(edit,SCI_GOTOPOS,sci(edit,SCI_GETLENGTH));
        if(!documents[right].dirty) return 14;
        if(!waitUntil([&]{return bytes(sessionPath).find(editedBody)!=std::string::npos &&
                                 validSessionFile(sessionPath.wstring());},6000,true)) return 15;
        auto quick=GetTickCount64()-start;
        if(quick>=12000) return 16;
        // Changing the split ratio directly without a text notification
        // tests the existing 15-second periodic checkpoint independently.
        setSplitRatio(678);
        if(!waitUntil([&]{return snapshotRatio(bytes(sessionPath),678) &&
                                 validSessionFile(sessionPath.wstring());},25000,true)) return 17;
        if(!put(folder/L"ready.tmp",std::to_string(quick)+" "+std::to_string(GetTickCount64()-start)) ||
           !MoveFileExW((folder/L"ready.tmp").c_str(),(folder/L"ready").c_str(),MOVEFILE_WRITE_THROUGH)) return 18;
        Sleep(INFINITE); // The parent must terminate this owned child, not close its window.
    }
    if(mode==L"--restore") {
        if(!recoveryNoticeSeen || !recoveryNoticeCorrect) return 38;
        auto left=findTab(b,0),right=findTab(b,1);
        if(!splitViewEnabled() || splitRatio()!=678 || activePane()!=1 || documents.size()!=3 ||
           findTab(a,0)<0 || left<0 || right<0 || !sameDocument(documents[left].edit,documents[right].edit)) return 20;
        if(!documents[left].dirty || !documents[right].dirty || !documents[left].recovered ||
           editorBytes(documents[left].edit)!=savedBody+editedBody ||
           editorBytes(documents[right].edit)!=savedBody+editedBody) return 21;
        // The actual pre-crash file revision, not the newer file now on
        // disk, must be restored for subsequent conflict detection.
        auto current=diskFileRevision(b.wstring());
        auto old=documents[left].revision;
        if(!old.known || !old.exists || old.size!=savedBody.size() || current.size==old.size ||
           documents[right].revision.size!=old.size) return 22;
        return 0;
    }
    if(mode==L"--corrupt") {
        if(dark || editorFontSize!=14 || editorFontName!="Consolas" || !editorWrap ||
           themePreset!=ThemePreset::Default || splitViewEnabled() || documents.size()!=1 ||
           documents.front().dirty || !documents.front().path.empty()) return 23;
        return 0;
    }
    if(mode==L"--save") {
        auto target=folder/L"vault"/L"atomic.txt";
        if(!loadFile(target.wstring(),true)) return 24;
        auto edit=documents[active].edit;
        const char add[]="interrupted save\n";
        sci(edit,SCI_APPENDTEXT,sizeof(add)-1,reinterpret_cast<LPARAM>(add));
        if(writeDocumentFile(active,target.wstring())) return 25;
        return 26;
    }
    return 27;
}
struct Child {
    PROCESS_INFORMATION process{};
    ~Child() {
        if(process.hProcess) {
            if(WaitForSingleObject(process.hProcess,0)==WAIT_TIMEOUT) {
                TerminateProcess(process.hProcess,crashExit);
                WaitForSingleObject(process.hProcess,5000);
            }
            CloseHandle(process.hProcess); CloseHandle(process.hThread);
        }
    }
    bool launch(const std::wstring& mode,const fs::path& dir) {
        wchar_t executable[32768]{};
        if(!GetModuleFileNameW(nullptr,executable,32768)) return false;
        std::wstring command=L"\""+std::wstring(executable)+L"\" "+mode+L" \""+dir.wstring()+L"\"";
        STARTUPINFOW start{sizeof(start)};
        return CreateProcessW(executable,command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&start,&process)!=0;
    }
    bool crash() {
        DWORD result=0;
        return process.hProcess && WaitForSingleObject(process.hProcess,0)==WAIT_TIMEOUT &&
            TerminateProcess(process.hProcess,crashExit) && WaitForSingleObject(process.hProcess,5000)==WAIT_OBJECT_0 &&
            GetExitCodeProcess(process.hProcess,&result) && result==crashExit;
    }
    bool finished() {
        DWORD result=0;
        if(WaitForSingleObject(process.hProcess,15000)!=WAIT_OBJECT_0 ||
           !GetExitCodeProcess(process.hProcess,&result) || result!=0) {
            std::printf("child failure: %lu\n",result); return false;
        }
        return true;
    }
};
}

int wmain(int argc,wchar_t** argv) {
    if(argc==3) {
        auto folder=fs::absolute(argv[2]).lexically_normal();
        auto base=folder.filename()==L"atomic-fixture"?folder.parent_path():folder;
        auto temporary=fs::absolute(fs::temp_directory_path()).lexically_normal();
        if(temporary.filename().empty()) temporary=temporary.parent_path();
        if(base.parent_path()!=temporary || base.filename().wstring().rfind(L"NativeNotes-stage20-recovery-",0)!=0 ||
           bytes(base/L"fixture-marker")!="isolated recovery fixture") return 99;
        return childRun(argv[1],folder);
    }
    auto base=fs::temp_directory_path()/(L"NativeNotes-stage20-recovery-"+std::to_wstring(GetCurrentProcessId())+
        L"-"+std::to_wstring(GetTickCount64()));
    if(!fs::create_directory(base)) return 1;
    struct Fixture { fs::path base; ~Fixture(){std::error_code ec; fs::remove_all(base,ec);} } fixture{base};
    if(!put(base/L"fixture-marker","isolated recovery fixture")) return 1;
    fs::create_directory(base/L"vault");
    auto a=base/L"vault"/L"a.md",b=base/L"vault"/L"b.md",session=base/L"session.bin";
    if(!put(a,"# original\n") || !put(b,savedBody)) return 2;
    {
        Child writer;
        if(!writer.launch(L"--writer",base) ||
           !waitUntil([&]{return fs::is_regular_file(base/L"ready") ||
               WaitForSingleObject(writer.process.hProcess,0)==WAIT_OBJECT_0;},35000) ||
           !fs::is_regular_file(base/L"ready") || !writer.crash()) return 3;
    }
    std::printf("autosave first edit and periodic checkpoint (ms): %s\n",bytes(base/L"ready").c_str());
    auto previous=bytes(session);
    if(bytes(b)!=savedBody || !validSessionFile(session.wstring()) || previous.find(editedBody)==std::string::npos) return 4;
    if(!put(b,"outside changed bytes after crash and before reopening\n")) return 5;
    { Child restore; if(!restore.launch(L"--restore",base) || !restore.finished()) return 6; }
    if(bytes(b)!="outside changed bytes after crash and before reopening\n") return 7;
    auto corrupt=previous;
    corrupt[corrupt.find(editedBody)]^=1;
    auto settings=base/L"settings.txt";
    const std::string brokenSettings="1\n0 0 900 700 0\n22\n1 0 9 0\n";
    if(!put(session,corrupt) || validSessionFile(session.wstring()) || !put(settings,brokenSettings)) return 8;
    { Child recovery; if(!recovery.launch(L"--corrupt",base) || !recovery.finished()) return 9; }
    if(!quarantined(session,corrupt) || !quarantined(settings,brokenSettings)) return 28;
    // A cache that passes its structure but fails the stored checksum is
    // quarantined and can be replaced by a healthy newly generated index.
    auto file=std::make_shared<IndexedVaultFile>(); file->path=a; file->text="# original\n"; file->size=file->text.size();
    file->searchable=true;
    auto cache=base/L"index.bin";
    VaultIndexSnapshot index; index.root=(base/L"vault").wstring(); index.files.emplace(a.wstring(),file);
    saveVaultIndexCache(cache,index); auto cacheBytes=bytes(cache);
    if(cacheBytes.empty()) return 29;
    cacheBytes.back()^=1;
    if(!put(cache,cacheBytes)) return 30;
    VaultIndexSnapshot restored; restored.root=index.root;
    loadVaultIndexCache(cache,restored);
    if(!restored.files.empty() || !quarantined(cache,cacheBytes)) return 31;
    saveVaultIndexCache(cache,index); loadVaultIndexCache(cache,restored);
    if(restored.files.size()!=1 || restored.files.begin()->second->text!=file->text) return 32;

    // Keep the target open without delete sharing so replacement cannot
    // commit. Terminate the save process as soon as it has created its
    // exclusively named temporary file; the original must be identical.
    auto atomic=base/L"vault"/L"atomic.txt";
    std::string original; original.reserve(8*1024*1024);
    for(int i=0;i<131072;++i) original+="0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ\n";
    bool crashOk=false;
    {
        // Use an independent session location, without the prior dirty
        // snapshot or malformed-state fixtures.
        auto save=base/L"atomic-fixture"; fs::create_directories(save/L"vault");
        atomic=save/L"vault"/L"atomic.txt";
        if(!put(atomic,original)) return 35;
        HANDLE lock=CreateFileW(atomic.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if(lock==INVALID_HANDLE_VALUE) return 36;
        Child saver;
        if(saver.launch(L"--save",save)) {
            std::wstring prefix=L".native-notes-"+std::to_wstring(saver.process.dwProcessId)+L"-";
            auto hasTemp=[&] {
                for(const auto& entry:fs::directory_iterator(atomic.parent_path()))
                    if(entry.path().filename().wstring().rfind(prefix,0)==0 && entry.path().extension()==L".tmp") return true;
                return false;
            };
            crashOk=waitUntil([&]{return hasTemp() || WaitForSingleObject(saver.process.hProcess,0)==WAIT_OBJECT_0;},15000)
                && hasTemp() && saver.crash();
        }
        CloseHandle(lock);
    }
    if(!crashOk || bytes(atomic)!=original) return 37;
    std::puts("forced process termination: dirty shared document, open tabs, split state, disk revision; interrupted save original unchanged; corrupt settings/session/cache backups passed");
    return 0;
}
