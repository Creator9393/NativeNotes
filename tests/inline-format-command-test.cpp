#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "ContextMenus.h"
#include "MarkdownPreviewInternal.h"
#include "PreviewCodeAppearance.h"
#include "PreviewImages.h"
#include "../resources/FormatStrings.h"
#include <cstdio>

namespace {
std::string contents(HWND edit) {
    const auto size=static_cast<size_t>(sci(edit,SCI_GETLENGTH));
    std::string text(size+1,'\0');
    sci(edit,SCI_GETTEXT,size+1,reinterpret_cast<LPARAM>(text.data()));
    text.resize(size);
    return text;
}
bool menuLabel(HMENU menu,int id,UINT resource) {
    wchar_t label[128]{};
    const auto expected=wikiUiText(resource);
    return !expected.empty() && GetMenuStringW(menu,id,label,128,MF_BYCOMMAND)>0 && label==expected;
}
bool readerFormat(const wchar_t* label,DWORD wanted,DWORD forbidden=0) {
    FINDTEXTEXW find{{0,-1},const_cast<wchar_t*>(label),{-1,-1}};
    if(SendMessageW(preview,EM_FINDTEXTEXW,FR_DOWN,reinterpret_cast<LPARAM>(&find))<0) return false;
    SendMessageW(preview,EM_EXSETSEL,0,reinterpret_cast<LPARAM>(&find.chrgText));
    CHARFORMAT2W format{}; format.cbSize=sizeof(format);
    SendMessageW(preview,EM_GETCHARFORMAT,SCF_SELECTION,reinterpret_cast<LPARAM>(&format));
    return (format.dwEffects&wanted)==wanted && !(format.dwEffects&forbidden);
}
struct Cleanup {
    HWND edit{},reader{};
    std::filesystem::path folder;
    ~Cleanup() {
        if(reader) {
            clearPreviewImages(reader); clearPreviewInlineCodes(reader);
            DestroyWindow(reader);
        }
        if(edit) DestroyWindow(edit);
        stopPreviewImages(); documents.clear(); active=-1;
        std::error_code ec;
        if(!folder.empty()) std::filesystem::remove_all(folder,ec);
    }
};
}
int main() {
    if(!LoadLibraryW(L"Scintilla.dll") || !LoadLibraryW(L"Msftedit.dll")) return 1;
    lexillaLibrary=LoadLibraryW(L"lexilla.dll");
    if(!lexillaLibrary || !(createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexillaLibrary,"CreateLexer")))) return 1;
    auto instance=GetModuleHandleW(nullptr);
    const auto folder=std::filesystem::temp_directory_path()/(L"NativeNotes-inline-format-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    if(!std::filesystem::create_directory(folder)) return 2;
    sessionPath=folder/L"session.bin"; rootFolder.clear();
    auto edit=CreateWindowExW(WS_EX_NOACTIVATE,L"Scintilla",L"",WS_POPUP,-16000,-16000,500,300,nullptr,nullptr,instance,nullptr);
    preview=CreateWindowExW(WS_EX_NOACTIVATE,L"RICHEDIT50W",L"",WS_POPUP|ES_MULTILINE|ES_READONLY,
                            -16000,-16000,500,300,nullptr,nullptr,instance,nullptr);
    Cleanup cleanup{edit,preview,folder};
    if(!edit || !preview) return 2;
    sci(edit,SCI_SETCODEPAGE,SC_CP_UTF8);
    documents.push_back({edit,(folder/L"Inline-format-test.md").wstring(),false,false}); active=0;
    const auto menu=buildEditorContextMenu();
    const bool labels=menuLabel(menu,ID_ITALIC,IDS_FORMAT_ITALIC) &&
        menuLabel(menu,ID_STRIKE,IDS_FORMAT_STRIKE) && menuLabel(menu,ID_INLINE_CODE,IDS_FORMAT_INLINE_CODE);
    DestroyMenu(menu);
    if(!labels) return 3;
    struct Case { int command; const char* expected; };
    for(const auto& item:{Case{ID_ITALIC,"- _alpha_\n> _beta_"},
                         Case{ID_STRIKE,"- ~~alpha~~\n> ~~beta~~"},
                         Case{ID_INLINE_CODE,"- `alpha`\n> `beta`"}}) {
        sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("- alpha\n> beta"));
        sci(edit,SCI_SETSEL,0,sci(edit,SCI_GETLENGTH));
        handleCommand(nullptr,item.command,0);
        if(contents(edit)!=item.expected) {
            std::printf("command %d produced %s\n",item.command,contents(edit).c_str()); return 4;
        }
        readMode=true;
        handleCommand(nullptr,item.command,0);
        readMode=false;
        if(contents(edit)!=item.expected) return 5;
    }
    // The real editor retains Lexilla's inline syntax styles.
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>("_italic_ ~~strike~~"));
    configureDocumentLexer(edit,documents[0].path);
    themeEditor(edit,false);
    if(sci(edit,SCI_GETSTYLEAT,1)!=SCE_MARKDOWN_EM2 ||
       !sci(edit,SCI_STYLEGETITALIC,SCE_MARKDOWN_EM2) ||
       sci(edit,SCI_GETSTYLEAT,11)!=SCE_MARKDOWN_STRIKEOUT) return 6;
    // Reader/table label extraction uses the same rules. Inline code is
    // never parsed as strikethrough; padded backticks show literal text.
    if(displayedCell(L"~~left~~ | ~right~ | `~~literal~~`")!=L"left | right | ~~literal~~" ||
       displayedCell(L"`` `tick` ``")!=L"`tick`" ||
       displayedCell(L"__strong__ foo__bar__")!=L"strong foo__bar__" ||
       displayedCell(L"~~~unpaired~~~")!=L"~~~unpaired~~~") return 7;
    const char* source="- ~~gone~~\n> ~~quoted~~\n# ~~heading~~\n\n~~_tilted_~~\n__strong__\n"
                       "`~~literal~~`\n`` `tick` ``\n\n| ~~cell~~ | right |\n| --- | --- |\n| lower | bottom |\n";
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(source));
    readMode=true;
    for(bool night:{false,true}) {
        dark=night; updatePreview();
        if(!previewWarning().empty() ||
           !readerFormat(L"gone",CFE_STRIKEOUT) || !readerFormat(L"quoted",CFE_STRIKEOUT) ||
           !readerFormat(L"heading",CFE_STRIKEOUT|CFE_BOLD) ||
           !readerFormat(L"tilted",CFE_STRIKEOUT|CFE_ITALIC) || !readerFormat(L"cell",CFE_STRIKEOUT) ||
           !readerFormat(L"strong",CFE_BOLD) ||
           !readerFormat(L"~~literal~~",0,CFE_STRIKEOUT) || !readerFormat(L"`tick`",0,CFE_STRIKEOUT)) return 8;
        const auto codes=readerInlineCodes(preview);
        if(codes.size()!=2) return 9;
    }
    std::puts("Inline format menu and commands, editor lexer, RichEdit strike/italic/code, table cells and literal backticks passed");
    return 0;
}
