#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "ContextMenus.h"

static bool hasItem(HMENU menu,const wchar_t* label) {
    for(int index=0;index<GetMenuItemCount(menu);++index) {
        wchar_t text[128]{};
        GetMenuStringW(menu,index,text,128,MF_BYPOSITION);
        if(wcscmp(text,label)==0) return true;
    }
    return false;
}

int main() {
    auto root=std::filesystem::temp_directory_path()/(L"NativeNotes-empty-menu-test-"+std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directory(root);
    rootFolder=root.wstring();
    HMENU menu=buildEmptyTreeContextMenu();
    bool items=hasItem(menu,L"새 노트") && hasItem(menu,L"새 폴더") &&
        hasItem(menu,L"탐색기에서 보관함 폴더 열기") && hasItem(menu,L"새로고침\tF5");
    DestroyMenu(menu);
    if(!items) return 1;
    auto note1=createRootNoteFile(),note2=createRootNoteFile();
    auto folder1=createRootSubfolder(),folder2=createRootSubfolder();
    if(note1.empty() || note2.empty() || note1==note2 || folder1.empty() || folder2.empty() || folder1==folder2) return 2;
    if(std::filesystem::path(note1).parent_path()!=root || std::filesystem::path(note2).parent_path()!=root) return 3;
    if(std::filesystem::path(folder1).parent_path()!=root || std::filesystem::path(folder2).parent_path()!=root) return 4;
    if(!std::filesystem::is_regular_file(note1) || !std::filesystem::is_regular_file(note2) ||
       !std::filesystem::is_directory(folder1) || !std::filesystem::is_directory(folder2)) return 5;
    std::filesystem::remove(note1); std::filesystem::remove(note2);
    std::filesystem::remove(folder1); std::filesystem::remove(folder2);
    std::filesystem::remove(root);
    return 0;
}
