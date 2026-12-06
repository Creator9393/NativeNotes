#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "LargeDocument.h"
#include "FileActions.h"
#include "VaultIndex.h"
#include "NoteLinks.h"
#include <psapi.h>
#include <chrono>
#include <cstdio>
#include <iomanip>

namespace fs=std::filesystem;
namespace {
using Clock=std::chrono::steady_clock;
constexpr size_t MiB=1024*1024;
constexpr char suffix[]="\nSTAGE20_EDIT\n";
struct Case { const wchar_t* name; size_t bytes; int shape; bool limited; };
const Case cases[]={
    {L"1MiB.md",MiB,0,false},{L"1MiB.txt",MiB,0,false},
    {L"10MiB.md",10*MiB,0,true},{L"10MiB.txt",10*MiB,0,true},
    {L"50MiB.md",50*MiB,0,true},{L"50MiB.txt",50*MiB,0,true},
    {L"long-line.md",300000,1,true},{L"100k-lines.md",600000,2,true}
};
std::string unit(int shape) {
    if(shape==1) return "A";
    if(shape==2) return "line!\n";
    auto row=std::string("This is a NativeNotes performance fixture with **bold** and `inline code`. ");
    row.resize(250,'a'); row+="\r\n"; return row;
}
bool makeFixture(const fs::path& path,const Case& spec) {
    auto line=unit(spec.shape);
    std::string chunk; while(chunk.size()<65536) chunk+=line;
    std::ofstream out(path,std::ios::binary);
    for(size_t remaining=spec.bytes;remaining;) {
        size_t n=(std::min)(remaining,chunk.size());
        out.write(chunk.data(),n); remaining-=n;
    }
    return static_cast<bool>(out);
}
bool checkFile(const fs::path& path,const Case& spec) {
    auto line=unit(spec.shape); std::ifstream in(path,std::ios::binary);
    std::string chunk(65536,'\0');
    for(size_t offset=0;offset<spec.bytes;) {
        auto n=(std::min)(spec.bytes-offset,chunk.size());
        if(!in.read(chunk.data(),n)) return false;
        for(size_t j=0;j<n;++j) if(chunk[j]!=line[(offset+j)%line.size()]) return false;
        offset+=n;
    }
    std::string tail((std::istreambuf_iterator<char>(in)),{});
    return tail==suffix;
}
void pump() {
    MSG message{};
    while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE))
        if(message.message!=WM_QUIT) DispatchMessageW(&message);
}
PROCESS_MEMORY_COUNTERS_EX memory() {
    PROCESS_MEMORY_COUNTERS_EX m{}; m.cb=sizeof(m);
    GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m),sizeof(m));
    return m;
}
double elapsed(Clock::time_point start) {
    return std::chrono::duration<double,std::milli>(Clock::now()-start).count();
}
int child(const fs::path& dir,int number) {
    if(number<0 || static_cast<size_t>(number)>=std::size(cases)) return 1;
    const auto& spec=cases[number];
    sessionPath=dir/L"session.bin"; rootFolder.clear();
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 2;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(!lexillaLibrary || !(createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer")))) return 2;
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_WIN95_CLASSES}; InitCommonControlsEx(&controls);
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesToolbar"; wc.lpfnWndProc=toolbarProc; RegisterClassW(&wc);
    wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    auto owner=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,wc.lpszClassName,L"Private large file regression",
        WS_OVERLAPPEDWINDOW,-16000,-16000,1100,780,nullptr,nullptr,instance,nullptr);
    if(!owner) return 3;
    ShowWindow(owner,SW_SHOWNOACTIVATE); pump();
    const auto path=dir/spec.name;
    const auto before=memory(); auto start=Clock::now();
    if(!loadFile(path.wstring(),true)) return 4;
    const auto openMs=elapsed(start); auto edit=documents[active].edit;
    auto afterOpen=memory();
    if(sci(edit,SCI_GETLENGTH)!=spec.bytes || largeDocument(edit)!=spec.limited) return 5;
    if(spec.limited && (sci(edit,SCI_GETLEXER)!=SCLEX_CONTAINER || sci(edit,SCI_GETWRAPMODE)!=SC_WRAP_NONE ||
        statusText!=wikiUiText(IDS_LARGE_MODE))) return 6;
    start=Clock::now();
    sci(edit,SCI_INSERTTEXT,spec.bytes,reinterpret_cast<LPARAM>(suffix)); pump();
    const auto editMs=elapsed(start);
    if(sci(edit,SCI_GETLENGTH)!=spec.bytes+sizeof(suffix)-1) return 7;
    start=Clock::now();
    if(!saveDocument(active)) return 8;
    const auto saveMs=elapsed(start);
    auto afterSave=memory();
    if(!checkFile(path,spec)) return 9;
    start=Clock::now();
    SendMessageW(owner,WM_COMMAND,ID_READ,0);
    const auto previewMs=elapsed(start);
    auto afterPreview=memory();
    if(readMode==spec.limited) return 10;
    if(spec.limited) {
        if(statusText!=wikiUiText(IDS_LARGE_MODE)) return 11;
    } else {
        if(GetWindowTextLengthW(preview)<static_cast<int>(spec.bytes/2) || !previewWarning().empty()) return 12;
    }
    start=Clock::now();
    if(readMode) SendMessageW(owner,WM_COMMAND,ID_READ,0);
    const auto backMs=elapsed(start);
    auto final=memory();
    std::ofstream result(dir/L"metrics.txt");
    result<<std::fixed<<std::setprecision(2)<<utf8(spec.name)<<' '<<spec.bytes<<" open/edit/save/read/back(ms)="
        <<openMs<<'/'<<editMs<<'/'<<saveMs<<'/'<<previewMs<<'/'<<backMs
        <<" private MiB baseline/open/save/read/end="<<before.PrivateUsage/double(MiB)<<'/'
        <<afterOpen.PrivateUsage/double(MiB)<<'/'<<afterSave.PrivateUsage/double(MiB)<<'/'
        <<afterPreview.PrivateUsage/double(MiB)<<'/'<<final.PrivateUsage/double(MiB)
        <<" peakWS MiB="<<final.PeakWorkingSetSize/double(MiB)<<" limited="<<spec.limited<<'\n';
    result.close();
    if(path.extension()==L".md") {
        startVaultIndex(dir.wstring(),false,dir,owner,true);
        std::shared_ptr<const VaultIndexSnapshot> snapshot;
        auto deadline=GetTickCount64()+15000;
        while(!snapshot && GetTickCount64()<deadline) {
            snapshot=vaultIndexSnapshot(dir.wstring(),false); Sleep(20);
        }
        if(!snapshot) return 14;
        bool searchable=false;
        for(const auto& entry:snapshot->files)
            if(entry.second->path.filename()==path.filename()) searchable=entry.second->searchable;
        if(searchable==spec.limited) return 15;
        stopVaultIndex();
    }
    if(number==6) {
        newDocument(L"", "small");
        auto grown=documents[active].edit;
        std::string longLine(maxRichLineBytes+1,'A');
        sci(grown,SCI_INSERTTEXT,0,reinterpret_cast<LPARAM>(longLine.c_str())); pump();
        if(!markedLargeDocument(grown) || sci(grown,SCI_GETLEXER)!=SCLEX_CONTAINER ||
           sci(grown,SCI_GETWRAPMODE)!=SC_WRAP_NONE) return 16;
        const auto tooBig=dir/L"over-limit.txt";
        { std::ofstream out(tooBig,std::ios::binary); out.seekp(maxEditableFileBytes); out.put('x'); }
        if(loadFile(tooBig.wstring(),true)) return 17;
    }
    DestroyWindow(owner);
    return before.PrivateUsage && final.PrivateUsage && !readMode?0:13;
}
struct FixtureCleanup {
    fs::path dir;
    ~FixtureCleanup(){std::error_code ec; fs::remove_all(dir,ec);}
};
bool runCase(const fs::path& dir,int number) {
    wchar_t exe[32768]{}; if(!GetModuleFileNameW(nullptr,exe,32768)) return false;
    auto command=L"\""+std::wstring(exe)+L"\" --case \""+dir.wstring()+L"\" "+std::to_wstring(number);
    STARTUPINFOW startup{}; startup.cb=sizeof(startup); PROCESS_INFORMATION process{};
    if(!CreateProcessW(exe,command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&process)) return false;
    CloseHandle(process.hThread);
    auto status=WaitForSingleObject(process.hProcess,90000);
    DWORD exitCode=1;
    if(status==WAIT_OBJECT_0) GetExitCodeProcess(process.hProcess,&exitCode);
    else {
        // Only the child created above; never terminate a user process.
        TerminateProcess(process.hProcess,99); WaitForSingleObject(process.hProcess,5000);
    }
    CloseHandle(process.hProcess);
    if(status!=WAIT_OBJECT_0 || exitCode) {
        std::printf("large fixture %d failed: wait=%lu exit=%lu\n",number,status,exitCode); return false;
    }
    std::ifstream metrics(dir/L"metrics.txt");
    std::string line; if(!std::getline(metrics,line)) return false;
    std::puts(line.c_str()); return true;
}
}
int wmain(int argc,wchar_t** argv) {
    if(argc==4 && std::wstring(argv[1])==L"--case") return child(argv[2],_wtoi(argv[3]));
    auto base=fs::temp_directory_path()/(L"NativeNotes-stage20-large-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!fs::create_directory(base)) return 1;
    FixtureCleanup cleanup{base};
    for(int i=0;i<static_cast<int>(std::size(cases));++i) {
        auto dir=base/std::to_wstring(i);
        if(!fs::create_directory(dir) || !makeFixture(dir/cases[i].name,cases[i]) || !runCase(dir,i)) return 2;
    }
    // Limit boundary and long-line detection can be verified without any
    // external files or app settings.
    if(exceedsRichDocumentLimits(std::string(maxRichLineBytes,'a')) ||
       !exceedsRichDocumentLimits(std::string(maxRichLineBytes+1,'a')) ||
       !exceedsRichDocumentLimits(std::string(maxRichDocumentLines,'\n'))) return 3;
    std::puts("8 isolated large-file editing children passed; all saved bytes verified.");
    return 0;
}
