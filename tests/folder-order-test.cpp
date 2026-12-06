#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include <cstdio>

int main() {
    std::vector<FolderEntry> entries={
        {L"z.txt",false},{L"Beta",true},{L"a.md",false},{L"alpha",true},
        {L"A.txt",false},{L"delta",true}
    };
    sortFolderEntries(entries);
    const wchar_t* expected[]={L"alpha",L"Beta",L"delta",L"a.md",L"A.txt",L"z.txt"};
    for(size_t i=0;i<entries.size();++i)
        if(entries[i].first.filename()!=expected[i]) return static_cast<int>(i+1);
    std::puts("folder-first ordering passed");
    return 0;
}
