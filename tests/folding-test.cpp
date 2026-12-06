#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "Folding.h"

int main() {
    auto levels=markdownFoldLevels({"# Parent","body","## Child","```python","# not a heading","```","child body","# Next"});
    if(levels.size()!=8 || !levels[0].header || levels[0].level!=0 ||
       !levels[2].header || levels[2].level!=1 || levels[4].header ||
       levels[4].level!=2 || !levels[7].header || levels[7].level!=0) return 1;
    levels=markdownFoldLevels({"# Parent","~~~","## not heading","~~~","## Child","```","# still code"});
    if(levels[2].header || !levels[4].header || levels[6].header) return 2;
    if(!LoadLibraryW(L"Scintilla.dll")) return 3;
    WNDCLASSW wc{}; wc.hInstance=GetModuleHandleW(nullptr); wc.lpszClassName=L"NativeNotesWindow"; wc.lpfnWndProc=windowProc;
    RegisterClassW(&wc);
    HWND window=CreateWindowExW(0,wc.lpszClassName,L"fold test",WS_OVERLAPPEDWINDOW,0,0,800,600,nullptr,nullptr,wc.hInstance,nullptr);
    if(!window || documents.empty()) return 4;
    HWND first=documents[0].edit;
    if(sci(first,SCI_MARKERSYMBOLDEFINED,SC_MARKNUM_FOLDERSUB)!=SC_MARK_EMPTY ||
       sci(first,SCI_MARKERSYMBOLDEFINED,SC_MARKNUM_FOLDERTAIL)!=SC_MARK_EMPTY ||
       sci(first,SCI_MARKERSYMBOLDEFINED,SC_MARKNUM_FOLDERMIDTAIL)!=SC_MARK_EMPTY ||
       sci(first,SCI_MARKERSYMBOLDEFINED,SC_MARKNUM_FOLDEROPEN)!=SC_MARK_ARROWDOWN ||
       sci(first,SCI_MARKERSYMBOLDEFINED,SC_MARKNUM_FOLDER)!=SC_MARK_ARROW) return 14;
    const char* sample="# Parent\nbody\n## Child\n```python\n# not heading\n```\nchild body\n# Next\n";
    sci(first,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(sample));
    if(!(sci(first,SCI_GETFOLDLEVEL,0)&SC_FOLDLEVELHEADERFLAG) ||
       !(sci(first,SCI_GETFOLDLEVEL,2)&SC_FOLDLEVELHEADERFLAG) ||
       (sci(first,SCI_GETFOLDLEVEL,4)&SC_FOLDLEVELHEADERFLAG)) return 5;
    selectDocument(0); foldActiveDocument(ID_FOLD_ALL);
    if(sci(first,SCI_GETFOLDEXPANDED,0)) return 6;
    foldActiveDocument(ID_UNFOLD_ALL);
    if(!sci(first,SCI_GETFOLDEXPANDED,0)) return 7;
    sci(first,SCI_GOTOLINE,2);
    foldActiveDocument(ID_FOLD_CURRENT);
    if(sci(first,SCI_GETFOLDEXPANDED,2)) return 8;
    newDocument(L"second.md");
    selectDocument(0);
    if(sci(first,SCI_GETFOLDEXPANDED,2)) return 9;
    foldActiveDocument(ID_UNFOLD_CURRENT);
    if(!sci(first,SCI_GETFOLDEXPANDED,2)) return 10;
    HMODULE lexilla=LoadLibraryW(L"lexilla.dll");
    createLexer=lexilla?reinterpret_cast<CreateLexerFn>(GetProcAddress(lexilla,"CreateLexer")):nullptr;
    if(!createLexer) return 11;
    newDocument(L"code.cpp");
    HWND code=documents.back().edit;
    sci(code,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("int main() {\n  return 0;\n}\n"));
    sci(code,SCI_COLOURISE,0,-1);
    if(!(sci(code,SCI_GETFOLDLEVEL,0)&SC_FOLDLEVELHEADERFLAG)) return 12;
    foldActiveDocument(ID_FOLD_ALL);
    if(sci(code,SCI_GETFOLDEXPANDED,0)) return 13;
    DestroyWindow(window);
    return 0;
}
