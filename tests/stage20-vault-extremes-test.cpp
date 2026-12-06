#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "VaultIndex.h"
#include "NoteLinks.h"
#include "LocalGraphModel.h"
#include "LocalGraphDrawing.h"
#include "LocalGraphPanel.h"
#include "BacklinkPanel.h"
#include "../resources/LargeDocumentStrings.h"
#include <psapi.h>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <thread>

namespace fs=std::filesystem;
using Clock=std::chrono::steady_clock;
namespace {
struct Fixture {
    fs::path base;
    ~Fixture() {
        stopVaultIndex();
        // Only a uniquely created, dedicated temporary fixture is removed.
        if(base.empty()) return;
        std::error_code ec; fs::remove_all(base,ec);
    }
};
bool write(const fs::path& path,const std::string& text) {
    std::ofstream out(path,std::ios::binary);
    return !!(out<<text);
}
double elapsed(Clock::time_point start) {
    return std::chrono::duration<double,std::milli>(Clock::now()-start).count();
}
double workingSet() {
    PROCESS_MEMORY_COUNTERS memory{};
    return GetProcessMemoryInfo(GetCurrentProcess(),&memory,sizeof(memory))?memory.WorkingSetSize/1048576.0:0;
}
template<class Predicate> std::shared_ptr<const VaultIndexSnapshot> waitFor(const fs::path& root,Predicate predicate) {
    auto until=Clock::now()+std::chrono::seconds(20);
    do {
        auto index=vaultIndexSnapshot(root.wstring(),false);
        if(index && predicate(*index)) return index;
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } while(Clock::now()<until);
    return {};
}
bool containsText(const VaultIndexSnapshot& index,const std::string& text) {
    return index.files.size()==1 && index.notes==1 && index.files.begin()->second->text==text;
}
int watchTest(const fs::path& base,const fs::path& data) {
    const auto root=base/L"watched",rotated=base/L"rotated",renamed=base/L"renamed";
    fs::create_directory(root);
    const auto note=root/L"one.md";
    if(!write(note,"before\n")) return 2;
    auto stamp=fs::last_write_time(note);
    startVaultIndex(root.wstring(),false,data,nullptr);
    if(!waitFor(root,[](const auto& s){return containsText(s,"before\n");})) return 3;
    // Replace the entire directory with a different directory containing
    // the same path, size and modification time before the watcher polls.
    auto start=Clock::now();
    fs::rename(root,rotated);
    fs::create_directory(root);
    if(!write(note,"after!\n")) return 4;
    fs::last_write_time(note,stamp);
    if(!waitFor(root,[](const auto& s){return containsText(s,"after!\n");})) return 5;
    const auto replaceTime=elapsed(start);
    start=Clock::now();
    fs::rename(root,renamed);
    if(!waitFor(root,[](const auto& s){return s.files.empty();})) return 6;
    const auto missingTime=elapsed(start);
    start=Clock::now();
    fs::rename(renamed,root);
    if(!waitFor(root,[](const auto& s){return containsText(s,"after!\n");})) return 7;
    const auto recreateTime=elapsed(start);
    start=Clock::now();
    if(!fs::remove(note) || !fs::remove(root)) return 8;
    if(!waitFor(root,[](const auto& s){return s.files.empty();})) return 9;
    const auto removeTime=elapsed(start);
    stopVaultIndex();
    start=Clock::now();
    startVaultIndex(root.wstring(),false,data,nullptr);
    if(!waitFor(root,[](const auto& s){return s.files.empty();})) return 10;
    fs::create_directory(root);
    if(!write(note,"new\n") || !waitFor(root,[](const auto& s){return containsText(s,"new\n");})) return 11;
    std::printf("Root replacement %.0f ms, rename-away %.0f ms, restored name %.0f ms, deletion %.0f ms, absent-at-start then created %.0f ms\n",
                replaceTime,missingTime,recreateTime,removeTime,elapsed(start));
    stopVaultIndex();
    return 0;
}
int panelTest(const fs::path& root,const fs::path& data,const fs::path& hub) {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 31;
    rootFolder=root.wstring(); sessionPath=data/L"session.bin";
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW bar{}; bar.hInstance=instance; bar.lpszClassName=L"NativeNotesToolbar"; bar.lpfnWndProc=toolbarProc; RegisterClassW(&bar);
    WNDCLASSW wc{}; wc.hInstance=instance; wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc; RegisterClassW(&wc);
    struct WindowFixture {
        HWND owner{};
        ~WindowFixture(){ if(owner && IsWindow(owner)) DestroyWindow(owner); }
    } fixture{CreateWindowExW(0,wc.lpszClassName,L"Vault stress fixture",WS_OVERLAPPEDWINDOW,0,0,1060,760,nullptr,nullptr,instance,nullptr)};
    auto owner=fixture.owner;
    if(!owner || !loadFile(hub.wstring()) || !waitFor(root,[](const auto& s){return s.notes==1001;})) return 32;
    auto start=Clock::now();
    selectRightPanel(owner,RightPanelTab::Backlinks);
    const auto panelTime=elapsed(start);
    auto panel=GetDlgItem(owner,ID_BACKLINK_LIST);
    auto count=SendMessageW(panel,LB_GETCOUNT,0,0);
    if(count<=0 || static_cast<size_t>(count)<=backlinkDisplayLimit) return 33;
    wchar_t notice[256]{};
    SendMessageW(panel,LB_GETTEXT,count-1,reinterpret_cast<LPARAM>(notice));
    if(wikiUiText(IDS_BACKLINK_LIMIT)!=notice) return 34;
    start=Clock::now();
    localGraphDepth=2;
    selectRightPanel(owner,RightPanelTab::Graph);
    if(displayedLocalGraph().nodes.size()!=graphDisplayNodeLimit || !displayedLocalGraph().truncated) return 35;
    const auto graphPanelTime=elapsed(start);
    std::printf("Hidden app panels: backlink open %.1f ms (%lld list rows incl. headings/notice), graph open %.1f ms (depth2, %zu nodes; limit notice); working set %.2f MiB\n",
        panelTime,static_cast<long long>(count),graphPanelTime,displayedLocalGraph().nodes.size(),workingSet());
    return 0;
}
int linkTest(const fs::path& base,const fs::path& data) {
    constexpr int sources=1000,missingPerNote=32,linkedPerNote=12,hubLinks=6;
    auto root=base/L"links",targets=root/L"targets";
    fs::create_directories(targets);
    auto hub=targets/L"Hub.md";
    if(!write(hub,"# Hub\n")) return 20;
    for(int i=0;i<sources;++i) {
        auto name=std::to_string(i);
        std::string body="# Benchmark "+name+"\n";
        for(int j=0;j<missingPerNote;++j) body+="[[Missing_"+name+"_"+std::to_string(j)+"]]\n";
        for(int j=1;j<=linkedPerNote;++j) body+="[[Note"+std::to_string((i+j)%sources)+"]]\n";
        for(int j=0;j<hubLinks;++j) body+="[[Hub#heading|label]] line "+std::to_string(j)+"\n";
        if(!write(root/(L"Note"+std::to_wstring(i)+L".md"),body)) return 21;
    }
    const auto before=workingSet();
    auto start=Clock::now();
    startVaultIndex(root.wstring(),false,data,nullptr);
    auto index=waitFor(root,[&](const auto& s){return s.notes==sources+1;});
    if(!index) return 22;
    const auto indexTime=elapsed(start),indexMemory=workingSet();
    bool truncated=false;
    start=Clock::now();
    // This query used to repeat a complete vault scan for every unresolved
    // bare filename. No actual backlinks are present for NoteMissing.
    auto absent=noteBacklinks(*index,root/L"NoteMissing.md",&truncated);
    if(!absent.empty() || truncated) return 23;
    const auto missingTime=elapsed(start);
    start=Clock::now();
    auto backlinks=noteBacklinks(*index,hub,&truncated);
    if(!truncated || backlinks.size()!=backlinkDisplayLimit) return 24;
    for(size_t i=1;i<backlinks.size();++i) {
        auto order=_wcsicmp(backlinks[i-1].path.c_str(),backlinks[i].path.c_str());
        if(order>0 || (order==0 && backlinks[i-1].line>=backlinks[i].line)) return 25;
    }
    const auto backlinkTime=elapsed(start),backlinkMemory=workingSet();
    LocalGraphCatalog catalog;
    start=Clock::now();
    if(!catalog.update(index,root.wstring(),{})) return 26;
    const auto catalogTime=elapsed(start),catalogMemory=workingSet();
    start=Clock::now();
    auto graph=catalog.neighborhood(graphNoteKey(hub),2);
    if(!graph.truncated || graph.nodes.size()!=graphDisplayNodeLimit ||
       graph.edges.size()>graphDisplayEdgeLimit || graph.nodes.empty() ||
       graph.nodes.front().path!=hub || graph.nodes.front().incoming!=sources) return 27;
    const auto neighborhoodTime=elapsed(start);
    // Model/layout only: no window screenshots, input or desktop control.
    start=Clock::now();
    auto world=radialGraphLayout(graph);
    HDC dc=CreateCompatibleDC(nullptr);
    if(!dc) return 28;
    auto layout=layoutLocalGraph(dc,{0,0,480,640},graph,world,graphMinimumZoom,0,0,nullptr,nullptr);
    DeleteDC(dc);
    if(layout.nodes.size()!=graph.nodes.size() || layout.edges.size()!=graph.edges.size()) return 29;
    const auto layoutTime=elapsed(start),finalMemory=workingSet();
    std::printf("Link fixture %d notes, %d links; index %.1f ms; absent backlinks %.1f ms; %zu/%d backlinks %.1f ms; graph catalog %.1f ms; depth2 %zu nodes %zu edges (limited) %.1f ms; layout %.1f ms\n",
        sources+1,sources*(missingPerNote+linkedPerNote+hubLinks),indexTime,missingTime,backlinks.size(),sources*hubLinks,
        backlinkTime,catalogTime,graph.nodes.size(),graph.edges.size(),neighborhoodTime,layoutTime);
    std::printf("Working set MiB baseline %.2f index %.2f backlinks %.2f graph catalog %.2f layout %.2f\n",
        before,indexMemory,backlinkMemory,catalogMemory,finalMemory);
    // The catalog reuses the same snapshot without rebuilding.
    if(catalog.update(index,root.wstring(),{})) return 30;
    // Release the standalone benchmark catalog before timing the actual
    // hidden app panel flow, to avoid retaining two large graph catalogs.
    catalog.clear(); graph={}; world={}; layout={};
    backlinks.clear(); backlinks.shrink_to_fit(); index.reset();
    stopVaultIndex();
    return panelTest(root,data,hub);
}
}
int main() {
    const auto base=fs::temp_directory_path()/(L"NativeNotes-stage20-vault-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!fs::create_directory(base)) return 1;
    Fixture fixture{base};
    try {
        auto data=base/L"data";
        fs::create_directory(data);
        if(auto code=watchTest(base,data)) return code;
        if(auto code=linkTest(base,data)) return code;
    } catch(const std::exception& e) {
        std::printf("Fixture failed: %s\n",e.what()); return 90;
    }
    return 0;
}
