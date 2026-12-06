#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "LocalGraphPanel.h"
#include "VaultIndex.h"
#include <psapi.h>
#include <cstdio>

namespace {
namespace fs=std::filesystem;

void pumpMessages() {
    MSG message{};
    while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE))
        if(message.message!=WM_QUIT) DispatchMessageW(&message);
    GdiFlush();
}

bool reportUsage(const char* stage) {
    pumpMessages();
    PROCESS_MEMORY_COUNTERS_EX memory{};
    memory.cb=sizeof(memory);
    const auto process=GetCurrentProcess();
    if(!GetProcessMemoryInfo(process,reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory),sizeof(memory))) return false;
    constexpr double mib=1024.0*1024.0;
    std::printf("%s: private=%.3f MiB, working set=%.3f MiB, GDI=%lu, USER=%lu\n",
        stage,static_cast<double>(memory.PrivateUsage)/mib,static_cast<double>(memory.WorkingSetSize)/mib,
        GetGuiResources(process,GR_GDIOBJECTS),GetGuiResources(process,GR_USEROBJECTS));
    return memory.PrivateUsage>0 && memory.WorkingSetSize>0;
}

bool waitForIndex() {
    const auto deadline=GetTickCount64()+6000;
    do {
        pumpMessages();
        const auto index=currentVaultIndex();
        if(index && index->notes==10 && index->files.size()==10) return true;
        Sleep(15);
    } while(GetTickCount64()<deadline);
    return false;
}
}

int main() {
    // All notes and app state are generated in a fresh temporary workspace.
    const auto base=fs::temp_directory_path()/
        (L"NativeNotes-stage21-memory-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!fs::create_directory(base)) return 1;
    struct Cleanup {
        fs::path base; HWND window{}; ULONG_PTR graphics{};
        ~Cleanup() {
            if(IsWindow(window)) DestroyWindow(window);
            if(graphics) Gdiplus::GdiplusShutdown(graphics);
            std::error_code error; fs::remove_all(base,error);
        }
    } cleanup{base};
    const auto vault=base/L"notes",state=base/L"data";
    if(!fs::create_directory(vault) || !fs::create_directory(state)) return 2;
    std::vector<fs::path> notes;
    uintmax_t fixtureBytes=0;
    for(int i=1;i<=10;++i) {
        const auto number=std::to_string(i);
        const auto path=vault/(L"Note"+std::to_wstring(i)+L".md");
        std::string text="# Note "+number+"\n\n";
        if(i<10) text+="Related: [[Note10]]\n\n";
        else for(int j=1;j<10;++j) text+="[[Note"+std::to_string(j)+"]] ";
        text+="\n#fixture\n\n";
        for(int j=0;j<8;++j)
            text+="## Section "+std::to_string(j+1)+"\n\n"
                "- [x] **Task completed**\n- [ ] A pending task\n\n"
                "> A quote with `inline code`\n\n"
                "| Name | Value |\n|---|---|\n| sample | 42 |\n\n"
                "```python\nprint('NativeNotes fixture')\n```\n\n";
        std::ofstream file(path,std::ios::binary);
        file.write(text.data(),static_cast<std::streamsize>(text.size()));
        file.close();
        if(!file) return 3;
        fixtureBytes+=text.size();
        notes.push_back(path);
    }
    sessionPath=state/L"session.bin";
    rootFolder=vault.wstring();
    loadSettings();
    Gdiplus::GdiplusStartupInput graphicsInput;
    if(Gdiplus::GdiplusStartup(&cleanup.graphics,&graphicsInput,nullptr)!=Gdiplus::Ok) return 4;
    graphicsToken=cleanup.graphics;
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 5;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(!lexillaLibrary) return 5;
    createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer"));
    if(!createLexer) return 5;
    INITCOMMONCONTROLSEX cc{sizeof(cc),ICC_WIN95_CLASSES};
    if(!InitCommonControlsEx(&cc)) return 5;
    const auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW toolbarClass{};
    toolbarClass.hInstance=instance; toolbarClass.lpfnWndProc=toolbarProc; toolbarClass.lpszClassName=L"NativeNotesToolbar";
    if(!RegisterClassW(&toolbarClass)) return 6;
    WNDCLASSW mainClass{};
    mainClass.hInstance=instance; mainClass.lpfnWndProc=windowProc; mainClass.lpszClassName=L"NativeNotesWindow";
    if(!RegisterClassW(&mainClass)) return 6;
    HMENU menu=CreateMenu(),view=CreatePopupMenu();
    for(int i=0;i<3;++i) AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(CreatePopupMenu()),L"");
    appendRightPanelMenu(view);
    AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(view),L"View");
    const auto window=CreateWindowExW(0,mainClass.lpszClassName,L"Memory regression",
        WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,0,0,1100,750,nullptr,menu,instance,nullptr);
    cleanup.window=window;
    if(!window) { DestroyMenu(menu); return 7; }
    applyWindowIcon();
    if(!waitForIndex() || documents.size()!=1 || !documents[0].path.empty() || rightPanelOpen) return 8;
    std::printf("Vault: 10 generated Markdown fixtures, %llu bytes; startup includes completed initial index\n",
        static_cast<unsigned long long>(fixtureBytes));
    if(!reportUsage("Startup (one untitled tab)")) return 9;
    for(const auto& path:notes) if(!loadFile(path.wstring(),true)) return 10;
    closeDocument(0); // Remove the blank tab; retain precisely the ten fixture notes.
    pumpMessages();
    if(documents.size()!=10 || active<0 || documents[active].path!=notes.back().wstring()) return 11;
    for(size_t i=0;i<notes.size();++i)
        if(documents[i].path!=notes[i].wstring() || sci(documents[i].edit,SCI_GETLENGTH)<=0) return 11;
    if(!reportUsage("Ten notes (edit mode)")) return 12;
    SendMessageW(window,WM_COMMAND,MAKEWPARAM(ID_VIEW_GRAPH,1),0);
    pumpMessages();
    const auto graphWindow=localGraphWindow();
    const auto& graph=displayedLocalGraph();
    if(!rightPanelOpen || rightPanelTab!=RightPanelTab::Graph ||
       !IsWindow(graphWindow) || !(GetWindowLongPtrW(graphWindow,GWL_STYLE)&WS_VISIBLE) ||
       graph.nodes.size()!=10 || graph.edges.size()!=9 || graph.nodes.front().path!=notes.back()) return 13;
    for(const auto& node:graph.nodes) if(node.missing) return 13;
    if(displayedGraphGeometry().nodes.size()!=10) return 13;
    if(!reportUsage("Ten notes + local graph (10 nodes, 9 edges)")) return 14;
    return 0;
}
