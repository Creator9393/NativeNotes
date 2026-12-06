#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "ContextMenus.h"
#include <fstream>

static bool hasItem(HMENU menu,const wchar_t* label) {
    for(int i=0;i<GetMenuItemCount(menu);++i) {
        wchar_t text[128]{};
        GetMenuStringW(menu,i,text,128,MF_BYPOSITION);
        if(wcsstr(text,label)) return true;
    }
    return false;
}

int main() {
    HMENU folder=buildTreeContextMenu(true);
    if(!hasItem(folder,L"탐색기에서 폴더 열기") || hasItem(folder,L"삭제")) return 1;
    DestroyMenu(folder);
    HMENU file=buildTreeContextMenu(false);
    if(!hasItem(file,L"새 탭에서 열기") || !hasItem(file,L"이름 변경") || !hasItem(file,L"다른 폴더로 이동") || !hasItem(file,L"영구 삭제")) return 2;
    DestroyMenu(file);
    HMENU editor=buildEditorContextMenu();
    if(!hasItem(editor,L"잘라내기") || !hasItem(editor,L"선택 내용 찾기") || !hasItem(editor,L"맞춤법")) return 3;
    bool spellDisabled=false;
    for(int i=0;i<GetMenuItemCount(editor);++i) {
        wchar_t text[128]{}; GetMenuStringW(editor,i,text,128,MF_BYPOSITION);
        if(wcsstr(text,L"맞춤법")) spellDisabled=(GetMenuState(editor,i,MF_BYPOSITION)&MF_GRAYED)!=0;
    }
    if(!spellDisabled) return 4;
    DestroyMenu(editor);
    HMENU reading=buildPreviewContextMenu(true);
    if(!hasItem(reading,L"링크 열기") || !hasItem(reading,L"링크 주소 복사") || !hasItem(reading,L"모두 선택")) return 5;
    DestroyMenu(reading);
    auto base=std::filesystem::temp_directory_path()/(L"NativeNotes-context-menu-test-"+std::to_wstring(GetCurrentProcessId()));
    auto source=base/L"source", target=base/L"target";
    std::filesystem::create_directories(source);
    std::filesystem::create_directories(target);
    auto old=source/L"note.md", moved=target/L"note.md";
    { std::ofstream out(old,std::ios::binary); out<<"note"; }
    if(!moveTreeFileToFolder(old.wstring(),target.wstring()) || !std::filesystem::exists(moved) || std::filesystem::exists(old)) return 6;
    std::filesystem::remove(moved);
    std::filesystem::remove(source);
    std::filesystem::remove(target);
    std::filesystem::remove(base);
    return 0;
}
