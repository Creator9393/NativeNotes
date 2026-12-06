#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "NoteLinks.h"
#include "WikiLink.h"
#include "LocalGraphModel.h"
#include "VaultIndexCache.h"
#include "MarkdownPreviewInternal.h"
#include "PreviewRecovery.h"
#include <functional>

namespace fs=std::filesystem;
namespace {
bool waitFor(const std::function<bool()>& done) {
    auto until=GetTickCount64()+6000;
    while(GetTickCount64()<until) {
        MSG message{};
        while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE))
            if(message.message!=WM_QUIT) DispatchMessageW(&message);
        if(done()) return true;
        Sleep(10);
    }
    return done();
}
void write(const fs::path& path,const std::wstring& content) { std::ofstream(path,std::ios::binary)<<utf8(content); }
bool directed(const LocalGraph& graph,size_t from,size_t to) {
    for(const auto& edge:graph.edges)
        if((edge.first==from && edge.second==to && edge.firstToSecond) ||
           (edge.first==to && edge.second==from && edge.secondToFirst)) return true;
    return false;
}
size_t nodeAt(const LocalGraph& graph,const fs::path& path) {
    for(size_t i=0;i<graph.nodes.size();++i) if(graph.nodes[i].path==path) return i;
    return graph.nodes.size();
}
bool legacyLinkCache(const fs::path& base,const fs::path& recipe,const std::wstring& body) {
    VaultIndexSnapshot snapshot; snapshot.root=recipe.parent_path().wstring();
    auto file=std::make_shared<IndexedVaultFile>();
    file->path=recipe; file->text=utf8(body); file->size=file->text.size(); file->searchable=true;
    file->links={L"Stale metadata"};
    snapshot.files.emplace(graphNoteKey(recipe),file);
    auto path=base/L"legacy-cache.bin";
    saveVaultIndexCache(path,snapshot);
    std::ifstream input(path,std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(input)),{}); input.close();
    if(bytes.size()<12) return false;
    // Version 4 had the same bounded binary layout, but older link metadata.
    uint32_t version=0x34584956; memcpy(bytes.data(),&version,sizeof(version));
    uint64_t hash=14695981039346656037ull;
    for(size_t i=0;i<bytes.size()-sizeof(hash);++i) hash=(hash^static_cast<unsigned char>(bytes[i]))*1099511628211ull;
    memcpy(bytes.data()+bytes.size()-sizeof(hash),&hash,sizeof(hash));
    std::ofstream(path,std::ios::binary|std::ios::trunc).write(bytes.data(),bytes.size());
    VaultIndexSnapshot restored; restored.root=snapshot.root;
    loadVaultIndexCache(path,restored);
    return restored.files.size()==1 && restored.files.begin()->second->text==file->text &&
           restored.files.begin()->second->links==std::vector<std::wstring>{L"오늘 할 일"};
}
bool referenceParser() {
    for(auto spelling:{L"오늘 할 일",L"오늘 할 일#오후",L"오늘 할 일^id",L"오늘 할 일|별칭",
                       L"오늘 할 일#오후|별칭",L"오늘 할 일^id|별칭",L"오늘 할 일#^id|별칭"}) {
        if(parseWikiTarget(spelling).note!=L"오늘 할 일" || noteTargetFile(spelling)!=fs::path(L"오늘 할 일.md")) return false;
    }
    auto heading=parseWikiTarget(L" 오늘 할 일 # 오후 |별칭");
    auto block=parseWikiTarget(L"오늘 할 일#^id|별칭");
    auto local=parseWikiTarget(L"^id");
    if(heading.heading!=L"오후" || !heading.block.empty() || block.block!=L"id" || !block.heading.empty() ||
       !local.note.empty() || local.block!=L"id" || !noteTargetFile(L"^id").empty()) return false;
    const std::string contexts="> [[Quote]]\r\n>> [!tip] [[Callout]]\r\n"
        "> \x60\x60\x60md\r\n> [[QuotedCode]]\r\n> \x60\x60\x60\r\n"
        "After [[Following]]\r\n\r\n    [[IndentedCode]]\r\n"
        "\x60\x60 inside [[InlineCode]] \x60 \x60\x60 [[Real]]\r\n"
        "> ~~~\r\n> [[UnclosedQuoteCode]]\r"
        "Outside [[AfterUnclosedQuote]]\r"
        "~~~md\n[[Fenced]]\n> [[CodeQuote]]\n~~~\n"
        "![[Embed]] [[ incomplete [[Last]]\n";
    return markdownDocumentLinks(contexts)==std::vector<std::wstring>{
        L"Quote",L"Callout",L"Following",L"Real",L"AfterUnclosedQuote",L"Last"};
}
}
int main() {
    if(!referenceParser()) return 1;
    if(!LoadLibraryW(L"Scintilla.dll")) return 2;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(lexillaLibrary) createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer"));
    auto base=fs::temp_directory_path()/(L"NativeNotes-reference-"+std::to_wstring(GetCurrentProcessId()));
    auto root=base/L"notes";
    if(!fs::create_directories(root)) return 3;
    struct Cleanup { fs::path path; ~Cleanup(){std::error_code ec; fs::remove_all(path,ec);} } cleanup{base};
    rootFolder=root.wstring(); sessionPath=base/L"session.bin";
    const auto today=root/L"오늘 할 일.md",travel=root/L"여행 계획.md",recipe=root/L"레시피 - 김치볶음밥.md",source=root/L"Links.md";
    const std::wstring travelText=L"# 여행 계획\r\n\r\n> 출발 전에 [[오늘 할 일]]에서 숙소 예약 확인하기\r\n"
        L">> [!tip] [[오늘 할 일^id]]\r\n";
    const std::wstring recipeText=L"# 레시피\n> 인용문\n\n장보기는 [[오늘 할 일]]에 추가해 두기.\n"
        L"~~~md\n[[가짜]]\n~~~\n`[[가짜]]`\n";
    write(travel,travelText); write(recipe,recipeText);
    std::wstring target=L"# 오늘 할 일\n[[여행 계획]] [[레시피 - 김치볶음밥]]\n"
        L"```md\n동일한 코드 ^id\n```\n앞선 다른 블록 ^id-longer\n";
    for(int i=0;i<84;++i) target+=L"스크롤 위치를 확인하는 문단입니다.\n";
    target+=L"\n## 오후\n";
    auto blockOffset=utf8(target).size();
    target+=L"**선택할 블록** 내용 ^id\n\n끝 문단\n";
    write(today,target);
    write(source,L"[[오늘 할 일]]\n[[오늘 할 일#오후]]\n[[오늘 할 일^id]]\n[[오늘 할 일|별칭]]\n"
        L"[[오늘 할 일#오후|제목 별칭]]\n[[오늘 할 일^id|블록으로]]\n[[오늘 할 일#^id|표준 블록]]\n"
        L"[[새 노트^id|새 노트 별칭]]\n[[새 노트#제목]]\n[[새 노트]]\n");
    if(!legacyLinkCache(base,recipe,recipeText)) return 4;
    auto instance=GetModuleHandleW(nullptr);
    WNDCLASSW toolbarClass{}; toolbarClass.hInstance=instance; toolbarClass.lpszClassName=L"NativeNotesToolbar";
    toolbarClass.lpfnWndProc=toolbarProc; RegisterClassW(&toolbarClass);
    WNDCLASSW windowClass{}; windowClass.hInstance=instance; windowClass.lpszClassName=L"NativeNotesWindow";
    windowClass.lpfnWndProc=windowProc; RegisterClassW(&windowClass);
    HWND h=CreateWindowExW(0,windowClass.lpszClassName,L"Wiki reference test",WS_OVERLAPPEDWINDOW,0,0,900,650,nullptr,nullptr,instance,nullptr);
    struct WindowCleanup { HWND handle; ~WindowCleanup(){if(IsWindow(handle)) DestroyWindow(handle);} } windowCleanup{h};
    if(!h || !waitFor([]{auto index=currentVaultIndex(); return index && index->notes==4;})) return 5;
    auto index=currentVaultIndex();
    if(index->files.at(graphNoteKey(travel))->links!=std::vector<std::wstring>{L"오늘 할 일",L"오늘 할 일^id"} ||
       index->files.at(graphNoteKey(recipe))->links!=std::vector<std::wstring>{L"오늘 할 일"}) return 6;
    auto backlinks=noteBacklinks(*index,today);
    if(backlinks.size()!=10 || std::none_of(backlinks.begin(),backlinks.end(),[&](const auto& row) {
           return row.path==travel && row.line==2 && row.snippet.find(L"출발 전에 오늘 할 일")!=std::wstring::npos;
       }) || std::none_of(backlinks.begin(),backlinks.end(),[&](const auto& row) {
           return row.path==recipe && row.line==3 && row.snippet.find(L"장보기는 오늘 할 일")!=std::wstring::npos;
       })) return 7;
    LocalGraphCatalog catalog; catalog.update(index,root.wstring(),{});
    auto graph=catalog.neighborhood(graphNoteKey(today),1);
    for(auto path:{travel,recipe}) {
        auto node=nodeAt(graph,path);
        if(node>=graph.nodes.size() || !directed(graph,0,node) || !directed(graph,node,0)) return 8;
    }
    graph=catalog.neighborhood(graphNoteKey(source),1);
    if(graph.nodes.size()!=3 || graph.nodes[0].outgoing!=2 ||
       std::count_if(graph.nodes.begin(),graph.nodes.end(),[](const auto& item){return item.missing && item.missingTarget==L"새 노트";})!=1) return 9;
    if(!loadFile(source.wstring())) return 10;
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    if(!readMode || previewActions.size()!=10) return 11;
    for(size_t i=0;i<7;++i) {
        auto& action=previewActions[i];
        if(!action.wiki || !action.internal || action.broken || action.url!=today.wstring()) return 12;
        const bool heading=i==1 || i==4,block=i==2 || i==5 || i==6;
        if(action.heading!=(heading?L"오후":L"") || action.block!=(block?L"id":L"")) return 13;
    }
    for(size_t i=7;i<10;++i) if(!previewActions[i].broken || previewActions[i].url!=L"새 노트") return 14;
    auto action=previewActions[5];
    POINTL clicked{};
    SendMessageW(preview,EM_POSFROMCHAR,reinterpret_cast<WPARAM>(&clicked),action.range.cpMin);
    SendMessageW(preview,WM_LBUTTONUP,0,MAKELPARAM(clicked.x+2,clicked.y+2));
    if(documents[active].path!=today.wstring() || !readMode ||
       sci(documents[active].edit,SCI_GETCURRENTPOS)!=static_cast<LRESULT>(blockOffset)) return 15;
    auto position=previewBlockPosition(L"id");
    auto literal=findPreviewText(preview,L"동일한 코드 ^id",0);
    auto expected=findPreviewText(preview,L"선택할 블록 내용 ^id",0);
    if(literal.cpMin<0 || expected.cpMin<=literal.cpMin || position!=expected.cpMax-3) {
        std::printf("block anchor positions: code=%ld expected=%ld/%ld actual=%ld\n",literal.cpMin,expected.cpMin,expected.cpMax,position);
        return 16;
    }
    POINT scroll{}; SendMessageW(preview,EM_GETSCROLLPOS,0,reinterpret_cast<LPARAM>(&scroll));
    if(scroll.y<=0) return 17;
    SendMessageW(h,WM_COMMAND,ID_READ,0);
    if(readMode || !jumpToNoteBlock(L"id") || jumpToNoteBlock(L"absent") ||
       sci(documents[active].edit,SCI_GETCURRENTPOS)!=static_cast<LRESULT>(blockOffset)) return 18;
    auto created=createMissingLinkNote(root,L"새 노트^id|별칭");
    if(created!=root/L"새 노트.md" || !fs::is_regular_file(created) || fs::exists(root/L"새 노트^id.md")) return 19;
    write(created,L"기존 내용");
    if(!createMissingLinkNote(root,L"새 노트#제목|다른 별칭").empty()) return 20;
    std::ifstream saved(created,std::ios::binary);
    if(std::string((std::istreambuf_iterator<char>(saved)),{})!=utf8(L"기존 내용")) return 21;
    std::puts("Shared wiki target resolution, quote and code index metadata, legacy cache, reciprocal graph, block click/jump and non-overwrite creation passed");
    return 0;
}
