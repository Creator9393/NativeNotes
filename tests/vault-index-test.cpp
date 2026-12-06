#define UNICODE
#define _UNICODE
#include "VaultIndex.h"
#include "VaultIndexPolicy.h"
#include "VaultSearchInternal.h"
#include "TextUtil.h"
#include <windows.h>
#include <psapi.h>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <thread>

using Clock=std::chrono::steady_clock;
namespace fs=std::filesystem;
struct StopWorker { ~StopWorker() { stopVaultIndex(); } };

bool write(const fs::path& path,const std::string& text) {
    std::ofstream out(path,std::ios::binary);
    return !!(out<<text);
}
template<class Ready> std::shared_ptr<const VaultIndexSnapshot> waitFor(const fs::path& root,Ready ready) {
    auto timeout=Clock::now()+std::chrono::seconds(15);
    do {
        auto state=vaultIndexSnapshot(root.wstring(),false);
        if(state && ready(*state)) return state;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    } while(Clock::now()<timeout);
    return {};
}
bool waitForState(VaultIndexState state) {
    auto until=Clock::now()+std::chrono::seconds(5);
    while(Clock::now()<until) {
        if(vaultIndexState()==state) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return false;
}
std::shared_ptr<const VaultIndexSnapshot> start(const fs::path& root,const fs::path& data) {
    startVaultIndex(root.wstring(),false,data,nullptr);
    return waitFor(root,[](const auto&){return true;});
}

int benchmark(const fs::path& base,bool cold) {
    auto root=base/L"notes", data=base/L"data";
    if(cold) {
        fs::create_directories(root);
        fs::create_directories(data);
        std::string text="# Benchmark note\n[[Target#Part]] #tag\n";
        for(int line=0;line<60;++line) text+="A representative note with several words and plain text content.\n";
        for(int i=0;i<1000;++i) if(!write(root/(std::to_wstring(i)+L".md"),text)) return 40;
    }
    PROCESS_MEMORY_COUNTERS before{},after{};
    GetProcessMemoryInfo(GetCurrentProcess(),&before,sizeof(before));
    auto t=Clock::now();
    StopWorker cleanup;
    auto snapshot=start(root,data);
    if(!snapshot || snapshot->notes!=1000 || snapshot->readFiles!=(cold?1000:0)) return 41;
    auto ready=Clock::now();
    stopVaultIndex();
    GetProcessMemoryInfo(GetCurrentProcess(),&after,sizeof(after));
    std::printf("%s notes=%zu read=%zu ready_ms=%.1f peak_working_set_mib=%.2f baseline_mib=%.2f\n",
         cold?"cold":"warm",snapshot->notes,snapshot->readFiles,
         std::chrono::duration<double,std::milli>(ready-t).count(),after.PeakWorkingSetSize/1048576.0,before.WorkingSetSize/1048576.0);
    return 0;
}

int wmain(int argc,wchar_t** argv) {
    if(argc==3) return benchmark(argv[2],std::wstring(argv[1])==L"cold");
    const auto base=fs::temp_directory_path()/(L"NativeNotes-index-test-"+std::to_wstring(GetCurrentProcessId()));
    auto root=base/L"notes", data=root/L"app-data";
    if(!fs::create_directories(root/L"sub") || !fs::create_directories(data)) return 1;
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove_all(path,ec); } } cleanup{base};
    StopWorker stop;
    auto original=root/L"one.md", renamed=root/L"sub"/L"renamed.md", plain=root/L"two.txt";
    if(!write(original,utf8(L"# Title\n[[ unclosed + [[Target#Section]] ![[image]] #tag #한글태그\n~~~\n[[ignored]] #ignored\n~~~\n")) ||
       !write(plain,"plainneedle\n") || !write(root/L"hidden.md","secretneedle\n")) return 2;
    SetFileAttributesW((root/L"hidden.md").c_str(),FILE_ATTRIBUTE_HIDDEN);
    for(auto name:{L".git",L"node_modules",L"hidden-dir",L"system-dir"}) {
        fs::create_directory(root/name);
        if(!write(root/name/L"excluded.md","# noindex\n")) return 16;
    }
    SetFileAttributesW((root/L"hidden-dir").c_str(),FILE_ATTRIBUTE_HIDDEN);
    SetFileAttributesW((root/L"system-dir").c_str(),FILE_ATTRIBUTE_SYSTEM);
    { std::ofstream large(root/L"oversize.md",std::ios::binary); large.seekp(maxFileBytes); large.put('a'); }
    if(!write(root/L"image.png","not a note") || !write(root/L"activity.log","logneedle\n")) return 17;
    VaultRequest fallback;
    fallback.generation=nextVaultSearchGeneration(); fallback.root=root.wstring(); fallback.term=L"plainneedle";
    if(searchFiles(fallback).count!=1) return 15;
    auto first=start(root,data);
    if(!first || first->notes!=1 || first->readFiles!=1 || first->files.size()!=1) return 3;
    auto get=[&](const VaultIndexSnapshot& index,const fs::path& path){return index.files.at(pathKey(path.wstring()));};
    auto note=get(*first,original);
    if(note->headings!=std::vector<std::wstring>{L"Title"} || note->links!=std::vector<std::wstring>{L"Target#Section"} ||
       note->tags!=std::vector<std::wstring>{L"tag",L"한글태그"}) return 4;
    stopVaultIndex();
    auto warm=start(root,data);
    if(!warm || warm->readFiles || get(*warm,original)->links!=note->links) return 5;
    auto cache=fs::directory_iterator(data)->path();
    auto cacheTime=fs::last_write_time(cache);
    for(int i=0;i<4;++i) if(!write(root/L"activity.log",std::to_string(i))) return 18;
    std::this_thread::sleep_for(std::chrono::milliseconds(2400));
    if(vaultIndexSnapshot(root.wstring(),false)!=warm || fs::last_write_time(cache)!=cacheTime) return 19;
    std::weak_ptr<const VaultIndexSnapshot> oldSnapshot=warm;
    warm.reset();
    if(!write(original,"# New Title\nreplacementneedle\n")) return 6;
    auto updated=waitFor(root,[&](const auto& s){return get(s,original)->text.find("replacementneedle")!=std::string::npos;});
    if(!updated || updated->readFiles!=1) return 7;
    for(int i=0;i<100 && !oldSnapshot.expired();++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    if(!oldSnapshot.expired()) return 20;
    fs::rename(original,renamed);
    if(!write(root/L"new.md","newneedle\n")) return 8;
    auto moved=waitFor(root,[&](const auto& s){return s.notes==2 && s.files.count(pathKey(renamed.wstring())) &&
                                                    !s.files.count(pathKey(original.wstring()));});
    if(!moved) return 9;
    fs::remove(renamed);
    auto deleted=waitFor(root,[](const auto& s){return s.notes==1 && s.files.size()==1;});
    if(!deleted) return 10;
    VaultRequest request;
    request.generation=nextVaultSearchGeneration(); request.root=root.wstring(); request.term=L"needle";
    request.unsaved[pathKey(plain.wstring())]="unsavedneedle\n";
    auto results=searchFiles(request);
    if(results.count!=2 || results.groups.size()!=2 || results.groups[1].shown[0].fullLine->find(L"unsavedneedle")==std::wstring::npos)
        return 11;
    stopVaultIndex();
    for(const auto& item:fs::directory_iterator(data))
        if(!write(item.path(),"corrupt cache")) return 12;
    auto recovered=start(root,data);
    if(!recovered || recovered->notes!=1 || recovered->readFiles!=1) return 13;
    stopVaultIndex();
    const auto drive=fs::temp_directory_path().root_path();
    wchar_t windows[MAX_PATH]{},profile[MAX_PATH]{},programs[MAX_PATH]{};
    GetWindowsDirectoryW(windows,MAX_PATH);
    SHGetFolderPathW(nullptr,CSIDL_PROFILE,nullptr,SHGFP_TYPE_CURRENT,profile);
    SHGetFolderPathW(nullptr,CSIDL_PROGRAM_FILES,nullptr,SHGFP_TYPE_CURRENT,programs);
    if(!vaultRootTooBroad(drive) || !vaultRootTooBroad(windows) || !vaultRootTooBroad(profile) ||
       !vaultRootTooBroad(programs) || vaultRootTooBroad(root)) return 21;
    startVaultIndex(drive.wstring(),false,data,nullptr);
    if(!waitForState(VaultIndexState::UnsafeRoot) || vaultIndexSnapshot(drive.wstring(),false)) return 22;
    auto limit=base/L"limit";
    fs::create_directory(limit);
    for(size_t n=0;n<vaultNoteLimit;++n)
        if(!write(limit/(std::to_wstring(n)+L".md"),"")) return 23;
    startVaultIndex(limit.wstring(),false,data,nullptr);
    if(!waitForState(VaultIndexState::LimitReached) || vaultIndexSnapshot(limit.wstring(),false)) return 24;
    auto bulky=base/L"bulky";
    fs::create_directory(bulky);
    for(size_t n=0;n<=vaultTextBudget/maxFileBytes;++n) {
        std::ofstream large(bulky/(std::to_wstring(n)+L".md"),std::ios::binary);
        large.seekp(maxFileBytes-1); large.put('a');
        if(!large) return 25;
    }
    startVaultIndex(bulky.wstring(),false,data,nullptr);
    if(!waitForState(VaultIndexState::LimitReached) || vaultIndexSnapshot(bulky.wstring(),false)) return 26;
    if(fs::last_write_time(cache)<cacheTime) return 27;
    wchar_t text[128]{};
    if(!LoadStringW(GetModuleHandleW(nullptr),1101,text,128) || !LoadStringW(GetModuleHandleW(nullptr),1102,text,128)) return 14;
    std::puts("Vault index metadata, watch, exclusions, cache, text search and budget guards passed");
    return 0;
}
