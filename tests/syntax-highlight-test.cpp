#define wWinMain nativeNotesEntryPoint
#include "main.cpp"
#undef wWinMain
#include "MarkdownEditorLexer.h"
#include "SyntaxHighlight.h"

int main() {
    if(!LoadLibraryW(L"Scintilla.dll")) return 1;
    auto lexilla=LoadLibraryW(L"lexilla.dll");
    if(!lexilla) return 2;
    createLexer=reinterpret_cast<CreateLexerFn>(GetProcAddress(lexilla,"CreateLexer"));
    if(!createLexer) return 3;
    struct Case { const wchar_t* path; const char* lexer; };
    const Case cases[]={
        {L"x.c","cpp"},{L"x.cpp","cpp"},{L"x.cs","cpp"},{L"x.java","cpp"},
        {L"x.js","cpp"},{L"x.ts","cpp"},{L"x.py","python"},{L"x.lua","lua"},
        {L"x.php","phpscript"},{L"x.bat","batch"},{L"x.ps1","powershell"},
        {L"x.html","hypertext"},{L"x.css","css"},{L"x.xml","xml"},
        {L"x.json","json"},{L"x.yaml","yaml"},{L"x.sql","sql"},
        {L"x.ini","props"},{L"x.reg","registry"},{L"CMakeLists.txt","cmake"},
        {L"x.rs","rust"},{L"x.asm","asm"},{L"x.scm","lisp"},{L"x.patch","diff"},
        {L"x.md","markdown"},{L"x.txt",nullptr},{L"x.unknown",nullptr}
    };
    for(size_t i=0;i<std::size(cases);++i) {
        auto name=lexerForPath(cases[i].path);
        if((name==nullptr)!=(cases[i].lexer==nullptr) ||
           (name && strcmp(name,cases[i].lexer)!=0)) return 10+static_cast<int>(i);
        if(name && !createLexer(name)) return 50+static_cast<int>(i);
    }
    const auto folder=std::filesystem::path(__FILE__).parent_path()/L"test-data"/L"syntax";
    struct Sample { const wchar_t* file; const char* token; int style; };
    const Sample samples[]={
        {L"sample.cpp","Comment",SCE_C_COMMENTLINE},{L"sample.py","Comment",SCE_P_COMMENTLINE},
        {L"sample.json","message",SCE_JSON_PROPERTYNAME},{L"sample.yaml","Comment",SCE_YAML_COMMENT},
        {L"sample.bat","Comment",SCE_BAT_COMMENT}
    };
    HWND edit=CreateWindowExW(0,L"Scintilla",L"",WS_POPUP,0,0,400,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!edit) return 80;
    documents.push_back({edit});
    for(size_t i=0;i<std::size(samples);++i) {
        auto path=folder/samples[i].file;
        std::ifstream input(path,std::ios::binary);
        if(!input) return 90+static_cast<int>(i);
        std::string contents((std::istreambuf_iterator<char>(input)),{});
        documents[0].path=path.wstring();
        sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(contents.c_str()));
        configureDocumentLexer(edit,documents[0].path);
        for(bool isDark:{true,false}) {
            dark=isDark;
            themeEditor(edit,false);
            sci(edit,SCI_COLOURISE,0,-1);
            auto position=contents.find(samples[i].token);
            if(position==std::string::npos || sci(edit,SCI_GETSTYLEAT,position)!=samples[i].style)
                return 130+static_cast<int>(i)*2+static_cast<int>(isDark);
            auto color=sci(edit,SCI_STYLEGETFORE,samples[i].style);
            auto defaultColor=sci(edit,SCI_STYLEGETFORE,STYLE_DEFAULT);
            if(color==defaultColor) return 100+static_cast<int>(i)*2+static_cast<int>(isDark);
        }
    }
    documents[0].path=L"sample.md";
    configureDocumentLexer(edit,documents[0].path);
    dark=true; themeEditor(edit,false);
    if(!sci(edit,SCI_STYLEGETBOLD,SCE_MARKDOWN_HEADER1)) return 120;
    sci(edit,SCI_SETCODEPAGE,SC_CP_UTF8);
    const auto wikiText=utf8(L"백링크 + [[ 링크 자동완성 + [[오늘 할 일#제목]] 제목 링크\n"
                             L"![[파일]] 삽입 + [[오늘 할 일|정상 링크]] 뒤 문장\n"
                             L"닫히지 않은 [[ 끝\n"
                             L"다음 줄\n"
                             L"`[[인라인 코드]]` [일반 링크](note.md)\n");
    sci(edit,SCI_SETTEXT,0,reinterpret_cast<LPARAM>(wikiText.c_str()));
    sci(edit,SCI_COLOURISE,0,-1);
    for(const auto* token:{L"[[ 링크 자동완성 + ",L"![[파일]]",L"[[ 끝",L"다음 줄",L"[[인라인 코드]]",
                          L" 제목 링크",L" 뒤 문장"}) {
        auto bytes=utf8(token);
        auto start=wikiText.find(bytes);
        if(start==std::string::npos) return 150;
        for(size_t i=start;i<start+bytes.size();++i)
            if(sci(edit,SCI_GETSTYLEAT,i)==markdownLinkStyle) return 151;
    }
    for(const auto* token:{L"[[오늘 할 일#제목]]",L"[[오늘 할 일|정상 링크]]",L"[일반 링크](note.md)"}) {
        auto bytes=utf8(token);
        auto start=wikiText.find(bytes);
        if(start==std::string::npos) return 152;
        for(size_t i=start;i<start+bytes.size();++i)
            if(sci(edit,SCI_GETSTYLEAT,i)!=markdownLinkStyle) return 153;
    }
    documents[0].path=L"sample.unknown";
    configureDocumentLexer(edit,documents[0].path);
    themeEditor(edit,false);
    if(sci(edit,SCI_GETLEXER)!=SCLEX_CONTAINER || sci(edit,SCI_STYLEGETBOLD,SCE_MARKDOWN_HEADER1)) return 121;
    documents.clear(); DestroyWindow(edit);
    return 0;
}
